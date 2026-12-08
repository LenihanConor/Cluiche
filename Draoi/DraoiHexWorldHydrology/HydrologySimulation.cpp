#include <DraoiHexWorldHydrology/HydrologySimulation.h>

#include <DiaObservation/Log/DiaLog.h>
#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DiaPathfinding/GridSearch.h>
#include <DiaPathfinding/HexNeighbours.h>
#include <DraoiHexWorldHydrology/HydrologyDerive.h>

#include <vector>

namespace Draoi::HexWorld::Hydrology {

using Dia::Core::Containers::String256;

namespace {

constexpr uint32_t kUnowned = 0xFFFFFFFFu;

template <class A>
bool CheckLen(const A& a, uint32_t n, const char* name, String256& err)
{
    if (a.Size() == n) return true;
    err.Format("%s has %u entries (expected %u = width*height)", name, a.Size(), n);
    return false;
}

// Validates structure only, in the spec's order; fills err with the first problem.
bool ValidateStructure(const HydrologyTerrain& t, String256& err)
{
    // 1. sizes
    const uint32_t n = static_cast<uint32_t>(t.width) * static_cast<uint32_t>(t.height);
    if (n == 0) { err.Format("terrain is empty (width %u, height %u)", static_cast<uint32_t>(t.width), static_cast<uint32_t>(t.height)); return false; }
    if (!CheckLen(t.elevation, n, "elevation", err) || !CheckLen(t.bedElevation, n, "bedElevation", err) ||
        !CheckLen(t.flowDirection, n, "flowDirection", err) || !CheckLen(t.waterSource, n, "waterSource", err) ||
        !CheckLen(t.isRiver, n, "isRiver", err) || !CheckLen(t.isCrossing, n, "isCrossing", err) ||
        !CheckLen(t.terrainType, n, "terrainType", err) || !CheckLen(t.soilDepthMult, n, "soilDepthMult", err) ||
        !CheckLen(t.biome, n, "biome", err))
        return false;
    const uint32_t basinCount = t.basins.Size();
    for (uint32_t b = 0; b < basinCount; ++b)
    {
        const BasinRecord& r = t.basins[b];
        const uint64_t end = static_cast<uint64_t>(r.firstCell) + r.cellCount;
        if (end > t.basinCells.Size())
        {
            err.Format("basin %u range [%u, +%u) lies outside basinCells (%u entries)", b, r.firstCell, r.cellCount, t.basinCells.Size());
            return false;
        }
    }
    if (!t.IsConsistent()) { err.Format("terrain is not consistent"); return false; }

    // 2. flow directions
    for (uint32_t i = 0; i < n; ++i)
        if (t.flowDirection[i] > 6)
        {
            err.Format("flowDirection[%u] = %u (must be 0..6)", i, static_cast<uint32_t>(t.flowDirection[i]));
            return false;
        }

    // 3. basin cells in range, each cell in exactly one basin
    std::vector<uint32_t> owner(n, kUnowned);
    for (uint32_t b = 0; b < basinCount; ++b)
    {
        const BasinRecord& r = t.basins[b];
        for (uint32_t k = 0; k < r.cellCount; ++k)
        {
            const uint32_t c = t.basinCells[r.firstCell + k];
            if (c >= n)
            {
                err.Format("basinCells[%u] = %u in basin %u is out of range (cell count %u)", r.firstCell + k, c, b, n);
                return false;
            }
            if (owner[c] != kUnowned)
            {
                err.Format("cell %u is in two basins (%u and %u)", c, owner[c], b);
                return false;
            }
            owner[c] = b;
        }
    }

    // 4. spill cells
    for (uint32_t b = 0; b < basinCount; ++b)
    {
        const uint32_t s = t.basins[b].spillCell;
        if (s >= n)
        {
            err.Format("basin %u spillCell = %u is out of range (cell count %u)", b, s, n);
            return false;
        }
        if (owner[s] == b)
        {
            err.Format("basin %u spillCell = %u lies inside its own footprint", b, s);
            return false;
        }
    }

    // 5. bed <= surface
    for (uint32_t i = 0; i < n; ++i)
        if (t.bedElevation[i] > t.elevation[i])
        {
            err.Format("bedElevation[%u] = %.4f is above elevation = %.4f", i, t.bedElevation[i], t.elevation[i]);
            return false;
        }

    // 6. lakes-only worlds: every basin is a lake
    if (t.basinsFromLakesOnly)
        for (uint32_t b = 0; b < basinCount; ++b)
            if (!t.basins[b].isLake)
            {
                err.Format("basin %u has isLake = 0 but basinsFromLakesOnly is set", b);
                return false;
            }
    return true;
}

} // namespace

void HydrologySimulation::BuildWorkingBasins(const HydrologyTerrain& terrain, const HydrologyParameters& params,
                                             Dia::Core::Containers::DynamicArray<uint32_t>& working,
                                             std::vector<BasinCurve>& curves,
                                             Dia::Core::Containers::DynamicArray<uint32_t>& basinOfCell,
                                             uint32_t& dropped) const
{
    const uint32_t n = static_cast<uint32_t>(terrain.width) * terrain.height;
    working.RemoveAll();
    basinOfCell.RemoveAll();
    basinOfCell.Reserve(n + 8);
    for (uint32_t i = 0; i < n; ++i) basinOfCell.Add(kNoBasin);
    dropped = 0;
    const uint32_t basinCount = terrain.basins.Size();
    working.Reserve(basinCount + 8);
    curves.clear();
    curves.resize(basinCount);
    for (uint32_t b = 0; b < basinCount; ++b)
    {
        const BasinRecord& r = terrain.basins[b];
        const uint32_t w = working.Size();
        curves[w].Build(terrain, r, params.basinDepthScale);
        // Tiny depressions (never lakes) are dropped: their cells stay plain land with World Generation's flow.
        if (!r.isLake && (static_cast<int32_t>(r.cellCount) < params.basinMinCells ||
                          curves[w].Capacity() < params.basinMinCapacity))
        {
            ++dropped;
            continue;
        }
        working.Add(b);
        for (uint32_t k = 0; k < r.cellCount; ++k) basinOfCell[terrain.basinCells[r.firstCell + k]] = w;
    }
}

void HydrologySimulation::BuildFlowDirections(const HydrologyTerrain& terrain,
                                              const Dia::Core::Containers::DynamicArray<uint32_t>& working,
                                              const Dia::Core::Containers::DynamicArray<uint32_t>& basinOfCell,
                                              Dia::Core::Containers::DynamicArray<uint8_t>& out) const
{
    const uint32_t n = static_cast<uint32_t>(terrain.width) * terrain.height;
    out.RemoveAll();
    out.Reserve(n + 8);
    for (uint32_t i = 0; i < n; ++i) out.Add(terrain.flowDirection[i]);
    // Lake-only worlds: lake bed equals surface, nothing to override.
    if (terrain.basinsFromLakesOnly) return;

    const Dia::Geometry2D::HexTopology topo(terrain.width, terrain.height);
    const Dia::Pathfinding::HexNeighbours graph(topo);
    Dia::Pathfinding::GridSearchScratch scratch;
    std::vector<uint32_t> steps(n + 1, Dia::Pathfinding::kUnreached);

    for (uint32_t w = 0; w < working.Size(); ++w)
    {
        const BasinRecord& r = terrain.basins[working[w]];
        if (r.cellCount == 0) continue;
        // Pit: lowest bed, ties by lowest cell index.
        uint32_t pit = terrain.basinCells[r.firstCell];
        for (uint32_t k = 1; k < r.cellCount; ++k)
        {
            const uint32_t c = terrain.basinCells[r.firstCell + k];
            if (terrain.bedElevation[c] < terrain.bedElevation[pit] ||
                (terrain.bedElevation[c] == terrain.bedElevation[pit] && c < pit))
                pit = c;
        }
        const Dia::Pathfinding::StepSeed seed{ pit, 0u, 0u };
        const uint32_t* basinOf = &basinOfCell[0];
        Dia::Pathfinding::MultiSourceSteps(graph, &seed, 1u, [basinOf, w](uint32_t c) { return basinOf[c] == w; },
                                           n, steps.data(), nullptr, scratch);

        for (uint32_t k = 0; k < r.cellCount; ++k)
        {
            const uint32_t c = terrain.basinCells[r.firstCell + k];
            if (c == pit) continue;   // keeps World Generation's direction (routes to the basin node later)
            if (steps[c] == Dia::Pathfinding::kUnreached)
            {
                // OPEN ITEM: disconnected footprint. The spec does not define the direction here; the cell keeps
                // World Generation's.
                continue;
            }
            uint32_t bestLow = 6;      // strictly lower bed, lowest bed
            uint32_t bestHop = 6;      // smallest hop distance
            for (uint32_t d = 0; d < Dia::Geometry2D::kHexDirections; ++d)
            {
                const uint32_t nb = topo.NeighbourAt(c, d);
                if (nb == Dia::Geometry2D::kNoCell || basinOfCell[nb] != w) continue;
                if (terrain.bedElevation[nb] < terrain.bedElevation[c] &&
                    (bestLow == 6 || terrain.bedElevation[nb] < terrain.bedElevation[topo.NeighbourAt(c, bestLow)]))
                    bestLow = d;
                if (steps[nb] != Dia::Pathfinding::kUnreached &&
                    (bestHop == 6 || steps[nb] < steps[topo.NeighbourAt(c, bestHop)]))
                    bestHop = d;
            }
            const uint32_t pick = bestLow != 6 ? bestLow : bestHop;
            if (pick != 6) out[c] = static_cast<uint8_t>(pick);
        }
    }
}

void HydrologySimulation::BuildRoutingTables()
{
}

bool HydrologySimulation::Initialise(const HydrologyTerrain& terrain, const HydrologyParameters& params,
                                     const Draoi::HexWorld::BiomeRegistry& biomes, String256& err)
{
    err.Clear();
    if (!ValidateStructure(terrain, err))
    {
        DIA_LOG_WARNING("Hydrology", "Initialise rejected: %s", err.AsCStr());
        return false;
    }

    // Build into temporaries; swap in only on success.
    const uint32_t n = static_cast<uint32_t>(terrain.width) * terrain.height;
    HydrologyTerrain newTerrain = terrain;
    HydrologyFields  newFields;
    BasinState       newBasins;
    Dia::Core::Containers::DynamicArray<uint32_t> newWorking, newBasinOfCell;
    std::vector<BasinCurve> newCurves;
    uint32_t newDropped = 0;
    BuildWorkingBasins(newTerrain, params, newWorking, newCurves, newBasinOfCell, newDropped);
    Dia::Core::Containers::DynamicArray<uint8_t> newFlow;
    BuildFlowDirections(newTerrain, newWorking, newBasinOfCell, newFlow);
    const uint32_t workingCount = newWorking.Size();
    newFields.Resize(n);
    newBasins.Resize(workingCount);

    // Effective soil capacity; unknown biome indices resolve to the registry fallback row.
    const BiomeIndex ocean = biomes.Role(BiomeRole::Ocean);
    const BiomeIndex fallback = biomes.Role(BiomeRole::Fallback);
    Dia::Core::Containers::DynamicArray<float> newCapacity;
    newCapacity.Reserve(n + 8);
    for (uint32_t c = 0; c < n; ++c)
    {
        BiomeIndex b = newTerrain.biome[c];
        if (b == kNoBiome || b >= biomes.Count()) b = fallback;
        newCapacity.Add(params.soilCapacity[b] * newTerrain.soilDepthMult[c]);
    }

    // Lake footprints hold no land stores.
    Dia::Core::Containers::DynamicArray<uint8_t> inLake;
    inLake.Reserve(n + 8);
    for (uint32_t c = 0; c < n; ++c) inLake.Add(0);
    for (uint32_t w = 0; w < workingCount; ++w)
    {
        const BasinRecord& r = newTerrain.basins[newWorking[w]];
        if (!r.isLake) continue;
        for (uint32_t k = 0; k < r.cellCount; ++k) inLake[newTerrain.basinCells[r.firstCell + k]] = 1;
    }
    const float groundSeed = params.initGroundFraction * params.soilGwCapacity;
    for (uint32_t c = 0; c < n; ++c)
    {
        if (inLake[c] || newTerrain.biome[c] == ocean) continue;
        newFields.soilMoisture[c] = params.initSoilFraction * newCapacity[c];
        newFields.groundWater[c]  = groundSeed;
    }

    for (uint32_t w = 0; w < workingCount; ++w)
        newBasins.volume[w] = newTerrain.basins[newWorking[w]].isLake ? newCurves[w].Capacity() : 0.0f;

    RederiveCommitted(newTerrain, params, biomes, newCurves.data(), newBasinOfCell.Size() ? &newBasinOfCell[0] : nullptr,
                      workingCount, newFields, newBasins);

    mTerrain = std::move(newTerrain);
    mFields  = std::move(newFields);
    mBasins  = std::move(newBasins);
    mWorkingBasins = std::move(newWorking);
    mCurves = std::move(newCurves);
    mBasinOfCell = std::move(newBasinOfCell);
    mEffectiveSoilCapacity = std::move(newCapacity);
    mFlowDirection = std::move(newFlow);
    mDroppedBasinCount = newDropped;
    DIA_LOG_INFO("Hydrology", "Initialise: %u basins dropped as tiny depressions", newDropped);
    BuildRoutingTables();
    mInitialised = true;
    return true;
}

} // namespace Draoi::HexWorld::Hydrology
