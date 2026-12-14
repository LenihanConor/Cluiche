// Hydrology data Task 20: edge tests found missing by the gap audit (see hydrology-data.plan.md row 20).
#include <gtest/gtest.h>
#include <DiaAttribute/ParameterFile.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestGrids.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestParams.h>
#include <DraoiHexWorldWeather/Testing/RegistryMapKeys.h>

#include <chrono>
#include <cstring>
#include <string>
#include <vector>

using namespace Draoi::HexWorld;
using namespace Draoi::HexWorld::Hydrology;
using namespace Draoi::HexWorld::Hydrology::TestGridDetail;
using Dia::Core::Containers::DynamicArray;
using Dia::Core::Containers::String256;
using Dia::Geometry2D::kNoCell;

namespace T = Draoi::HexWorld::Testing;

namespace
{
HydrologyTerrain Sized(uint32_t w, uint32_t h, BiomeIndex biome)
{
    HydrologyTerrain t;
    t.width = static_cast<uint16_t>(w);
    t.height = static_cast<uint16_t>(h);
    const uint32_t n = w * h;
    FillArray<float>(t.elevation, n, 10.0f);
    FillArray<float>(t.bedElevation, n, 10.0f);
    FillArray<uint8_t>(t.flowDirection, n, 6);
    FillArray<uint8_t>(t.waterSource, n, 0);
    FillArray<uint8_t>(t.isRiver, n, 0);
    FillArray<uint8_t>(t.isProtected, n, 0);
    FillArray<uint8_t>(t.terrainType, n, 0);
    FillArray<float>(t.soilDepthMult, n, 1.0f);
    FillArray<BiomeIndex>(t.biome, n, biome);
    FillArray<float>(t.flowAccumulation, n, 0.0f);
    t.basinCells.RemoveAll();
    t.basinCells.Reserve(n + 8);
    t.basins.RemoveAll();
    t.basins.Reserve(64);
    return t;
}

BiomeIndex Land() { return T::B("Biome.Grassland"); }

void SetLand(HydrologyTerrain& t)
{
    for (uint32_t c = 0; c < t.biome.Size(); ++c) t.biome[c] = Land();
}

HydrologyParameters Params() { return MakeTestParameters(T::ShippedBiomeRegistry()); }

struct Rig
{
    HydrologySimulation sim;
    HydrologyParameters params = Params();
    String256 err;
    bool Init(const HydrologyTerrain& t, const BiomeRegistry& reg = T::ShippedBiomeRegistry())
    {
        return sim.Initialise(t, params, reg, err);
    }
};

bool IsPermutation(const DynamicArray<uint32_t>& order, uint32_t n)
{
    if (order.Size() != n) return false;
    std::vector<uint8_t> seen(n, 0);
    for (uint32_t i = 0; i < n; ++i)
    {
        if (order[i] >= n || seen[order[i]]) return false;
        seen[order[i]] = 1;
    }
    return true;
}

template <class A> bool SameBytes(const A& a, const A& b)
{
    return a.Size() == b.Size() && (a.Size() == 0 || std::memcmp(&a[0], &b[0], a.Size() * sizeof(a[0])) == 0);
}
}

TEST(HydrologyInitialiseEdges, OneByOneTerrainInitialises)
{
    Rig r;
    ASSERT_TRUE(r.Init(Sized(1, 1, Land()))) << r.err.AsCStr();
    EXPECT_EQ(r.sim.Fields().CellCount(), 1u);
    EXPECT_EQ(r.sim.Downstream().Size(), 1u);
    EXPECT_EQ(r.sim.Downstream()[0], kNoCell);
    EXPECT_EQ(r.sim.FlowDirection()[0], 6);
    ASSERT_EQ(r.sim.TopologicalOrder().Size(), 1u);
    EXPECT_EQ(r.sim.TopologicalOrder()[0], 0u);
    EXPECT_EQ(r.sim.BasinKindOf(0), BasinKind::None);
    EXPECT_EQ(r.sim.BasinKindOf(1), BasinKind::None);
}

TEST(HydrologyInitialiseEdges, EveryCellARiverInitialisesWithAscendingOrder)
{
    Rig r;
    HydrologyTerrain t = Sized(10, 8, Land());
    for (uint32_t c = 0; c < 80; ++c) t.isRiver[c] = 1;
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    ASSERT_EQ(r.sim.TopologicalOrder().Size(), 80u);
    for (uint32_t i = 0; i < 80; ++i) EXPECT_EQ(r.sim.TopologicalOrder()[i], i);

    EXPECT_EQ(r.sim.WorkingBasins().Size(), 0u);
}

TEST(HydrologyInitialiseEdges, OneCellDryBasinDroppedAtMinTwoKeptAtMinOne)
{
    HydrologyTerrain t = Sized(10, 8, Land());
    const float bed = 8.0f;
    AddColumnBasin(t, 3, 2, 1, &bed, 9.0f, false);   // capacity (9-8)*20 = 20, well above any floor
    {
        Rig r;
        r.params.basinMinCells = 2;
        r.params.basinMinCapacity = 0.0f;
        ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
        EXPECT_EQ(r.sim.DroppedBasinCount(), 1u);
        EXPECT_EQ(r.sim.WorkingBasins().Size(), 0u);
        EXPECT_EQ(r.sim.BasinKindOf(2 * 10 + 3), BasinKind::None);
    }
    {
        Rig r;
        r.params.basinMinCells = 1;
        r.params.basinMinCapacity = 0.0f;
        ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
        EXPECT_EQ(r.sim.DroppedBasinCount(), 0u);
        ASSERT_EQ(r.sim.WorkingBasins().Size(), 1u);
        EXPECT_EQ(r.sim.BasinKindOf(2 * 10 + 3), BasinKind::Dry);
        EXPECT_TRUE(IsPermutation(r.sim.TopologicalOrder(), 81));
    }
}

TEST(HydrologyInitialiseEdges, OneCellLakeIsKeptEvenAtHighFloors)
{
    Rig r;
    r.params.basinMinCells = 5;
    r.params.basinMinCapacity = 1000.0f;
    HydrologyTerrain t = Sized(10, 8, Land());
    const float bed = 8.0f;
    AddColumnBasin(t, 5, 3, 1, &bed, 9.0f, true);
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    ASSERT_EQ(r.sim.WorkingBasins().Size(), 1u);
    EXPECT_EQ(r.sim.DroppedBasinCount(), 0u);
    EXPECT_EQ(r.sim.BasinKindOf(3 * 10 + 5), BasinKind::Lake);
    ASSERT_EQ(r.sim.Basins().volume.Size(), 1u);
    EXPECT_GT(r.sim.Basins().volume[0], 0.0f);
}

TEST(HydrologyInitialiseEdges, BasinsTouchingMapEdgesInitialiseWithValidFlow)
{
    // Left edge x=0 (rows 0..2, top edge too), right edge x=9 (rows 0..2), bottom: rows 4..6 with the spill on the last row.
    Rig r;
    r.params.basinMinCells = 2;
    HydrologyTerrain t = Sized(10, 8, Land());
    const float beds[3] = { 8.5f, 8.0f, 8.8f };   // pit is the middle cell
    AddColumnBasin(t, 0, 0, 3, beds, 9.0f, false);
    AddColumnBasin(t, 9, 0, 3, beds, 9.0f, false);
    AddColumnBasin(t, 5, 4, 3, beds, 9.0f, false);   // spill (5,7) on the bottom row
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    ASSERT_EQ(r.sim.WorkingBasins().Size(), 3u);
    EXPECT_TRUE(IsPermutation(r.sim.TopologicalOrder(), 83));
    for (uint32_t x : { 0u, 9u })
    {
        EXPECT_EQ(r.sim.FlowDirection()[0 * 10 + x], 4);   // S toward the pit at row 1
        EXPECT_EQ(r.sim.FlowDirection()[2 * 10 + x], 1);   // N toward the pit
        EXPECT_EQ(r.sim.Downstream()[0 * 10 + x], 1u * 10 + x);
        EXPECT_EQ(r.sim.Downstream()[2 * 10 + x], 1u * 10 + x);
        for (uint32_t y = 0; y < 3; ++y) EXPECT_EQ(r.sim.BasinKindOf(y * 10 + x), BasinKind::Dry);
    }
    EXPECT_EQ(r.sim.FlowDirection()[4 * 10 + 5], 4);
    EXPECT_EQ(r.sim.FlowDirection()[6 * 10 + 5], 1);
    for (uint32_t c = 0; c < 80; ++c)
    {
        EXPECT_LE(r.sim.FlowDirection()[c], 6) << c;
        EXPECT_TRUE(r.sim.Downstream()[c] == kNoCell || r.sim.Downstream()[c] < 80u) << c;
    }
}

namespace
{
const char* kOneBiomeJson =
    R"({"format":"draoi.biomes","version":1,"biomes":[)"
    R"({"id":"Biome.Only","name":"Only","colour":"#808080","description":"Single row.","tags":["land"],"generated":true,)"
    R"("zones":["None"],"roles":["ocean","lake","fallback"]}]})";
}

TEST(HydrologyInitialiseEdges, OneBiomeRegistryInitialisesAndEveryCellUsesRowZero)
{
    BiomeRegistry reg;
    RegistryError rerr;
    ASSERT_TRUE(reg.LoadFromText(kOneBiomeJson, T::ShippedStratumTable(), rerr))
        << rerr.field.AsCStr() << " " << rerr.reason.AsCStr();
    ASSERT_EQ(reg.Count(), 1u);
    Rig r;   // params from the shipped registry; only row 0 is read
    HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
    for (uint32_t c = 0; c < t.biome.Size(); ++c) t.biome[c] = 0;
    ASSERT_TRUE(r.Init(t, reg)) << r.err.AsCStr();
    EXPECT_EQ(r.sim.WorkingBasins().Size(), 3u);
    EXPECT_EQ(r.sim.EffectiveSoilCapacity().Size(), 80u);
    EXPECT_TRUE(IsPermutation(r.sim.TopologicalOrder(), 83));
}

TEST(HydrologyInitialiseEdges, ExtraAppendedBiomeFailsTheSidecarNamingTheMissingKeyButInitialiseWorks)
{
    const BiomeRegistry& extra = T::ExtraBiomeRegistry();
    ASSERT_GT(extra.Count(), T::ShippedBiomeRegistry().Count());
    const std::string extraId = extra.IdText(static_cast<BiomeIndex>(extra.Count() - 1));

    // The shipped sidecar maps do not list the appended biome, so the strict load fails and names it.
    const std::string text = TestParamsDetail::ReadSidecar();
    ASSERT_FALSE(text.empty());
    Weather::Testing::RegistryMapKeySource keys(extra);
    Dia::Attribute::ParameterFile file;
    Dia::Attribute::ParamError err;
    EXPECT_FALSE(file.Load(text.c_str(), "hydro_parameters", &keys, err));
    EXPECT_FALSE(file.IsLoaded());
    const std::string all = std::string(err.key.AsCStr()) + " | " + err.otherKey.AsCStr() + " | " + err.reason.AsCStr();
    EXPECT_NE(all.find(extraId), std::string::npos) << all;

    // Initialise itself only needs the registry for roles and count: shipped params (row of the new biome is zero) work.
    Rig r;
    HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
    SetLand(t);
    t.biome[0] = static_cast<BiomeIndex>(extra.Count() - 1);
    ASSERT_TRUE(r.Init(t, extra)) << r.err.AsCStr();
    EXPECT_FLOAT_EQ(r.sim.EffectiveSoilCapacity()[0], 0.0f);
}

TEST(HydrologyInitialiseEdges, FailedFirstInitialiseLeavesUninitialisedThenFreshSuccessEqualsFresh)
{
    HydrologyTerrain good = MakeTwoLakesDryBasinRiver();
    SetLand(good);
    HydrologyTerrain bad = good;
    bad.flowDirection[2] = 9;

    Rig r;
    EXPECT_FALSE(r.Init(bad));
    EXPECT_GT(r.err.Length(), 0u);
    EXPECT_FALSE(r.sim.IsInitialised());
    EXPECT_EQ(r.sim.Fields().CellCount(), 0u);
    EXPECT_EQ(r.sim.BasinKindOf(0), BasinKind::None);

    ASSERT_TRUE(r.Init(good)) << r.err.AsCStr();
    Rig fresh;
    ASSERT_TRUE(fresh.Init(good));
    EXPECT_TRUE(r.sim.IsInitialised());
    EXPECT_TRUE(SameBytes(r.sim.Fields().surfaceWater, fresh.sim.Fields().surfaceWater));
    EXPECT_TRUE(SameBytes(r.sim.Fields().soilMoisture, fresh.sim.Fields().soilMoisture));
    EXPECT_TRUE(SameBytes(r.sim.Basins().volume, fresh.sim.Basins().volume));
    EXPECT_TRUE(SameBytes(r.sim.TopologicalOrder(), fresh.sim.TopologicalOrder()));
    EXPECT_TRUE(SameBytes(r.sim.FlowDirection(), fresh.sim.FlowDirection()));
}

TEST(HydrologyInitialiseEdges, LargeWorldInitialiseTimingIsReported)
{
    // Large = 6656 cells (json-export-import plan: "Large 6656 cells"); 104 x 64 here. Flat land with a lake and a dry
    // basin in every fourth column. Timing is reported, not asserted.
    HydrologyTerrain t = Sized(104, 64, Land());
    const float beds[5] = { 8.0f, 7.5f, 7.0f, 7.5f, 8.0f };
    uint32_t n = 0;
    for (uint32_t x = 1; x < 104; x += 4, ++n)
        AddColumnBasin(t, x, 5, 5, beds, 9.0f, (n % 2) == 0);
    ASSERT_TRUE(t.IsConsistent());

    Rig r;
    const auto t0 = std::chrono::steady_clock::now();
    const bool ok = r.Init(t);
    const auto t1 = std::chrono::steady_clock::now();
    ASSERT_TRUE(ok) << r.err.AsCStr();
    const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    std::printf("[ TIMING ] HydrologySimulation::Initialise 104x64 (6656 cells, %u basins), Debug: %.1f ms\n",
                t.basins.Size(), ms);
    EXPECT_EQ(r.sim.Fields().CellCount(), 6656u);
}
