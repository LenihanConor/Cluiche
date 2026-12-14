#include <DraoiHexWorldHydrology/HydrologyPipeline.h>

#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DraoiHexWorldHydrology/HydrologyDerive.h>

#include <algorithm>
#include <cmath>

namespace Draoi::HexWorld::Hydrology {

void SumStores(const HydrologyTerrain& terrain, BiomeIndex oceanBiome, const HydrologyFields& fields,
               const BasinState& basins, WaterTotals& totals)
{
    double soil = 0, ground = 0, surface = 0, river = 0, ice = 0, glacier = 0, basin = 0;
    const uint32_t n = fields.CellCount();
    for (uint32_t c = 0; c < n; ++c)
    {
        if (terrain.biome[c] == oceanBiome) continue;
        soil += fields.soilMoisture[c];
        ground += fields.groundWater[c];
        surface += fields.surfaceWater[c];
        river += fields.riverStore[c];
        ice += fields.ice[c];
        glacier += fields.glacier[c];
    }
    for (uint32_t w = 0; w < basins.volume.Size(); ++w) basin += basins.volume[w];
    totals.soilStore = soil;
    totals.groundStore = ground;
    totals.surfaceStore = surface;
    totals.riverStore = river;
    totals.iceStore = ice;
    totals.glacierStore = glacier;
    totals.basinStore = basin;
    totals.storage = soil + ground + surface + river + ice + glacier + basin;
}

namespace {

// Pass table, fixed order (RunPasses calls P0..P11 in this order). Each pass is filled by the task named; a pass whose task has
// not landed is an empty stub, so Step stays valid and the balance holds meanwhile.
//   P0  Inputs                 (task 10)      P6  Cascade (HydrologyRouting.cpp)  (tasks 8-9, wired in 14)
//   P1  Freeze                 (task 11)      P7  Basin level                     (task 15; lake-only in 16: no level change, the cascade pins the volume)
//   P2  Glacier                (task 10)      P8  Floodplain flags, recharge      (tasks 17-18)
//   P3  Infiltration           (task 12)      P9  Passability                     (task 18)
//   P4  ET and sinks           (task 13)      P10 Glacier counters                (task 20)
//   P5  Runoff and baseflow    (task 14)      P11 Clamp and totals                (task 20-21)
// Runs `body(lo, hi, acc)` over every fixed chunk of kLocalChunkCells cells (acc = {in, drawOut, drawUnmet, etOut}, zeroed per
// chunk), then folds the chunk partials into the totals in chunk order (bit-identical at any executor split).
template <class Body>
void ForLocalChunks(StepContext& ctx, Body&& body)
{
    const uint32_t n = ctx.fields->CellCount();
    const uint32_t chunks = (n + kLocalChunkCells - 1) / kLocalChunkCells;
    double* partial = &ctx.cascade->chunkAcc[0];
    ctx.executor->ParallelFor(chunks, 1, [&](uint32_t begin, uint32_t end) {
        for (uint32_t g = begin; g < end; ++g)
        {
            double acc[4] = { 0.0, 0.0, 0.0, 0.0 };
            body(g * kLocalChunkCells, std::min(n, (g + 1) * kLocalChunkCells), acc);
            partial[4 * g] = acc[0];
            partial[4 * g + 1] = acc[1];
            partial[4 * g + 2] = acc[2];
            partial[4 * g + 3] = acc[3];
        }
    });
    double in = 0.0, drawOut = 0.0, drawUnmet = 0.0, etOut = 0.0;
    for (uint32_t g = 0; g < chunks; ++g)
    {
        in += partial[4 * g];
        drawOut += partial[4 * g + 1];
        drawUnmet += partial[4 * g + 2];
        etOut += partial[4 * g + 3];
    }
    ctx.totals->in += in;
    ctx.totals->drawOut += drawOut;
    ctx.totals->drawUnmet += drawUnmet;
    ctx.totals->etOut += etOut;
}

// Adds each working basin's staged inundated-cell water (cellDirect, in basin cell order) to its direct input; the cascade
// consumes and resets it. One writer per basin.
void GatherBasinDirect(StepContext& ctx)
{
    const uint32_t wc = ctx.working->Size();
    if (wc == 0) return;
    const HydrologyTerrain& terrain = *ctx.terrain;
    const uint32_t* working = &(*ctx.working)[0];
    const double* staged = &ctx.cascade->cellDirect[0];
    double* direct = &ctx.cascade->basinDirect[0];
    ctx.executor->ParallelFor(wc, 64, [&](uint32_t begin, uint32_t end) {
        for (uint32_t w = begin; w < end; ++w)
        {
            const BasinRecord& rec = terrain.basins[working[w]];
            double sum = 0.0;
            for (uint32_t j = rec.firstCell; j < rec.firstCell + rec.cellCount; ++j) sum += staged[terrain.basinCells[j]];
            direct[w] += sum;
        }
    });
}

// P0 Inputs. A land cell that is not inundated takes waterToGround + positive extraWater on its surface; an inundated cell's
// amount is staged for its basin. Ocean cells take nothing. groundWaterInfluence (signed) acts on non-inundated land only.
// Negative extraWater is a draw handled in P4.
void P0Inputs(StepContext& ctx)
{
    const HydrologyTerrain& terrain = *ctx.terrain;
    HydrologyFields& f = *ctx.fields;
    const BiomeIndex ocean = ctx.oceanBiome;
    const uint8_t* inundated = &(*ctx.inundated)[0];
    const uint32_t* basinOfCell = ctx.working->Size() ? &(*ctx.basinOfCell)[0] : nullptr;
    const WaterInput* input = ctx.input;
    double* staged = &ctx.cascade->cellDirect[0];
    ForLocalChunks(ctx, [&](uint32_t lo, uint32_t hi, double* acc) {
        for (uint32_t c = lo; c < hi; ++c)
        {
            staged[c] = 0.0;
            if (terrain.biome[c] == ocean || !input) continue;
            const float add = (input->waterToGround ? input->waterToGround[c] : 0.0f) + std::max(input->ExtraWaterAt(c), 0.0f);
            acc[0] += static_cast<double>(add);
            if (inundated[c] && basinOfCell && basinOfCell[c] != kNoBasin)
            {
                staged[c] = static_cast<double>(add);
                continue;   // inundated cells keep no land stores and ignore the influence
            }
            f.surfaceWater[c] += add;
            const float gi = input->GroundWaterInfluenceAt(c);
            if (gi > 0.0f)
            {
                f.groundWater[c] += gi;
                acc[0] += static_cast<double>(gi);
            }
            else if (gi < 0.0f)
            {
                const float take = std::min(-gi, f.groundWater[c]);
                f.groundWater[c] -= take;
                acc[1] += static_cast<double>(take);
                acc[2] += static_cast<double>(-gi - take);
            }
        }
    });
    GatherBasinDirect(ctx);
}

// P1 Freeze/thaw. Cells (land, not inundated): T < freeze.threshold moves f = freeze.rate * (threshold - T) / threshold of
// surfaceWater and of riverStore into `ice` (a non-positive threshold has no scale to divide by: any T below it freezes the
// full rate); T > freeze.thaw_temp melts min(ice, thaw_rate * (T - thaw_temp) * (ice + ice_melt_floor)) back to
// surfaceWater; in between nothing changes. Inundated cells hold no land stores (their water is in the basin), but their `ice`
// still thaws by the same formula, the melt going to the basin's direct input (staged per cell, gathered in basin cell order).
// Basins: iceFraction rises by freeze.rate (to 1) while the mean T over the inundated cells is below the threshold, falls by
// thaw_rate (to 0) above thaw_temp or with no inundated cells. Volume is never touched. Nothing is added or removed from the
// system, so `in` and the outflow totals are unchanged.
void P1Freeze(StepContext& ctx)
{
    const HydrologyTerrain& terrain = *ctx.terrain;
    HydrologyFields& f = *ctx.fields;
    const BiomeIndex ocean = ctx.oceanBiome;
    const uint8_t* inundated = &(*ctx.inundated)[0];
    const uint32_t* basinOfCell = ctx.working->Size() ? &(*ctx.basinOfCell)[0] : nullptr;
    const WaterInput* input = ctx.input;
    const double threshold = ctx.params->freezeThreshold, thawTemp = ctx.params->freezeThawTemp;
    const double rate = ctx.params->freezeRate, thawRate = ctx.params->freezeThawRate;
    const double floorMass = ctx.params->freezeIceMeltFloor;
    double* staged = &ctx.cascade->cellDirect[0];
    ForLocalChunks(ctx, [&](uint32_t lo, uint32_t hi, double*) {
        for (uint32_t c = lo; c < hi; ++c)
        {
            staged[c] = 0.0;   // P0's staged water was already gathered into the basin direct input
            if (terrain.biome[c] == ocean) continue;
            const double temperature = (input && input->temperature) ? static_cast<double>(input->temperature[c]) : 0.0;
            if (inundated[c] && basinOfCell && basinOfCell[c] != kNoBasin)
            {
                // Ice stays on an inundated cell and thaws into its basin; the cell's own stores are not frozen (their water is in the basin).
                if (temperature > thawTemp && f.ice[c] > 0.0f)
                {
                    const double ice = static_cast<double>(f.ice[c]);
                    const double melt = std::min(ice, thawRate * (temperature - thawTemp) * (ice + floorMass));
                    if (melt <= 0.0) continue;
                    f.ice[c] = static_cast<float>(ice - melt);
                    staged[c] = melt;
                }
                continue;
            }
            if (temperature < threshold)
            {
                const double share = std::clamp(threshold > 0.0 ? rate * (threshold - temperature) / threshold : rate, 0.0, 1.0);
                const double fromSurface = static_cast<double>(f.surfaceWater[c]) * share;
                const double fromRiver = static_cast<double>(f.riverStore[c]) * share;
                f.surfaceWater[c] = static_cast<float>(static_cast<double>(f.surfaceWater[c]) - fromSurface);
                f.riverStore[c] = static_cast<float>(static_cast<double>(f.riverStore[c]) - fromRiver);
                f.ice[c] = static_cast<float>(static_cast<double>(f.ice[c]) + fromSurface + fromRiver);
            }
            else if (temperature > thawTemp && f.ice[c] > 0.0f)
            {
                const double ice = static_cast<double>(f.ice[c]);
                const double melt = std::min(ice, thawRate * (temperature - thawTemp) * (ice + floorMass));
                if (melt <= 0.0) continue;
                f.ice[c] = static_cast<float>(ice - melt);
                f.surfaceWater[c] = static_cast<float>(static_cast<double>(f.surfaceWater[c]) + melt);
            }
        }
    });
    GatherBasinDirect(ctx);

    const uint32_t wc = ctx.working->Size();
    if (wc == 0) return;
    const uint32_t* working = &(*ctx.working)[0];
    float* iceFraction = &ctx.basins->iceFraction[0];
    ctx.executor->ParallelFor(wc, 64, [&](uint32_t begin, uint32_t end) {
        for (uint32_t w = begin; w < end; ++w)
        {
            const BasinRecord& rec = terrain.basins[working[w]];
            double sumT = 0.0;
            uint32_t open = 0;
            for (uint32_t j = rec.firstCell; j < rec.firstCell + rec.cellCount; ++j)
            {
                const uint32_t cell = terrain.basinCells[j];
                if (!inundated[cell]) continue;
                ++open;
                if (input && input->temperature) sumT += static_cast<double>(input->temperature[cell]);
            }
            double fraction = static_cast<double>(iceFraction[w]);
            if (open == 0)
                fraction -= thawRate;
            else
            {
                const double meanT = sumT / static_cast<double>(open);
                if (meanT < threshold) fraction += rate;
                else if (meanT > thawTemp) fraction -= thawRate;
            }
            iceFraction[w] = static_cast<float>(std::clamp(fraction, 0.0, 1.0));
        }
    });
}

// P2 Glacier. glacier += glacierInput (the only place it is added; new water, counted in `in`). Above glacier.melt_threshold
// melt = min(glacier, melt_rate * (T - threshold) * (glacier + ice_melt_floor)) leaves the glacier for the cell's surface
// (or its basin's direct input when inundated) and routes this week.
void P2Glacier(StepContext& ctx)
{
    const HydrologyTerrain& terrain = *ctx.terrain;
    HydrologyFields& f = *ctx.fields;
    const BiomeIndex ocean = ctx.oceanBiome;
    const uint8_t* inundated = &(*ctx.inundated)[0];
    const uint32_t* basinOfCell = ctx.working->Size() ? &(*ctx.basinOfCell)[0] : nullptr;
    const WaterInput* input = ctx.input;
    const double threshold = ctx.params->glacierMeltThreshold, rate = ctx.params->glacierMeltRate;
    const double floorMass = ctx.params->freezeIceMeltFloor;
    double* staged = &ctx.cascade->cellDirect[0];
    ForLocalChunks(ctx, [&](uint32_t lo, uint32_t hi, double* acc) {
        for (uint32_t c = lo; c < hi; ++c)
        {
            staged[c] = 0.0;
            if (terrain.biome[c] == ocean || !input) continue;
            if (input->glacierInput)
            {
                f.glacier[c] += input->glacierInput[c];
                acc[0] += static_cast<double>(input->glacierInput[c]);
            }
            const double temperature = input->temperature ? static_cast<double>(input->temperature[c]) : 0.0;
            if (temperature <= threshold || f.glacier[c] <= 0.0f) continue;
            const double mass = static_cast<double>(f.glacier[c]);
            const double melt = std::min(mass, rate * (temperature - threshold) * (mass + floorMass));
            if (melt <= 0.0) continue;
            f.glacier[c] = static_cast<float>(mass - melt);
            if (inundated[c] && basinOfCell && basinOfCell[c] != kNoBasin)
                staged[c] = melt;
            else
                f.surfaceWater[c] += static_cast<float>(melt);
        }
    });
    GatherBasinDirect(ctx);
}
// P3 Infiltration, percolation, springs (land cells that are not inundated; water only moves between stores).
//   infil = min(surfaceWater, rate, cap - soilMoisture), rate = infil_rate[biome] (times soil.frozen_ground_factor when
//   T < freeze.threshold), cap = soilCapacity[biome] * soilDepthMult; surfaceWater -> soilMoisture.
//   perc = percolation_rate * max(0, soilMoisture - field_capacity * cap); soilMoisture -> groundWater.
//   Springs: groundWater above soil.gw_capacity returns to surfaceWater and groundWater becomes the capacity.
void P3Infiltration(StepContext& ctx)
{
    const HydrologyTerrain& terrain = *ctx.terrain;
    HydrologyFields& f = *ctx.fields;
    const BiomeIndex ocean = ctx.oceanBiome;
    const uint8_t* inundated = &(*ctx.inundated)[0];
    const uint32_t* basinOfCell = ctx.working->Size() ? &(*ctx.basinOfCell)[0] : nullptr;
    const WaterInput* input = ctx.input;
    const float* capacity = &(*ctx.soilCapacity)[0];
    const HydrologyParameters& p = *ctx.params;
    const double threshold = p.freezeThreshold, frozenFactor = p.soilFrozenGroundFactor;
    const double fieldCapacity = p.soilFieldCapacity, percolationRate = p.soilPercolationRate, gwCapacity = p.soilGwCapacity;
    ForLocalChunks(ctx, [&](uint32_t lo, uint32_t hi, double*) {
        for (uint32_t c = lo; c < hi; ++c)
        {
            if (terrain.biome[c] == ocean) continue;
            if (inundated[c] && basinOfCell && basinOfCell[c] != kNoBasin) continue;
            BiomeIndex b = terrain.biome[c];
            if (b == kNoBiome || b >= ctx.biomeCount) b = ctx.fallbackBiome;
            const double cap = static_cast<double>(capacity[c]);
            const double temperature = (input && input->temperature) ? static_cast<double>(input->temperature[c]) : 0.0;
            double rate = static_cast<double>(p.infilRate[b]);
            if (temperature < threshold) rate *= frozenFactor;
            double surface = static_cast<double>(f.surfaceWater[c]);
            double soil = static_cast<double>(f.soilMoisture[c]);
            double ground = static_cast<double>(f.groundWater[c]);
            const double infil = std::max(0.0, std::min({ surface, rate, cap - soil }));
            surface -= infil;
            soil += infil;
            const double perc = std::min(soil, percolationRate * std::max(0.0, soil - fieldCapacity * cap));
            soil -= perc;
            ground += perc;
            if (ground > gwCapacity)
            {
                surface += ground - gwCapacity;
                ground = gwCapacity;
            }
            f.surfaceWater[c] = static_cast<float>(surface);
            f.soilMoisture[c] = static_cast<float>(soil);
            f.groundWater[c] = static_cast<float>(ground);
        }
    });
}
// P4 ET and sinks (land cells that are not inundated; ocean cells untouched).
//   etSurface = min(surface, evap.surface_rate * T * surface)                          (ignores sinks.etMultiplier)
//   etSoil    = min(soil, evap.et_rate * T * veg_factor[biome] * etMultiplier * soil)
//   Then the draw (sinks.draw plus a negative extraWater) comes from surface, then soil, never riverStore, clipped to what is
//   there; the rest is drawUnmet. A draw on an inundated cell is entirely unmet. ET -> etOut, draw -> drawOut.
void P4EtAndSinks(StepContext& ctx)
{
    const HydrologyTerrain& terrain = *ctx.terrain;
    HydrologyFields& f = *ctx.fields;
    const BiomeIndex ocean = ctx.oceanBiome;
    const uint8_t* inundated = &(*ctx.inundated)[0];
    const uint32_t* basinOfCell = ctx.working->Size() ? &(*ctx.basinOfCell)[0] : nullptr;
    const WaterInput* input = ctx.input;
    const HydrologyParameters& p = *ctx.params;
    const double etRate = p.evapEtRate, surfaceRate = p.evapSurfaceRate;
    ForLocalChunks(ctx, [&](uint32_t lo, uint32_t hi, double* acc) {
        for (uint32_t c = lo; c < hi; ++c)
        {
            if (terrain.biome[c] == ocean || !input) continue;
            const double want = static_cast<double>(input->DrawAt(c)) + static_cast<double>(std::max(-input->ExtraWaterAt(c), 0.0f));
            if (inundated[c] && basinOfCell && basinOfCell[c] != kNoBasin)
            {
                acc[2] += want;   // an inundated cell keeps no land stores: nothing to draw from
                continue;
            }
            BiomeIndex b = terrain.biome[c];
            if (b == kNoBiome || b >= ctx.biomeCount) b = ctx.fallbackBiome;
            const double temperature = input->temperature ? static_cast<double>(input->temperature[c]) : 0.0;
            double surface = static_cast<double>(f.surfaceWater[c]);
            double soil = static_cast<double>(f.soilMoisture[c]);
            const double etSurface = std::min(surface, surfaceRate * temperature * surface);
            const double etSoil = std::min(soil, etRate * temperature * static_cast<double>(p.vegFactor[b]) *
                                                     static_cast<double>(input->EtMultiplierAt(c)) * soil);
            surface -= etSurface;
            soil -= etSoil;
            acc[3] += etSurface + etSoil;
            if (want > 0.0)
            {
                const double fromSurface = std::min(surface, want);
                surface -= fromSurface;
                const double fromSoil = std::min(soil, want - fromSurface);
                soil -= fromSoil;
                acc[1] += fromSurface + fromSoil;
                acc[2] += want - fromSurface - fromSoil;
            }
            f.surfaceWater[c] = static_cast<float>(surface);
            f.soilMoisture[c] = static_cast<float>(soil);
        }
    });
}
// P5 Runoff and baseflow (land cells that are not inundated; Ocean cells untouched), hillslope and river cells alike.
//   runoff   = max(0, surfaceWater - routing.surface_retention)   surfaceWater -> the cell's own riverStore
//   baseflow = routing.baseflow_rate * groundWater                groundWater  -> the cell's own riverStore
// Water only moves between stores, so `in` and the outflow totals are unchanged; the cascade (P6) routes the channel store
// this same week. An inundated cell's water is in its basin, so nothing runs off there.
void P5RunoffAndBaseflow(StepContext& ctx)
{
    const HydrologyTerrain& terrain = *ctx.terrain;
    HydrologyFields& f = *ctx.fields;
    const BiomeIndex ocean = ctx.oceanBiome;
    const uint8_t* inundated = &(*ctx.inundated)[0];
    const uint32_t* basinOfCell = ctx.working->Size() ? &(*ctx.basinOfCell)[0] : nullptr;
    const double retention = static_cast<double>(ctx.params->routingSurfaceRetention);
    const double baseflowRate = std::clamp(static_cast<double>(ctx.params->routingBaseflowRate), 0.0, 1.0);
    ForLocalChunks(ctx, [&](uint32_t lo, uint32_t hi, double*) {
        for (uint32_t c = lo; c < hi; ++c)
        {
            if (terrain.biome[c] == ocean) continue;
            if (inundated[c] && basinOfCell && basinOfCell[c] != kNoBasin) continue;
            const double surface = static_cast<double>(f.surfaceWater[c]);
            const double ground = static_cast<double>(f.groundWater[c]);
            const double runoff = std::max(0.0, surface - retention);
            const double baseflow = baseflowRate * ground;
            if (runoff <= 0.0 && baseflow <= 0.0) continue;
            f.surfaceWater[c] = static_cast<float>(surface - runoff);
            f.groundWater[c] = static_cast<float>(ground - baseflow);
            f.riverStore[c] = static_cast<float>(static_cast<double>(f.riverStore[c]) + runoff + baseflow);
        }
    });
}
// P7 Basin level, inundation, open water, dry-down. The cascade (P6) has already updated every basin volume; `inundated` is still
// last week's committed state, and the state this pass produces is what the next Step rebuilds the bytes from.
//   1. Per basin (one writer each): level = V^-1(volume). A cell newly inundated moves its surface, soil, ground and river stores
//      into the volume (its `ice` stays on the cell); a cell newly exposed starts empty, so a store it still held (water seeded
//      while it was inundated) joins the volume instead of vanishing. Absorbing water raises the level, which can inundate more
//      cells, so this repeats until no cell changes (each absorb empties a cell, so it ends). A volume pushed past capacity by
//      the absorbed water is spilled by next week's cascade, and `level` is already clamped at the spill height.
//   2. Per cell: inundatedWeeks counts consecutive inundated weeks; exposedWeeks counts consecutive weeks of a cell whose biome is
//      the registry Lake role and that is not inundated (each resets when its condition breaks; saturates at 65535).
//   3. RederiveCommitted writes the level, `openWater` (Ocean 1, inundated 1 - iceFraction, river wetness.river_open_water *
//      min(1, riverFlow / max(meanFlow, flood.min_flow)), else 0) and the derived passability (P9 owns it from here on).
void P7BasinLevel(StepContext& ctx)
{
    const uint32_t wc = ctx.working->Size();
    if (wc == 0 && ctx.lakeBiome == kNoBiome) return;
    const HydrologyTerrain& terrain = *ctx.terrain;
    HydrologyFields& f = *ctx.fields;
    BasinState& basins = *ctx.basins;
    const BiomeIndex ocean = ctx.oceanBiome;
    const uint8_t* inundated = &(*ctx.inundated)[0];
    const uint32_t* basinOfCell = &(*ctx.basinOfCell)[0];

    if (wc > 0)
    {
        const uint32_t* working = &(*ctx.working)[0];
        ctx.executor->ParallelFor(wc, 16, [&](uint32_t begin, uint32_t end) {
            for (uint32_t w = begin; w < end; ++w)
            {
                const BasinRecord& rec = terrain.basins[working[w]];
                double volume = static_cast<double>(basins.volume[w]);
                basins.level[w] = ctx.curves[w].LevelForVolume(basins.volume[w]);
                for (uint32_t pass = 0; pass <= rec.cellCount; ++pass)
                {
                    bool absorbed = false;
                    for (uint32_t j = rec.firstCell; j < rec.firstCell + rec.cellCount; ++j)
                    {
                        const uint32_t c = terrain.basinCells[j];
                        if (terrain.biome[c] == ocean) continue;
                        if (IsInundated(terrain, basins, c, w) == (inundated[c] != 0)) continue;   // unchanged
                        const double held = static_cast<double>(f.surfaceWater[c]) + static_cast<double>(f.soilMoisture[c]) +
                                            static_cast<double>(f.groundWater[c]) + static_cast<double>(f.riverStore[c]);
                        if (held <= 0.0) continue;
                        volume += held;
                        f.surfaceWater[c] = 0.0f;
                        f.soilMoisture[c] = 0.0f;
                        f.groundWater[c] = 0.0f;
                        f.riverStore[c] = 0.0f;
                        absorbed = true;
                    }
                    if (!absorbed) break;
                    basins.volume[w] = static_cast<float>(volume);
                    basins.level[w] = ctx.curves[w].LevelForVolume(basins.volume[w]);
                }
            }
        });
    }

    const BiomeIndex lake = ctx.lakeBiome;
    ForLocalChunks(ctx, [&](uint32_t lo, uint32_t hi, double*) {
        for (uint32_t c = lo; c < hi; ++c)
        {
            const bool open = IsInundated(terrain, basins, c, basinOfCell[c]);
            f.inundatedWeeks[c] = open ? static_cast<uint16_t>(std::min<uint32_t>(f.inundatedWeeks[c] + 1u, 65535u)) : uint16_t(0);
            const bool exposedLake = lake != kNoBiome && terrain.biome[c] == lake && !open;
            f.exposedWeeks[c] = exposedLake ? static_cast<uint16_t>(std::min<uint32_t>(f.exposedWeeks[c] + 1u, 65535u)) : uint16_t(0);
        }
    });

    RederiveCommitted(terrain, *ctx.params, ocean, ctx.curves, basinOfCell, wc, f, basins);
}
// P8 Floodplain flags, recharge and counters (tasks 17, 18). The `meanFlow` update (every non-Ocean river cell, alpha = 1 -
// 0.5^(1/flood.mean_weeks), a guard of 1 for mean_weeks <= 0) runs FIRST, before the flags, because bankfull below is judged on the
// updated mean; lowFlowWeeks, glacierWeeks and glacierFreeWeeks (non-Ocean cells; inundated cells included, only the flood part
// skips them) run last. A frozen river week (ice >= ice_crossing_min) neither counts nor resets lowFlowWeeks.
//   A river is in flood when it is a non-Ocean, non-inundated river cell and riverFlow > bankfull_factor * max(meanFlow, min_flow).
//   Flags (gather, each cell writes only its own): a cell is flooded when it is itself in flood, or a neighbour river is in flood
//   and the cell is at most floodplain_rise above that river's elevation (lower or level cells included). Ocean and inundated
//   cells never flood (an inundated cell's flag is left untouched). Recomputed from this week's flows every week, so a flag clears the week after the flow drops.
//   Recharge (serial, cell-id order over the pre-built river list, only rivers in flood): recharge = min(share * (flow -
//   bankfull), riverStore) split equally over the plain (the river cell plus the neighbours it floods), each cell taking at most
//   its soil room (capacity - soilMoisture); a full soil's share stays in the river. riverStore -> soilMoisture, store to store.
void P8FloodplainAndCounters(StepContext& ctx)
{
    const HydrologyTerrain& terrain = *ctx.terrain;
    HydrologyFields& f = *ctx.fields;
    const BasinState& basins = *ctx.basins;
    const BiomeIndex ocean = ctx.oceanBiome;
    const uint32_t* basinOfCell = &(*ctx.basinOfCell)[0];
    const float* capacity = &(*ctx.soilCapacity)[0];
    const double bankfullFactor = ctx.params->floodBankfullFactor, minFlow = ctx.params->floodMinFlow;
    const double rise = ctx.params->floodFloodplainRise, share = ctx.params->floodRechargeShare;
    const Dia::Geometry2D::HexTopology topo(terrain.width, terrain.height);
    constexpr uint32_t kNone = Dia::Geometry2D::kNoCell;

    // Mean flow first (each cell writes only its own).
    const double meanWeeks = static_cast<double>(ctx.params->floodMeanWeeks);
    const double alpha = meanWeeks > 0.0 ? 1.0 - std::pow(0.5, 1.0 / meanWeeks) : 1.0;
    ForLocalChunks(ctx, [&](uint32_t lo, uint32_t hi, double*) {
        for (uint32_t c = lo; c < hi; ++c)
        {
            if (terrain.isRiver[c] == 0 || terrain.biome[c] == ocean) continue;
            const double mean = static_cast<double>(f.meanFlow[c]);
            f.meanFlow[c] = static_cast<float>(mean + alpha * (static_cast<double>(f.riverFlow[c]) - mean));
        }
    });

    // Inundation as P7 just committed it (not last week's bytes).
    auto open = [&](uint32_t c) { return IsInundated(terrain, basins, c, basinOfCell[c]); };
    auto bankfull = [&](uint32_t c) {
        return bankfullFactor * std::max(static_cast<double>(f.meanFlow[c]), minFlow);
    };
    auto inFlood = [&](uint32_t c) {
        return terrain.isRiver[c] != 0 && terrain.biome[c] != ocean && !open(c) &&
               static_cast<double>(f.riverFlow[c]) > bankfull(c);
    };
    // A land cell a flooding river at `river` reaches: not Ocean, not inundated, at most `rise` above the river.
    auto reached = [&](uint32_t cell, uint32_t river) {
        return terrain.biome[cell] != ocean && !open(cell) &&
               static_cast<double>(terrain.elevation[cell]) <= static_cast<double>(terrain.elevation[river]) + rise;
    };

    ForLocalChunks(ctx, [&](uint32_t lo, uint32_t hi, double*) {
        for (uint32_t c = lo; c < hi; ++c)
        {
            if (terrain.biome[c] == ocean) { f.flooded[c] = 0; continue; }
            if (open(c)) continue;   // inundated cells skip the flood part: their flag is left as it is (AC 13b)
            uint8_t flag = 0;
            if (inFlood(c)) flag = 1;
            else
                for (uint32_t d = 0; d < Dia::Geometry2D::kHexDirections && !flag; ++d)
                {
                    const uint32_t nb = topo.NeighbourAt(c, d);
                    if (nb != kNone && inFlood(nb) && reached(c, nb)) flag = 1;
                }
            f.flooded[c] = flag;
        }
    });

    const uint32_t riverCount = ctx.cascade->riverCells.Size();
    const uint32_t* rivers = riverCount ? &ctx.cascade->riverCells[0] : nullptr;
    for (uint32_t i = 0; i < riverCount; ++i)
    {
        const uint32_t r = rivers[i];
        if (!inFlood(r)) continue;
        const double recharge = std::min(share * (static_cast<double>(f.riverFlow[r]) - bankfull(r)),
                                         static_cast<double>(f.riverStore[r]));
        if (recharge <= 0.0) continue;
        uint32_t plain[7];
        uint32_t m = 0;
        plain[m++] = r;
        for (uint32_t d = 0; d < Dia::Geometry2D::kHexDirections; ++d)
        {
            const uint32_t nb = topo.NeighbourAt(r, d);
            if (nb != kNone && reached(nb, r)) plain[m++] = nb;
        }
        const double each = recharge / static_cast<double>(m);
        double given = 0.0;
        for (uint32_t k = 0; k < m; ++k)
        {
            const uint32_t c = plain[k];
            const double soil = static_cast<double>(f.soilMoisture[c]);
            const double take = std::min(each, std::max(0.0, static_cast<double>(capacity[c]) - soil));
            f.soilMoisture[c] = static_cast<float>(soil + take);
            given += take;
        }
        f.riverStore[r] = static_cast<float>(static_cast<double>(f.riverStore[r]) - given);
    }

    // Counters (each cell writes only its own).
    const double lowFraction = ctx.params->riverLowFlowFraction, iceMin = ctx.params->freezeIceCrossingMin;
    const double glacierMin = ctx.params->glacierBiomeMin;
    auto bump = [](uint16_t v) { return static_cast<uint16_t>(std::min<uint32_t>(v + 1u, 65535u)); };
    ForLocalChunks(ctx, [&](uint32_t lo, uint32_t hi, double*) {
        for (uint32_t c = lo; c < hi; ++c)
        {
            if (terrain.biome[c] == ocean) continue;
            if (terrain.isRiver[c] != 0 && static_cast<double>(f.ice[c]) < iceMin)
            {
                const bool low = static_cast<double>(f.riverFlow[c]) < lowFraction * static_cast<double>(f.meanFlow[c]);
                f.lowFlowWeeks[c] = low ? bump(f.lowFlowWeeks[c]) : uint16_t(0);
            }
            if (static_cast<double>(f.glacier[c]) >= glacierMin)
            {
                f.glacierWeeks[c] = bump(f.glacierWeeks[c]);
                f.glacierFreeWeeks[c] = 0;
            }
            else
            {
                f.glacierFreeWeeks[c] = bump(f.glacierFreeWeeks[c]);
                f.glacierWeeks[c] = 0;
            }
        }
    });
}
// P9 Passability and counts. Runs after P8, so the flood flags are this week's and P7's level is committed. Per cell (each writes only
// its own): DerivePassability (HydrologyDerive: Frozen, then Deep/Fordable by depth and `isProtected`, then Wet, else Dry; the
// same rule Initialise and load use). Then the integer counts, folded serially: floodedCells (flood flag set), deepCells
// (Passability::Deep), glacierCells (non-Ocean, glacier >= glacier.biome_min). No water store is touched.
void P9Passability(StepContext& ctx)
{
    const HydrologyTerrain& terrain = *ctx.terrain;
    HydrologyFields& f = *ctx.fields;
    const BasinState& basins = *ctx.basins;
    const uint32_t wc = ctx.working->Size();
    const uint32_t* basinOfCell = &(*ctx.basinOfCell)[0];
    ForLocalChunks(ctx, [&](uint32_t lo, uint32_t hi, double*) {
        for (uint32_t c = lo; c < hi; ++c)
        {
            const uint32_t b = basinOfCell[c] < wc ? basinOfCell[c] : kNoBasin;
            f.passability[c] = static_cast<uint8_t>(DerivePassability(terrain, *ctx.params, f, basins, c, b));
        }
    });

    const BiomeIndex ocean = ctx.oceanBiome;
    const double glacierMin = ctx.params->glacierBiomeMin;
    uint32_t flooded = 0, deep = 0, glacier = 0;
    const uint32_t n = f.CellCount();
    for (uint32_t c = 0; c < n; ++c)
    {
        flooded += f.flooded[c] != 0;
        deep += f.passability[c] == static_cast<uint8_t>(Passability::Deep);
        glacier += terrain.biome[c] != ocean && static_cast<double>(f.glacier[c]) >= glacierMin;
    }
    ctx.totals->floodedCells = flooded;
    ctx.totals->deepCells = deep;
    ctx.totals->glacierCells = glacier;
}
// P10 Glacier counters. Only on the week equal to glacier.check_week (direct compare with WaterInput.week). Per non-Ocean cell
// (each writes only its own): snowPack >= glacier.snow_floor (a value exactly at the floor counts) increments snowYears
// (saturating), below resets it to 0. glacierEligible turns on at snowYears >= glacier.onset_years and off when the snow
// clears (the reset). A null snowPack reads 0. Existing glacier mass is untouched (P2 keeps melting it); no water moves.
void P10GlacierCounters(StepContext& ctx)
{
    if (static_cast<int32_t>(ctx.input->week) != ctx.params->glacierCheckWeek) return;
    const HydrologyTerrain& terrain = *ctx.terrain;
    HydrologyFields& f = *ctx.fields;
    const BiomeIndex ocean = ctx.oceanBiome;
    const float* snowPack = ctx.input->snowPack;
    const float floorSnow = ctx.params->glacierSnowFloor;
    const int32_t onset = ctx.params->glacierOnsetYears;
    ForLocalChunks(ctx, [&](uint32_t lo, uint32_t hi, double*) {
        for (uint32_t c = lo; c < hi; ++c)
        {
            if (terrain.biome[c] == ocean) continue;
            const float snow = snowPack ? snowPack[c] : 0.0f;
            if (snow >= floorSnow)
            {
                f.snowYears[c] = static_cast<uint16_t>(std::min<uint32_t>(f.snowYears[c] + 1u, 65535u));
                if (static_cast<int32_t>(f.snowYears[c]) >= onset) f.glacierEligible[c] = 1;
            }
            else
            {
                f.snowYears[c] = 0;
                f.glacierEligible[c] = 0;
            }
        }
    });
}

void P11ClampAndTotals(StepContext& ctx)
{
    WaterTotals& t = *ctx.totals;
    SumStores(*ctx.terrain, ctx.oceanBiome, *ctx.fields, *ctx.basins, t);
    t.error = t.in - (t.seaOut + t.etOut + t.drawOut + t.basinEvapOut) - (t.storage - ctx.storagePrev);
}

} // namespace

void RunPasses(StepContext& ctx)
{
    P0Inputs(ctx);
    P1Freeze(ctx);
    P2Glacier(ctx);
    P3Infiltration(ctx);
    P4EtAndSinks(ctx);
    P5RunoffAndBaseflow(ctx);
    RunCascade(ctx);
    P7BasinLevel(ctx);
    P8FloodplainAndCounters(ctx);
    P9Passability(ctx);
    P10GlacierCounters(ctx);
    P11ClampAndTotals(ctx);
}

} // Draoi::HexWorld::Hydrology
