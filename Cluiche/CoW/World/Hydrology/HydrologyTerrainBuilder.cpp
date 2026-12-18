#include <World/Hydrology/HydrologyTerrainBuilder.h>

#include <DiaCore/CRC/StringCRC.h>
#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DiaPathfinding/GridSearch.h>
#include <DiaPathfinding/HexNeighbours.h>
#include <DraoiHexWorldTerrain/TerrainRules.h>

#include <algorithm>
#include <vector>

namespace CoW {
namespace Hydrology {

namespace {

using Dia::Core::StringCRC;
using Dia::Core::Containers::String256;
using namespace Draoi::HexWorld;
using namespace Draoi::HexWorld::Hydrology;

const StringCRC kSlot("terrain");

bool Require(const WorldCellFields& f, const char* field, String256& err)
{
    if (f.Has(kSlot, StringCRC(field))) { return true; }
    err.Format("terrain field terrain.%s is not registered", field);
    return false;
}

// Spill cell of a footprint (ascending cell indices): lowest outside cell that a footprint cell flows into, else the
// lowest outside neighbour; ties go to the lowest index. kNoCell when the footprint has no outside neighbour.
uint32_t FindSpill(const std::vector<uint32_t>& cells, const std::vector<uint32_t>& label, uint32_t id,
                   const std::vector<uint8_t>& flow, const std::vector<float>& elevation,
                   const Dia::Geometry2D::HexTopology& topo)
{
    uint32_t flowSpill = Dia::Geometry2D::kNoCell, anySpill = Dia::Geometry2D::kNoCell;
    auto better = [&](uint32_t cand, uint32_t best) {
        return best == Dia::Geometry2D::kNoCell || elevation[cand] < elevation[best]
            || (elevation[cand] == elevation[best] && cand < best);
    };
    for (uint32_t c : cells)
    {
        for (uint32_t d = 0; d < Dia::Geometry2D::kHexDirections; ++d)
        {
            const uint32_t nb = topo.NeighbourAt(c, d);
            if (nb == Dia::Geometry2D::kNoCell || label[nb] == id) { continue; }
            if (better(nb, anySpill)) { anySpill = nb; }
            if (flow[c] == d && better(nb, flowSpill)) { flowSpill = nb; }
        }
    }
    return flowSpill != Dia::Geometry2D::kNoCell ? flowSpill : anySpill;
}

// Fallback for a world with no bed array: lake-only table from the connected components of Lake-role cells, bed =
// surface minus terrain.basin_depth on lake cells.
bool BuildLakeOnlyTable(const Cell* cells, uint32_t n, const GridDimensions& dims, BiomeIndex lakeBiome,
                        const std::vector<float>& elevation, const std::vector<float>& depth,
                        const std::vector<uint8_t>& flow, HydrologyTerrain& t, String256& err)
{
    const Dia::Geometry2D::HexTopology topo(dims.width, dims.height);
    const Dia::Pathfinding::HexNeighbours graph(topo);
    Dia::Pathfinding::GridSearchScratch scratch;
    std::vector<uint32_t> label(n, Dia::Pathfinding::kUnreached), sizes(n, 0u);
    const uint32_t lakeCount = Dia::Pathfinding::ConnectedComponents(
        graph, [&](uint32_t c) { return lakeBiome != kNoBiome && cells[c].biome == lakeBiome; }, label.data(),
        sizes.data(), scratch);
    std::vector<std::vector<uint32_t>> footprint(lakeCount);
    for (uint32_t c = 0; c < n; ++c)
    {
        if (label[c] != Dia::Pathfinding::kUnreached) { footprint[label[c]].push_back(c); }
    }
    t.basinCells.Reserve(n + 8);
    t.basins.Reserve(lakeCount + 8);
    for (uint32_t id = 0; id < lakeCount; ++id)
    {
        const std::vector<uint32_t>& fp = footprint[id];
        float surface = elevation[fp[0]];
        for (uint32_t c : fp) { surface = std::max(surface, elevation[c]); }
        const uint32_t spill = FindSpill(fp, label, id, flow, elevation, topo);
        if (spill == Dia::Geometry2D::kNoCell)
        {
            err.Format("lake basin %u (first cell %u) has no cell outside its footprint", id, fp[0]);
            return false;
        }
        if (elevation[spill] > surface)
        {
            err.Format("spill cell above spill height: lake basin %u, cell %u (elevation %.4f > %.4f)", id, spill,
                       elevation[spill], surface);
            return false;
        }
        BasinRecord r{};
        r.firstCell = t.basinCells.Size();
        r.cellCount = static_cast<uint32_t>(fp.size());
        r.spillHeight = surface;
        r.spillCell = spill;
        r.isLake = 1;
        for (uint32_t c : fp)
        {
            t.basinCells.Add(c);
            t.elevation[c] = surface;
            t.bedElevation[c] = surface - depth[c];
            t.isRiver[c] = 0;
        }
        t.basins.Add(r);
    }
    t.basinsFromLakesOnly = true;
    return true;
}

// Persisted path: bedElevation, the basin table and the lakes-only flag come from the world. A basin is a lake when all of
// its cells are lake cells (waterSource == Lake); lake cells are never rivers. A basin with no pour point (spillCell -1)
// cannot hold or route water and is left out of the table. Every basin of a lakes-only table is a lake.
bool CopyPersistedBasins(const WorldStructure& world, uint32_t n, HydrologyTerrain& t, String256& err)
{
    const Cell* cells = world.Cells();
    for (uint32_t i = 0; i < n; ++i) { t.bedElevation[i] = world.bedElevation[i]; }
    t.basinCells.Reserve(n + 8);
    t.basins.Reserve(static_cast<uint32_t>(world.basins.size()) + 8);
    for (size_t b = 0; b < world.basins.size(); ++b)
    {
        const WorldBasin& wb = world.basins[b];
        if (wb.cells.empty() || wb.spillCell < 0) { continue; }
        if (static_cast<uint32_t>(wb.spillCell) >= n)
        {
            err.Format("basin %u spill cell %d is outside the grid", static_cast<uint32_t>(b), wb.spillCell);
            return false;
        }
        bool lake = true;
        bool spillInside = false;
        for (int c : wb.cells)
        {
            if (c < 0 || static_cast<uint32_t>(c) >= n)
            {
                err.Format("basin %u has cell %d outside the grid", static_cast<uint32_t>(b), c);
                return false;
            }
            lake = lake && cells[c].waterSource == WaterSource::Lake;
            spillInside = spillInside || c == wb.spillCell;
        }
        if (spillInside)
        {
            err.Format("basin %u spill cell %d lies inside its own basin", static_cast<uint32_t>(b), wb.spillCell);
            return false;
        }
        BasinRecord r{};
        r.firstCell = t.basinCells.Size();
        r.cellCount = static_cast<uint32_t>(wb.cells.size());
        r.spillHeight = wb.spillHeight;
        r.spillCell = static_cast<uint32_t>(wb.spillCell);
        r.isLake = (lake || world.basinsFromLakesOnly) ? 1 : 0;
        for (int c : wb.cells)
        {
            t.basinCells.Add(static_cast<uint32_t>(c));
            if (r.isLake) { t.isRiver[c] = 0; }
        }
        t.basins.Add(r);
    }
    t.basinsFromLakesOnly = world.basinsFromLakesOnly;
    return true;
}

} // namespace

bool BuildHydrologyTerrain(const WorldStructure& world, WorldCellFields& terrain, const BiomeRegistry& biomes,
                           const TerrainRules* rules, HydrologyTerrain& out, String256& err)
{
    out = HydrologyTerrain();
    err.Clear();
    const int count = world.CellCount();
    if (count <= 0 || world.dimensions.width <= 0 || world.dimensions.height <= 0
        || world.dimensions.width > 65535 || world.dimensions.height > 65535
        || count != world.dimensions.width * world.dimensions.height)
    {
        err.Format("world is empty or its cell count (%d) does not match %d x %d", count, world.dimensions.width,
                   world.dimensions.height);
        return false;
    }
    if (!Require(terrain, "flow_direction", err) || !Require(terrain, "terrain_type", err)
        || !Require(terrain, "is_river", err) || !Require(terrain, "is_protected", err))
    {
        return false;
    }

    const uint32_t n = static_cast<uint32_t>(count);
    const StringCRC fFlow("flow_direction"), fType("terrain_type"), fRiver("is_river"), fProt("is_protected");
    const StringCRC fDepth("basin_depth"), fAcc("flow_accumulation");
    const bool hasDepth = terrain.Has(kSlot, fDepth), hasAcc = terrain.Has(kSlot, fAcc);
    const BiomeIndex lakeBiome = biomes.Role(BiomeRole::Lake);
    const Cell* cells = world.Cells();

    HydrologyTerrain t;
    t.width = static_cast<uint16_t>(world.dimensions.width);
    t.height = static_cast<uint16_t>(world.dimensions.height);
    std::vector<float> elevation(n), depth(n, 0.0f);
    std::vector<uint8_t> flow(n);
    t.elevation.Reserve(n + 8);        t.bedElevation.Reserve(n + 8);   t.flowDirection.Reserve(n + 8);
    t.waterSource.Reserve(n + 8);      t.isRiver.Reserve(n + 8);        t.isProtected.Reserve(n + 8);
    t.flowAccumulation.Reserve(n + 8); t.terrainType.Reserve(n + 8);    t.soilDepthMult.Reserve(n + 8);
    t.biome.Reserve(n + 8);
    for (uint32_t i = 0; i < n; ++i)
    {
        terrain.SetCell(i);
        const float dir = terrain.GetFloat(kSlot, fFlow);
        flow[i] = (dir >= 0.0f && dir < 6.0f) ? static_cast<uint8_t>(dir) : static_cast<uint8_t>(6);
        const float type = terrain.GetFloat(kSlot, fType);
        const uint8_t typeId = type >= 0.0f && type < 255.0f ? static_cast<uint8_t>(type) : static_cast<uint8_t>(0);
        float soil = 1.0f;
        if (rules != nullptr && typeId < TerrainRules::kTerrainTypeCount) { soil = rules->terrainSoilDepthMult[typeId]; }
        elevation[i] = cells[i].elevation;
        if (hasDepth) { depth[i] = std::max(0.0f, terrain.GetFloat(kSlot, fDepth)); }
        t.elevation.Add(cells[i].elevation);
        t.bedElevation.Add(cells[i].elevation);
        t.flowDirection.Add(flow[i]);
        t.waterSource.Add(static_cast<uint8_t>(cells[i].waterSource));
        t.isRiver.Add(terrain.GetBool(kSlot, fRiver) ? 1 : 0);
        t.isProtected.Add(terrain.GetBool(kSlot, fProt) ? 1 : 0);
        t.flowAccumulation.Add(hasAcc ? terrain.GetFloat(kSlot, fAcc) : 0.0f);
        t.terrainType.Add(typeId);
        t.soilDepthMult.Add(soil);
        t.biome.Add(cells[i].biome);
    }

    if (world.bedElevation.size() == n)
    {
        // Persisted data (World Generation amendment 8): bed and the basin table come from the world.
        if (!CopyPersistedBasins(world, n, t, err))
        {
            out = HydrologyTerrain();
            return false;
        }
    }
    else if (!BuildLakeOnlyTable(cells, n, world.dimensions, lakeBiome, elevation, depth, flow, t, err))
    {
        // Hand-built world without bed data: lake-only table from the Lake-role cells, bed = elevation - basin_depth.
        out = HydrologyTerrain();
        return false;
    }

    if (!t.IsConsistent())
    {
        err.Format("hydrology terrain is not consistent");
        return false;
    }
    out = std::move(t);
    return true;
}

} // namespace Hydrology
} // namespace CoW
