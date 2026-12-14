// BuildHydrologyTerrain: carries the world and terrain cell fields into HydrologyTerrain (ACs 5, 6 builder half, 7 builder half, 58).
#include <gtest/gtest.h>

#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestGrids.h>
#include <DraoiHexWorldTerrain/TerrainRules.h>
#include <World/Hydrology/HydrologyTerrainBuilder.h>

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
        const BiomeRegistry& reg = Testing::ShippedBiomeRegistry();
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
    return CoW::Hydrology::BuildHydrologyTerrain(f.world, f.fields, Testing::ShippedBiomeRegistry(), rules, out, err);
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
