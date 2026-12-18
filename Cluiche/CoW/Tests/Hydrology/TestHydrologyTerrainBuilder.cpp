// BuildHydrologyTerrain: carries the world and terrain cell fields into HydrologyTerrain (ACs 5, 6 builder half, 7 builder half, 58).
#include <gtest/gtest.h>

#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestGrids.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestParams.h>
#include <DraoiHexWorldTerrain/WorldGenSession.h>
#include <DraoiHexWorldTerrain/WorldLayerSource.h>
#include <World/WorldGen/CoWTesting/CoWTerrainRulesTestHelpers.h>
#include <DraoiHexWorldTerrain/TerrainRules.h>
#include <World/Hydrology/HydrologyTerrainBuilder.h>

#include <filesystem>
#include <string>
#include <vector>

namespace {

using Dia::Core::StringCRC;
using Dia::Core::Containers::String256;
using namespace Draoi::HexWorld;
using namespace Draoi::HexWorld::Hydrology;

constexpr int kW = 6, kH = 5;

// A hand-built world plus a terrain slot whose fields read plain float arrays.
struct Fixture
{
    WorldStructure world;
    std::vector<float> flow, type, river, prot, depth, acc;
    WorldCellFields fields;
    BiomeIndex lake = 0, land = 0;

    static float Read(const void* ctx, uint32_t cell) { return (*static_cast<const std::vector<float>*>(ctx))[cell]; }
    void Reg(const char* name, const std::vector<float>& v)
    {
        FieldReader r{};
        r.getFloat = &Read;
        r.ctx = &v;
        fields.Register(StringCRC("terrain"), StringCRC(name), r);
    }

    explicit Fixture(bool registerAll = true)
    {
        const BiomeRegistry& reg = Draoi::HexWorld::Testing::ShippedBiomeRegistry();
        lake = reg.Role(BiomeRole::Lake);
        land = reg.Role(BiomeRole::Fallback);
        world.Resize({ kW, kH });
        const size_t n = kW * kH;
        flow.assign(n, 6.0f); type.assign(n, 4.0f); river.assign(n, 0.0f); prot.assign(n, 0.0f);
        depth.assign(n, 0.0f); acc.assign(n, 0.0f);
        for (int i = 0; i < kW * kH; ++i)
        {
            Cell& c = world.Cells()[i];
            c.elevation = 10.0f;
            c.biome = land;
            c.terrain = TerrainType::Lowland;
        }
        if (registerAll)
        {
            Reg("flow_direction", flow); Reg("terrain_type", type); Reg("is_river", river);
            Reg("is_protected", prot);   Reg("basin_depth", depth); Reg("flow_accumulation", acc);
        }
    }
    uint32_t Idx(int x, int y) const { return static_cast<uint32_t>(y * kW + x); }
    void MakeLake(uint32_t cell, float surface, float cellDepth)
    {
        world.Cells()[cell].biome = lake;
        world.Cells()[cell].elevation = surface;
        depth[cell] = cellDepth;
    }
};

bool Build(Fixture& f, HydrologyTerrain& out, String256& err, const TerrainRules* rules = nullptr)
{
    return CoW::Hydrology::BuildHydrologyTerrain(f.world, f.fields, Draoi::HexWorld::Testing::ShippedBiomeRegistry(), rules, out, err);
}

} // namespace

// AC 5: the builder carries dimensions, elevation, bed, flow direction, water source, river flag, biome and accumulation.
TEST(HydrologyTerrainBuilder, CarriesTheWorldFields)
{
    Fixture f;
    f.world.Cells()[7].elevation = 3.5f;
    f.world.Cells()[7].waterSource = WaterSource::River;
    f.world.Cells()[7].biome = f.land;
    f.river[7] = 1.0f;
    f.flow[7] = 4.0f;
    f.flow[8] = 2.0f;
    f.acc[7] = 12.0f;
    HydrologyTerrain t;
    String256 err;
    ASSERT_TRUE(Build(f, t, err)) << err.AsCStr();
    EXPECT_EQ(t.width, kW);
    EXPECT_EQ(t.height, kH);
    ASSERT_TRUE(t.IsConsistent());
    EXPECT_EQ(t.elevation[7], 3.5f);
    EXPECT_EQ(t.bedElevation[7], 3.5f);
    EXPECT_EQ(t.elevation[0], 10.0f);
    EXPECT_EQ(t.isRiver[7], 1);
    EXPECT_EQ(t.isRiver[8], 0);
    EXPECT_EQ(t.flowDirection[7], 4);
    EXPECT_EQ(t.flowDirection[8], 2);
    EXPECT_EQ(t.flowDirection[0], 6);
    EXPECT_EQ(t.waterSource[7], static_cast<uint8_t>(WaterSource::River));
    EXPECT_EQ(t.biome[7], f.land);
    EXPECT_EQ(t.flowAccumulation[7], 12.0f);
    EXPECT_EQ(t.flowAccumulation[0], 0.0f);
}

// AC 5: isProtected comes from terrain.is_protected (the MarkProtected helper marks the expected set).
TEST(HydrologyTerrainBuilder, IsProtectedIsReadFromTheTerrainSlot)
{
    HydrologyTerrain expected = TestGridDetail::BlankSized(kW, kH);
    Dia::Core::Containers::DynamicArray<uint32_t> corridor, pass, cross, sites, none;
    corridor.Reserve(4); pass.Reserve(4); cross.Reserve(4); sites.Reserve(4); none.Reserve(4);
    corridor.Add(3); pass.Add(9); cross.Add(14); sites.Add(20);
    MarkProtected(expected, corridor, pass, cross, sites);

    Fixture f;
    for (uint32_t i = 0; i < expected.isProtected.Size(); ++i) f.prot[i] = expected.isProtected[i] ? 1.0f : 0.0f;
    HydrologyTerrain t;
    String256 err;
    ASSERT_TRUE(Build(f, t, err)) << err.AsCStr();
    for (uint32_t i = 0; i < expected.isProtected.Size(); ++i) EXPECT_EQ(t.isProtected[i], expected.isProtected[i]) << i;
    EXPECT_EQ(t.isProtected[3], 1);
    EXPECT_EQ(t.isProtected[4], 0);
}

// AC 58: terrainType and soilDepthMult carry through from terrain data (rules table indexed by terrain type).
TEST(HydrologyTerrainBuilder, TerrainTypeAndSoilDepthMultCarryThrough)
{
    TerrainRules rules;
    for (uint32_t i = 0; i < TerrainRules::kTerrainTypeCount; ++i) rules.terrainSoilDepthMult[i] = 0.1f * static_cast<float>(i + 1);
    Fixture f;
    f.type[0] = static_cast<float>(TerrainType::Mountain);
    f.type[1] = static_cast<float>(TerrainType::Lowland);
    f.type[2] = static_cast<float>(TerrainType::Hills);
    HydrologyTerrain t;
    String256 err;
    ASSERT_TRUE(Build(f, t, err, &rules)) << err.AsCStr();
    EXPECT_EQ(t.terrainType[0], static_cast<uint8_t>(TerrainType::Mountain));
    EXPECT_EQ(t.terrainType[1], static_cast<uint8_t>(TerrainType::Lowland));
    EXPECT_EQ(t.soilDepthMult[0], rules.terrainSoilDepthMult[static_cast<uint32_t>(TerrainType::Mountain)]);
    EXPECT_EQ(t.soilDepthMult[1], rules.terrainSoilDepthMult[static_cast<uint32_t>(TerrainType::Lowland)]);
    EXPECT_EQ(t.soilDepthMult[2], rules.terrainSoilDepthMult[static_cast<uint32_t>(TerrainType::Hills)]);
    EXPECT_NE(t.soilDepthMult[0], t.soilDepthMult[1]);

    HydrologyTerrain neutral;
    ASSERT_TRUE(Build(f, neutral, err)) << err.AsCStr();
    EXPECT_EQ(neutral.soilDepthMult[0], 1.0f);
    EXPECT_EQ(neutral.terrainType[0], static_cast<uint8_t>(TerrainType::Mountain));
}

// AC 6 builder half: with no basin table in the world, a lake-only table is built and the flag is set.
TEST(HydrologyTerrainBuilder, BuildsALakeOnlyTableAndSetsTheFlag)
{
    Fixture f;
    const Dia::Geometry2D::HexTopology topo(kW, kH);
    const uint32_t a = f.Idx(1, 1), b = topo.NeighbourAt(a, 1);   // two adjacent lake cells: one footprint
    const uint32_t c = f.Idx(4, 3);                                // a separate lake
    f.MakeLake(a, 9.0f, 1.0f);
    f.MakeLake(b, 9.0f, 2.0f);
    f.MakeLake(c, 8.0f, 0.5f);
    f.river[a] = 1.0f;                                             // a lake cell is never a river
    f.flow[a] = 4.0f;                                              // flows S, so its S neighbour is the spill
    const uint32_t spillA = topo.NeighbourAt(a, 4);
    f.world.Cells()[spillA].elevation = 9.0f;                      // level with the surface (not above)
    f.world.Cells()[topo.NeighbourAt(a, 0)].elevation = 8.0f;      // a lower rim cell that is not flowed into
    f.world.Cells()[topo.NeighbourAt(c, 4)].elevation = 7.5f;      // the second lake's rim (no flow: lowest neighbour)
    HydrologyTerrain t;
    String256 err;
    ASSERT_TRUE(Build(f, t, err)) << err.AsCStr();
    EXPECT_TRUE(t.basinsFromLakesOnly);
    ASSERT_EQ(t.basins.Size(), 2u);
    EXPECT_EQ(t.basins[0].cellCount, 2u);
    EXPECT_EQ(t.basins[1].cellCount, 1u);
    EXPECT_EQ(t.basins[0].isLake, 1);
    EXPECT_EQ(t.basins[0].spillHeight, 9.0f);
    EXPECT_EQ(t.basins[0].spillCell, spillA);
    EXPECT_EQ(t.basins[1].spillHeight, 8.0f);
    EXPECT_EQ(t.basinCells[t.basins[0].firstCell], std::min(a, b));
    EXPECT_EQ(t.bedElevation[a], 8.0f);
    EXPECT_EQ(t.bedElevation[b], 7.0f);
    EXPECT_EQ(t.bedElevation[c], 7.5f);
    EXPECT_EQ(t.elevation[a], 9.0f);
    EXPECT_EQ(t.isRiver[a], 0);
    EXPECT_TRUE(t.IsConsistent());
}

TEST(HydrologyTerrainBuilder, NoLakesGivesAnEmptyTableStillFlaggedLakesOnly)
{
    Fixture f;
    HydrologyTerrain t;
    String256 err;
    ASSERT_TRUE(Build(f, t, err)) << err.AsCStr();
    EXPECT_EQ(t.basins.Size(), 0u);
    EXPECT_TRUE(t.basinsFromLakesOnly);
}

// AC 7 builder half: a world F1 Initialise would reject returns a named reason and leaves `out` empty.
TEST(HydrologyTerrainBuilder, RejectsALakeWhoseSpillIsAboveTheSurface)
{
    Fixture f;
    f.MakeLake(f.Idx(2, 2), 9.0f, 1.0f);   // every neighbour is 10: a bowl, spill above the lake surface
    HydrologyTerrain t;
    String256 err;
    EXPECT_FALSE(Build(f, t, err));
    EXPECT_NE(std::string(err.AsCStr()).find("spill cell above spill height"), std::string::npos) << err.AsCStr();
    EXPECT_EQ(t.width, 0);
    EXPECT_EQ(t.basins.Size(), 0u);
}

TEST(HydrologyTerrainBuilder, RejectsAWorldThatIsOneLake)
{
    Fixture f;
    for (uint32_t i = 0; i < static_cast<uint32_t>(kW * kH); ++i) f.MakeLake(i, 9.0f, 1.0f);
    HydrologyTerrain t;
    String256 err;
    EXPECT_FALSE(Build(f, t, err));
    EXPECT_NE(std::string(err.AsCStr()).find("no cell outside its footprint"), std::string::npos) << err.AsCStr();
}

TEST(HydrologyTerrainBuilder, RejectsAnEmptyWorld)
{
    Fixture f;
    f.world.Resize({ 0, 0 });
    HydrologyTerrain t;
    String256 err;
    EXPECT_FALSE(Build(f, t, err));
    EXPECT_GT(err.Length(), 0u);
}

TEST(HydrologyTerrainBuilder, RejectsAMissingRequiredFieldByName)
{
    Fixture f(false);
    f.Reg("terrain_type", f.type);
    f.Reg("is_river", f.river);
    f.Reg("is_protected", f.prot);   // flow_direction missing
    HydrologyTerrain t;
    String256 err;
    EXPECT_FALSE(Build(f, t, err));
    EXPECT_NE(std::string(err.AsCStr()).find("terrain.flow_direction"), std::string::npos) << err.AsCStr();
}

// ---- World Generation amendment 8 (task 20): bed and basin table come from the world ---------------------------------------

namespace
{

// Terrain-slot fields read off a real world's cells (flow = Cell::downstream, type = Cell::terrain, river = water source).
struct WorldFields
{
    std::vector<float> flow, type, river, prot;
    WorldCellFields fields;

    static float Read(const void* ctx, uint32_t cell) { return (*static_cast<const std::vector<float>*>(ctx))[cell]; }
    void Reg(const char* name, const std::vector<float>& v)
    {
        FieldReader r{};
        r.getFloat = &Read;
        r.ctx = &v;
        fields.Register(StringCRC("terrain"), StringCRC(name), r);
    }
    // `session` (optional) supplies the generator's own flow_direction, terrain_type and river_mask layers; without it
    // they are read off the cells.
    explicit WorldFields(const WorldStructure& w, const WorldGenSession* session = nullptr)
    {
        const int n = w.CellCount();
        if (session != nullptr)
        {
            const uint32_t count = static_cast<uint32_t>(n);
            flow.assign(count, 0.0f); type.assign(count, 0.0f); river.assign(count, 0.0f); prot.assign(count, 0.0f);
            const struct { const char* id; std::vector<float>* dst; } layers[] = {
                { "worldgen.flow_direction", &flow }, { "worldgen.terrain_type", &type }, { "worldgen.river_mask", &river } };
            for (const auto& l : layers)
            {
                const WorldLayerDesc* d = WorldLayerSource::Find(l.id);
                if (d == nullptr) { ADD_FAILURE() << l.id; } else { d->read(*session, l.dst->data(), count); }
            }
            Reg("flow_direction", flow); Reg("terrain_type", type); Reg("is_river", river); Reg("is_protected", prot);
            return;
        }
        for (int i = 0; i < n; ++i)
        {
            const Cell& c = w.Cells()[i];
            flow.push_back(static_cast<float>(c.downstream));
            type.push_back(static_cast<float>(c.terrain));
            river.push_back(c.waterSource == WaterSource::River ? 1.0f : 0.0f);
            prot.push_back(0.0f);
        }
        Reg("flow_direction", flow); Reg("terrain_type", type); Reg("is_river", river); Reg("is_protected", prot);
    }
};

bool BuildFromWorld(const WorldStructure& w, HydrologyTerrain& out, String256& err, const WorldGenSession* session = nullptr)
{
    WorldFields f(w, session);
    return CoW::Hydrology::BuildHydrologyTerrain(w, f.fields, Draoi::HexWorld::Testing::ShippedBiomeRegistry(), nullptr, out, err);
}

bool HasNonLakeBasin(const HydrologyTerrain& t)
{
    for (uint32_t b = 0; b < t.basins.Size(); ++b) { if (!t.basins[b].isLake) { return true; } }
    return false;
}

void ExpectInitialises(const HydrologyTerrain& t)
{
    String256 err;
    HydrologySimulation sim;
    EXPECT_TRUE(sim.Initialise(t, Draoi::HexWorld::Hydrology::MakeTestParameters(Draoi::HexWorld::Testing::ShippedBiomeRegistry()), Draoi::HexWorld::Testing::ShippedBiomeRegistry(), err))
        << err.AsCStr();
}

bool SameTerrain(const HydrologyTerrain& a, const HydrologyTerrain& b)
{
    if (a.basins.Size() != b.basins.Size() || a.basinCells.Size() != b.basinCells.Size()) { return false; }
    for (uint32_t i = 0; i < a.basinCells.Size(); ++i) { if (a.basinCells[i] != b.basinCells[i]) { return false; } }
    for (uint32_t i = 0; i < a.basins.Size(); ++i)
    {
        const BasinRecord &x = a.basins[i], &y = b.basins[i];
        if (x.firstCell != y.firstCell || x.cellCount != y.cellCount || x.spillHeight != y.spillHeight
            || x.spillCell != y.spillCell || x.isLake != y.isLake) { return false; }
    }
    for (uint32_t i = 0; i < a.bedElevation.Size(); ++i) { if (a.bedElevation[i] != b.bedElevation[i]) { return false; } }
    return a.basinsFromLakesOnly == b.basinsFromLakesOnly;
}

} // namespace

// A freshly generated world carries every Stage 5 basin: the terrain has more than the lakes, bed from the world, flag false.
TEST(HydrologyTerrainBuilder, FreshWorldCarriesTheGeneratedBasinTable)
{
    bool found = false;
    for (uint64_t run = 0; run < 24; ++run)
    {
        const uint64_t seed = run % 12 + 1;
        const bool small = run >= 12;
        CoW::WorldGeneration::TestSession s;
        Json::Value a(Json::objectValue);
        a["seed"] = static_cast<Json::UInt64>(seed);
        if (small) { a["size"] = "Small"; }
        ASSERT_TRUE(s.Set(a)["success"].asBool());
        Dia::Maths::RandomStream rng{ 1 };
        for (int i = 0; i < 400 && (s.IsDirty() || s.IsGenerating() || s.Revision() == 0); ++i) { s.Tick(rng); }
        const WorldStructure& w = s.World();
        ASSERT_FALSE(w.basinsFromLakesOnly);
        ASSERT_EQ(w.bedElevation.size(), static_cast<size_t>(w.CellCount()));

        HydrologyTerrain t;
        String256 err;
        ASSERT_TRUE(BuildFromWorld(w, t, err, &s)) << "seed " << seed << ": " << err.AsCStr();
        EXPECT_FALSE(t.basinsFromLakesOnly);
        EXPECT_TRUE(t.IsConsistent());
        for (uint32_t i = 0; i < t.bedElevation.Size(); ++i) { ASSERT_EQ(t.bedElevation[i], w.bedElevation[i]) << i; }
        if (!HasNonLakeBasin(t)) { continue; }
        found = true;
        EXPECT_GT(t.basins.Size(), 0u);
        for (uint32_t b = 0; b < t.basins.Size(); ++b)
        {
            const BasinRecord& r = t.basins[b];
            bool allLake = true;
            for (uint32_t k = 0; k < r.cellCount; ++k)
            {
                allLake = allLake && w.Cells()[t.basinCells[r.firstCell + k]].waterSource == WaterSource::Lake;
            }
            EXPECT_EQ(r.isLake != 0, allLake) << "basin " << b;
        }
        {
            String256 initErr;
            HydrologySimulation sim;
            const BiomeRegistry& reg = Draoi::HexWorld::Testing::ShippedBiomeRegistry();
            EXPECT_TRUE(sim.Initialise(t, Draoi::HexWorld::Hydrology::MakeTestParameters(reg), reg, initErr))
                << "seed " << seed << (small ? " Small" : " default") << ": " << initErr.AsCStr();
        }
        HydrologyTerrain again;
        ASSERT_TRUE(BuildFromWorld(w, again, err, &s)) << err.AsCStr();
        EXPECT_TRUE(SameTerrain(t, again)) << "building twice must give identical terrain";
    }
    EXPECT_TRUE(found) << "no seed in 1..12 produced a non-lake basin";
}

// The shipped baked coast_range is a version 3 file: it imports with its persisted basin table and bed (flag false), and the
// builder maps them through. (The version 2 lakes-only import path is covered by the World Generation import tests.)
TEST(HydrologyTerrainBuilder, ShippedVersionThreeImportCarriesThePersistedTableAndBed)
{
    namespace fs = std::filesystem;
    std::string file;
    std::error_code ec;
    for (fs::path dir = fs::absolute(fs::path(__FILE__), ec).parent_path(); !dir.empty(); dir = dir.parent_path())
    {
        const fs::path candidate = dir / "Cluiche/Assets/CoW/Global/WorldGen/Baked/coast_range.wld.json";
        if (fs::is_regular_file(candidate, ec)) { file = candidate.string(); break; }
        if (dir.parent_path() == dir) { break; }
    }
    ASSERT_FALSE(file.empty()) << "coast_range.wld.json not found";
    CoW::WorldGeneration::TestSession s;
    ASSERT_TRUE(s.ImportWorldFromPath(file)["success"].asBool());
    const WorldStructure& w = s.World();
    ASSERT_FALSE(w.basinsFromLakesOnly);
    ASSERT_EQ(w.bedElevation.size(), static_cast<size_t>(w.CellCount()));

    HydrologyTerrain t;
    String256 err;
    ASSERT_TRUE(BuildFromWorld(w, t, err)) << err.AsCStr();
    EXPECT_FALSE(t.basinsFromLakesOnly);
    EXPECT_TRUE(t.IsConsistent());
    EXPECT_GT(t.basins.Size(), 0u);
    EXPECT_EQ(t.basins.Size(), static_cast<uint32_t>(w.basins.size())) << "the persisted table maps one to one";
    ASSERT_EQ(t.bedElevation.Size(), static_cast<uint32_t>(w.CellCount()));
    for (uint32_t i = 0; i < t.bedElevation.Size(); ++i) { ASSERT_EQ(t.bedElevation[i], w.bedElevation[i]) << i; }
    ExpectInitialises(t);
    HydrologyTerrain again;
    ASSERT_TRUE(BuildFromWorld(w, again, err)) << err.AsCStr();
    EXPECT_TRUE(SameTerrain(t, again));
}

// A hand-built world with bed data maps its basin table one to one: lake basin pinned, dry basin kept, bed from the world.
TEST(HydrologyTerrainBuilder, PersistedTableMapsBasinsAndRejectsASpillInsideTheBasin)
{
    Fixture f;
    const uint32_t a = f.Idx(1, 1), dry = f.Idx(4, 3), spillA = f.Idx(2, 1), spillDry = f.Idx(5, 3);
    f.world.Cells()[a].waterSource = WaterSource::Lake;
    f.world.Cells()[a].elevation = 9.0f;
    f.world.Cells()[spillA].elevation = 8.0f;
    f.world.Cells()[dry].elevation = 5.0f;
    f.world.Cells()[spillDry].elevation = 6.0f;
    f.world.bedElevation.assign(kW * kH, 0.0f);
    for (int i = 0; i < kW * kH; ++i) { f.world.bedElevation[i] = f.world.Cells()[i].elevation; }
    f.world.bedElevation[a] = 7.5f;
    WorldBasin lake;  lake.cells = { static_cast<int>(a) };   lake.spillHeight = 9.0f; lake.spillCell = static_cast<int>(spillA);
    WorldBasin dryB;  dryB.cells = { static_cast<int>(dry) }; dryB.spillHeight = 6.0f; dryB.spillCell = static_cast<int>(spillDry);
    WorldBasin none;  none.cells = { static_cast<int>(f.Idx(0, 4)) };
    f.world.basins = { lake, dryB, none };   // `none` has no pour point: left out
    f.world.basinsFromLakesOnly = false;
    f.river[a] = 1.0f;

    HydrologyTerrain t;
    String256 err;
    ASSERT_TRUE(Build(f, t, err)) << err.AsCStr();
    EXPECT_FALSE(t.basinsFromLakesOnly);
    ASSERT_EQ(t.basins.Size(), 2u);
    EXPECT_EQ(t.basins[0].isLake, 1);
    EXPECT_EQ(t.basins[1].isLake, 0);
    EXPECT_EQ(t.basins[0].spillCell, spillA);
    EXPECT_EQ(t.basins[1].spillHeight, 6.0f);
    EXPECT_EQ(t.basinCells[t.basins[1].firstCell], dry);
    EXPECT_EQ(t.bedElevation[a], 7.5f);
    EXPECT_EQ(t.isRiver[a], 0);
    EXPECT_TRUE(t.IsConsistent());

    f.world.basins[1].spillCell = static_cast<int>(dry);   // spill inside its own basin
    EXPECT_FALSE(Build(f, t, err));
    EXPECT_NE(std::string(err.AsCStr()).find("inside its own basin"), std::string::npos) << err.AsCStr();
}
