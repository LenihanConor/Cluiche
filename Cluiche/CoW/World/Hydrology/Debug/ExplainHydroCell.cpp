#include "ExplainHydroCell.h"

#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DraoiHexWorldHydrology/BasinCurve.h>
#include <DraoiHexWorldHydrology/HydrologyDerive.h>
#include <DraoiHexWorldHydrology/HydrologyRouting.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace CoW::Hydrology {

using namespace Draoi::HexWorld::Hydrology;

namespace {

void CopyText(char* dst, size_t cap, const char* src)
{
    std::snprintf(dst, cap, "%s", src ? src : "");
}

bool AddF(HydroCellExplanation& out, const char* label, float v)
{
    char t[96];
    std::snprintf(t, sizeof(t), "%.6g", static_cast<double>(v));
    return AppendExplainRow(out, label, t);
}

bool AddU(HydroCellExplanation& out, const char* label, uint32_t v)
{
    char t[96];
    std::snprintf(t, sizeof(t), "%u", v);
    return AppendExplainRow(out, label, t);
}

const char* PassabilityName(Passability p)
{
    switch (p)
    {
        case Passability::Dry:      return "Dry";
        case Passability::Wet:      return "Wet";
        case Passability::Fordable: return "Fordable";
        case Passability::Deep:     return "Deep";
        case Passability::Frozen:   return "Frozen";
    }
    return "Unknown";
}

// Mirrors DerivePassability's branch order; the value itself always comes from DerivePassability.
PassabilityReason ReasonFor(const HydrologyTerrain& terrain, const HydrologyParameters& params, const HydrologyFields& fields,
                            const BasinState& basins, uint32_t c, uint32_t b)
{
    const bool inundated = IsInundated(terrain, basins, c, b);
    const bool river = terrain.isRiver[c] != 0;
    const float iceFrac = b != kNoBasin ? basins.iceFraction[b] : 0.0f;
    const bool crossing = terrain.isProtected[c] != 0;
    if (inundated && iceFrac >= params.freezeIceCrossingMin) return PassabilityReason::FrozenLake;
    if (river && fields.ice[c] >= params.freezeIceCrossingMin) return PassabilityReason::FrozenRiver;
    if (inundated)
    {
        if (terrain.basinsFromLakesOnly) return crossing ? PassabilityReason::FordableCrossingCap : PassabilityReason::DeepLakesOnly;
        const bool deepByDepth = (basins.level[b] - terrain.bedElevation[c]) * params.basinDepthScale > params.basinFordDepth;
        if (!deepByDepth) return PassabilityReason::FordableShallow;
        return crossing ? PassabilityReason::FordableCrossingCap : PassabilityReason::Deep;
    }
    return fields.flooded[c] != 0 ? PassabilityReason::Wet : PassabilityReason::Dry;
}

} // namespace

bool AppendExplainRow(HydroCellExplanation& out, const char* label, const char* text)
{
    if (out.rowCount >= kMaxExplainRows) return false;
    ExplainRow& r = out.rows[out.rowCount++];
    CopyText(r.label, sizeof(r.label), label);
    CopyText(r.text, sizeof(r.text), text);
    return true;
}

const char* PassabilityReasonText(PassabilityReason reason)
{
    switch (reason)
    {
        case PassabilityReason::Dry:                 return "Dry: not inundated, not flooded";
        case PassabilityReason::Wet:                 return "Wet: flooded flag set";
        case PassabilityReason::FrozenLake:          return "Frozen: basin ice >= ice_crossing_min";
        case PassabilityReason::FrozenRiver:         return "Frozen: river ice >= ice_crossing_min";
        case PassabilityReason::FordableShallow:     return "Fordable: depth <= ford_depth";
        case PassabilityReason::FordableCrossingCap: return "Fordable: crossing cap (protected cell)";
        case PassabilityReason::Deep:                return "Deep: depth > ford_depth";
        case PassabilityReason::DeepLakesOnly:       return "Deep: inundated, lakes-only world";
    }
    return "";
}

HydroCellExplanation ExplainHydroCell(const HydrologySimulation& sim, const HydrologyParameters& params, uint32_t cell)
{
    HydroCellExplanation e;
    if (!sim.IsInitialised() || cell >= sim.Fields().CellCount()) return e;
    e.valid = true;

    const HydrologyTerrain& t = sim.Terrain();
    const HydrologyFields& f = sim.Fields();
    const BasinState& basins = sim.Basins();

    e.surfaceWater = f.surfaceWater[cell]; e.soilMoisture = f.soilMoisture[cell]; e.groundWater = f.groundWater[cell];
    e.riverStore = f.riverStore[cell];     e.riverFlow = f.riverFlow[cell];       e.meanFlow = f.meanFlow[cell];
    e.ice = f.ice[cell];                   e.glacier = f.glacier[cell];
    AddF(e, "Surface water", e.surfaceWater);
    AddF(e, "Soil moisture", e.soilMoisture);
    AddF(e, "Ground water", e.groundWater);
    AddF(e, "River store", e.riverStore);
    AddF(e, "River flow", e.riverFlow);
    AddF(e, "Mean flow", e.meanFlow);
    AddF(e, "Ice", e.ice);
    AddF(e, "Glacier", e.glacier);

    e.isRiver = t.isRiver[cell] != 0;
    e.isProtected = t.isProtected[cell] != 0;
    AppendExplainRow(e, "River cell", e.isRiver ? "yes" : "no");
    AppendExplainRow(e, "Protected crossing", e.isProtected ? "yes" : "no");
    AddF(e, "Elevation", t.elevation[cell]);
    AddF(e, "Bed elevation", t.bedElevation[cell]);

    e.downstream = sim.Downstream()[cell];
    const bool terminal = e.downstream == Dia::Geometry2D::kNoCell;
    e.drop = terminal ? 0.0f : std::max(0.0f, t.elevation[cell] - t.elevation[e.downstream]);
    if (terminal) AppendExplainRow(e, "Downstream cell", "none (terminal)");
    else AddU(e, "Downstream cell", e.downstream);
    e.releaseRate = ReleaseRate(params, e.isRiver, e.drop);
    AddF(e, "Release rate", e.releaseRate);

    // Effective soil capacity = biome-map capacity * the cell's soil_depth_mult. A biome outside the map falls back to
    // the simulation's own per-cell table (it resolves the fallback biome).
    const Draoi::HexWorld::BiomeIndex biome = t.biome[cell];
    e.soilDepthMult = t.soilDepthMult[cell];
    if (biome != Draoi::HexWorld::kNoBiome && biome < Draoi::HexWorld::BiomeRegistry::kMaxBiomes)
    {
        e.soilCapacity = params.soilCapacity[biome];
        e.effectiveSoilCapacity = e.soilCapacity * e.soilDepthMult;
    }
    else
    {
        e.effectiveSoilCapacity = sim.EffectiveSoilCapacity()[cell];
        e.soilCapacity = e.soilDepthMult != 0.0f ? e.effectiveSoilCapacity / e.soilDepthMult : 0.0f;
    }
    AddU(e, "Biome index", biome);
    AddF(e, "Soil capacity (biome)", e.soilCapacity);
    AddF(e, "Soil depth mult", e.soilDepthMult);
    AddF(e, "Effective soil capacity", e.effectiveSoilCapacity);

    if (e.isRiver)
    {
        e.hasFloodRatio = true;
        e.floodThreshold = params.floodBankfullFactor * std::max(e.meanFlow, params.floodMinFlow);
        e.floodRatio = e.floodThreshold > 0.0f ? e.riverFlow / e.floodThreshold : 0.0f;
        AddF(e, "Flood threshold", e.floodThreshold);
        AddF(e, "Flood ratio", e.floodRatio);
    }

    // Working basin containing the cell (scan of the footprints; this is a debug query, not a hot path).
    uint32_t b = kNoBasin;
    for (uint32_t w = 0; w < sim.WorkingBasins().Size() && b == kNoBasin; ++w)
    {
        const BasinRecord& r = t.basins[sim.WorkingBasins()[w]];
        for (uint32_t i = 0; i < r.cellCount; ++i)
            if (t.basinCells[r.firstCell + i] == cell) { b = w; break; }
    }
    if (b != kNoBasin)
    {
        const BasinRecord& r = t.basins[sim.WorkingBasins()[b]];
        BasinCurve curve;
        curve.Build(t, r, params.basinDepthScale);
        e.inBasin = true;
        e.basinId = b;
        e.basinIsLake = r.isLake != 0;
        e.basinLevel = basins.level[b];
        e.basinVolume = basins.volume[b];
        e.basinIceFraction = basins.iceFraction[b];
        e.basinCapacity = curve.Capacity();
        e.percentOfSpill = e.basinCapacity > 0.0f ? 100.0f * e.basinVolume / e.basinCapacity : 0.0f;
        e.spillCell = r.spillCell;
        e.inundated = IsInundated(t, basins, cell, b);
        e.basinDepth = e.inundated ? (e.basinLevel - t.bedElevation[cell]) * params.basinDepthScale : 0.0f;
        AddU(e, "Basin", b);
        AppendExplainRow(e, "Basin kind", e.basinIsLake ? "lake" : "dry");
        AddF(e, "Basin level", e.basinLevel);
        AddF(e, "Basin volume", e.basinVolume);
        AddF(e, "Basin capacity", e.basinCapacity);
        AddF(e, "Percent of spill", e.percentOfSpill);
        AddU(e, "Spill cell", e.spillCell);
        AddF(e, "Basin ice fraction", e.basinIceFraction);
        AddF(e, "Basin depth", e.basinDepth);
    }

    e.passability = DerivePassability(t, params, f, basins, cell, b);
    e.passabilityReason = ReasonFor(t, params, f, basins, cell, b);
    AppendExplainRow(e, "Passability", PassabilityName(e.passability));
    AppendExplainRow(e, "Passability reason", PassabilityReasonText(e.passabilityReason));
    return e;
}

} // namespace CoW::Hydrology
