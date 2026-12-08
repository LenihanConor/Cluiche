#include <DraoiHexWorldHydrology/HydrologySimulation.h>

#include <DiaObservation/Log/DiaLog.h>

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

bool HydrologySimulation::Initialise(const HydrologyTerrain& terrain, const HydrologyParameters& params,
                                     const Draoi::HexWorld::BiomeRegistry& biomes, String256& err)
{
    (void)params; (void)biomes;
    err.Clear();
    if (!ValidateStructure(terrain, err))
    {
        DIA_LOG_WARNING("Hydrology", "Initialise rejected: %s", err.AsCStr());
        return false;
    }

    // Build into temporaries; swap in only on success.
    HydrologyTerrain newTerrain = terrain;
    HydrologyFields  newFields;
    BasinState       newBasins;
    newFields.Resize(static_cast<uint32_t>(terrain.width) * terrain.height);
    newBasins.Resize(terrain.basins.Size());

    mTerrain = std::move(newTerrain);
    mFields  = std::move(newFields);
    mBasins  = std::move(newBasins);
    mInitialised = true;
    return true;
}

} // namespace Draoi::HexWorld::Hydrology
