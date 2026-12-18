// Hydrology Feature 1 task 4: shared test grids and MarkProtected.
#include <gtest/gtest.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldHydrology/BasinCurve.h>
#include <DraoiHexWorldHydrology/HydrologyDerive.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestGrids.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestParams.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestAccess.h>

#include <string>
#include <vector>

using namespace Draoi::HexWorld;
using namespace Draoi::HexWorld::Hydrology;
using Dia::Core::Containers::DynamicArray;
using Dia::Geometry2D::HexTopology;
using Dia::Geometry2D::kNoCell;

namespace
{
struct Named { const char* name; HydrologyTerrain t; };

DynamicArray<Named> AllGrids()
{
    DynamicArray<Named> v;
    v.Reserve(16);
    v.Add({ "TwoLakesDryBasinRiver", MakeTwoLakesDryBasinRiver() });
    v.Add({ "TinyDepressions", MakeTinyDepressions() });
    v.Add({ "DryBasinCrossed", MakeDryBasinCrossedBySpillDirections() });
    v.Add({ "LakesOnly", MakeLakesOnlyWorld() });
    v.Add({ "LakesOnlyWithDry", MakeLakesOnlyWorldWithDryBasin() });
    v.Add({ "FlowCycle", MakeFlowCycle() });
    v.Add({ "SpillAbove", MakeSpillCellAboveSpillHeight() });
    v.Add({ "RiverLeaving", MakeRiverLeavingFootprint() });
    return v;
}

bool InFootprint(const HydrologyTerrain& t, uint32_t b, uint32_t cell)
{
    const BasinRecord& r = t.basins[b];
    for (uint32_t i = 0; i < r.cellCount; ++i)
        if (t.basinCells[r.firstCell + i] == cell) return true;
    return false;
}

float Capacity(const HydrologyTerrain& t, uint32_t b, float depthScale = 20.0f)
{
    const BasinRecord& r = t.basins[b];
    float s = 0.0f;
    for (uint32_t i = 0; i < r.cellCount; ++i) s += r.spillHeight - t.bedElevation[t.basinCells[r.firstCell + i]];
    return s * depthScale;
}

uint32_t Cell(const HydrologyTerrain& t, uint32_t x, uint32_t y) { return y * t.width + x; }

DynamicArray<uint32_t> List(std::initializer_list<uint32_t> v)
{
    DynamicArray<uint32_t> a;
    a.Reserve(static_cast<uint32_t>(v.size()) + 4);
    for (uint32_t x : v) a.Add(x);
    return a;
}
}

TEST(HydrologyInitialiseGrids, AllBuildersAreConsistentAndSmall)
{
    DynamicArray<Named> all = AllGrids();
    for (uint32_t i = 0; i < all.Size(); ++i)
    {
        const HydrologyTerrain& t = all[i].t;
        EXPECT_TRUE(t.IsConsistent()) << all[i].name;
        EXPECT_LT(t.width, 12) << all[i].name;
        EXPECT_LT(t.height, 9) << all[i].name;
        const uint32_t n = t.width * t.height;
        for (uint32_t c = 0; c < n; ++c)
        {
            EXPECT_LE(t.bedElevation[c], t.elevation[c]) << all[i].name;
            EXPECT_FLOAT_EQ(t.soilDepthMult[c], 1.0f) << all[i].name;
        }
    }
}

TEST(HydrologyInitialiseGrids, FlowDirectionsAreValidAndPointInGrid)
{
    DynamicArray<Named> all = AllGrids();
    for (uint32_t i = 0; i < all.Size(); ++i)
    {
        const HydrologyTerrain& t = all[i].t;
        const HexTopology topo(t.width, t.height);
        for (uint32_t c = 0; c < t.flowDirection.Size(); ++c)
        {
            ASSERT_LE(t.flowDirection[c], 6) << all[i].name;
            if (t.flowDirection[c] < 6)
                EXPECT_NE(topo.NeighbourAt(c, t.flowDirection[c]), kNoCell) << all[i].name << " cell " << c;
        }
    }
}

TEST(HydrologyInitialiseGrids, BasinsAreWellFormedOnEveryBuilder)
{
    DynamicArray<Named> all = AllGrids();
    for (uint32_t i = 0; i < all.Size(); ++i)
    {
        const HydrologyTerrain& t = all[i].t;
        DynamicArray<uint8_t> seen;
        seen.Reserve(t.width * t.height + 8);
        for (uint32_t c = 0; c < t.width * t.height; ++c) seen.Add(0);
        for (uint32_t b = 0; b < t.basins.Size(); ++b)
        {
            const BasinRecord& r = t.basins[b];
            for (uint32_t k = 0; k < r.cellCount; ++k)
            {
                const uint32_t c = t.basinCells[r.firstCell + k];
                ASSERT_LT(c, seen.Size());
                EXPECT_EQ(seen[c], 0) << all[i].name << " cell in two basins";
                seen[c] = 1;
                EXPECT_LT(t.bedElevation[c], r.spillHeight) << all[i].name;
                if (r.isLake) EXPECT_LT(t.bedElevation[c], t.elevation[c]) << all[i].name;
                else EXPECT_FLOAT_EQ(t.bedElevation[c], t.elevation[c]) << all[i].name;
            }
            EXPECT_FALSE(InFootprint(t, b, r.spillCell)) << all[i].name;
            EXPECT_LT(r.spillCell, t.width * t.height);
        }
    }
}

TEST(HydrologyInitialiseGrids, TwoLakesDryBasinRiverStructure)
{
    const HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
    ASSERT_EQ(t.basins.Size(), 3u);
    uint32_t lakes = 0;
    for (uint32_t b = 0; b < 3; ++b)
    {
        lakes += t.basins[b].isLake;
        EXPECT_GE(t.basins[b].cellCount, 4u);
    }
    EXPECT_EQ(lakes, 2u);
    EXPECT_EQ(t.basins[2].isLake, 0);
    EXPECT_FALSE(t.basinsFromLakesOnly);

    const HexTopology topo(t.width, t.height);
    uint32_t riverCount = 0;
    DynamicArray<uint8_t> isTarget;
    isTarget.Reserve(t.width * t.height + 8);
    for (uint32_t c = 0; c < t.width * t.height; ++c) isTarget.Add(0);
    for (uint32_t c = 0; c < isTarget.Size(); ++c)
        if (t.isRiver[c])
        {
            ++riverCount;
            if (t.flowDirection[c] < 6) isTarget[topo.NeighbourAt(c, t.flowDirection[c])] = 1;
        }
    EXPECT_GE(riverCount, 4u);
    uint32_t heads = 0, walked = 0;
    for (uint32_t c = 0; c < isTarget.Size(); ++c)
    {
        if (!t.isRiver[c] || isTarget[c]) continue;
        ++heads;
        uint32_t cur = c;
        for (;;)
        {
            ASSERT_TRUE(t.isRiver[cur]);
            ++walked;
            if (t.flowDirection[cur] == 6) break;
            cur = topo.NeighbourAt(cur, t.flowDirection[cur]);
            ASSERT_LE(walked, riverCount);
        }
    }
    EXPECT_EQ(heads, 1u);
    EXPECT_EQ(walked, riverCount);
}

TEST(HydrologyInitialiseGrids, TinyDepressionsCapacities)
{
    const HydrologyTerrain t = MakeTinyDepressions();
    ASSERT_EQ(t.basins.Size(), 4u);
    EXPECT_EQ(t.basins[0].cellCount, 2u);
    EXPECT_EQ(t.basins[1].cellCount, 5u);
    EXPECT_EQ(t.basins[2].cellCount, 4u);
    EXPECT_EQ(t.basins[3].cellCount, 2u);
    EXPECT_NEAR(Capacity(t, 0), 0.625f, 0.01f);
    EXPECT_NEAR(Capacity(t, 1), 0.5f, 0.02f);
    EXPECT_NEAR(Capacity(t, 2), 1.5f, 0.02f);
    EXPECT_LT(Capacity(t, 0), 1.0f);
    EXPECT_LT(Capacity(t, 1), 1.0f);
    EXPECT_GT(Capacity(t, 2), 1.0f);
    EXPECT_EQ(t.basins[3].isLake, 1);
    EXPECT_EQ(t.basins[0].isLake, 0);
}

TEST(HydrologyInitialiseGrids, DryBasinCrossedBySpillDirections)
{
    const HydrologyTerrain t = MakeDryBasinCrossedBySpillDirections();
    ASSERT_EQ(t.basins.Size(), 1u);
    const BasinRecord& r = t.basins[0];
    EXPECT_EQ(r.isLake, 0);
    EXPECT_GE(r.cellCount, 6u);
    uint32_t pit = r.firstCell;
    for (uint32_t i = 0; i < r.cellCount; ++i)
    {
        const uint32_t c = t.basinCells[r.firstCell + i];
        EXPECT_EQ(t.flowDirection[c], 4);
        if (t.bedElevation[c] < t.bedElevation[t.basinCells[pit]]) pit = r.firstCell + i;
    }
    EXPECT_GT(pit, r.firstCell);
    EXPECT_LT(pit, r.firstCell + r.cellCount - 1);
}

TEST(HydrologyInitialiseGrids, LakesOnlyBuilders)
{
    const HydrologyTerrain a = MakeLakesOnlyWorld();
    EXPECT_TRUE(a.basinsFromLakesOnly);
    ASSERT_GE(a.basins.Size(), 1u);
    for (uint32_t b = 0; b < a.basins.Size(); ++b) EXPECT_EQ(a.basins[b].isLake, 1);

    const HydrologyTerrain d = MakeLakesOnlyWorldWithDryBasin();
    EXPECT_TRUE(d.basinsFromLakesOnly);
    ASSERT_EQ(d.basins.Size(), a.basins.Size() + 1);
    uint32_t dry = 0;
    for (uint32_t b = 0; b < d.basins.Size(); ++b) dry += d.basins[b].isLake ? 0 : 1;
    EXPECT_EQ(dry, 1u);
}

TEST(HydrologyInitialiseGrids, FlowCycleIsAThreeCycle)
{
    const HydrologyTerrain t = MakeFlowCycle();
    const HexTopology topo(t.width, t.height);
    const uint32_t start = Cell(t, 2, 2);
    uint32_t cur = start;
    for (int i = 0; i < 3; ++i)
    {
        ASSERT_LT(t.flowDirection[cur], 6);
        cur = topo.NeighbourAt(cur, t.flowDirection[cur]);
        ASSERT_NE(cur, kNoCell);
        if (i < 2) EXPECT_NE(cur, start);
    }
    EXPECT_EQ(cur, start);
}

TEST(HydrologyInitialiseGrids, SpillCellAboveSpillHeight)
{
    const HydrologyTerrain t = MakeSpillCellAboveSpillHeight();
    ASSERT_EQ(t.basins.Size(), 1u);
    EXPECT_GT(t.elevation[t.basins[0].spillCell], t.basins[0].spillHeight);
}

TEST(HydrologyInitialiseGrids, RiverLeavingFootprint)
{
    const HydrologyTerrain t = MakeRiverLeavingFootprint();
    ASSERT_EQ(t.basins.Size(), 1u);
    const HexTopology topo(t.width, t.height);
    bool found = false;
    for (uint32_t i = 0; i < t.basins[0].cellCount; ++i)
    {
        const uint32_t c = t.basinCells[t.basins[0].firstCell + i];
        if (!t.isRiver[c] || t.flowDirection[c] >= 6) continue;
        const uint32_t next = topo.NeighbourAt(c, t.flowDirection[c]);
        if (!InFootprint(t, 0, next) && next != t.basins[0].spillCell) found = true;
    }
    EXPECT_TRUE(found);
}

TEST(HydrologyInitialiseGrids, MarkProtectedIsExactUnion)
{
    HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
    MarkProtected(t, List({ 3, 4 }), List({ 10, 11 }), List({ 20 }), List({ 4, 30, 31 }));
    DynamicArray<uint32_t> expected = List({ 3, 4, 10, 11, 20, 30, 31 });
    uint32_t marked = 0;
    for (uint32_t c = 0; c < t.isProtected.Size(); ++c)
    {
        bool want = false;
        for (uint32_t e = 0; e < expected.Size(); ++e) want = want || expected[e] == c;
        EXPECT_EQ(t.isProtected[c] != 0, want) << c;
        marked += t.isProtected[c];
    }
    EXPECT_EQ(marked, expected.Size());
    EXPECT_TRUE(t.IsConsistent());
}

TEST(HydrologyInitialiseGrids, MarkProtectedResetsPreviousMarking)
{
    HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
    MarkProtected(t, List({ 1, 2 }), List({ 3 }), List({ 4 }), List({ 5 }));
    MarkProtected(t, List({ 40 }), List({}), List({}), List({ 41 }));
    uint32_t marked = 0;
    for (uint32_t c = 0; c < t.isProtected.Size(); ++c) marked += t.isProtected[c];
    EXPECT_EQ(marked, 2u);
    EXPECT_EQ(t.isProtected[40], 1);
    EXPECT_EQ(t.isProtected[41], 1);
    EXPECT_EQ(t.isProtected[1], 0);
    EXPECT_EQ(t.isProtected[5], 0);
    MarkProtected(t, List({}), List({}), List({}), List({}));
    for (uint32_t c = 0; c < t.isProtected.Size(); ++c) EXPECT_EQ(t.isProtected[c], 0);
}


// ---- Hydrology Feature 1 task 5: BasinCurve and RederiveCommitted (AC 1 basin arrays, AC 10 derivation half) ----

namespace
{
namespace T = Draoi::HexWorld::Testing;

HydrologyTerrain MakeThreeCellBasin()
{
    HydrologyTerrain t = TestGridDetail::Blank();
    const float beds[3] = { 0.0f, 0.1f, 0.3f };
    TestGridDetail::AddColumnBasin(t, 2, 1, 3, beds, 0.5f, false);
    return t;
}

// Everything RederiveCommitted needs for one terrain whose basins are all working basins.
struct Rig
{
    HydrologyTerrain terrain;
    HydrologyParameters params;
    std::vector<BasinCurve> curves;
    std::vector<uint32_t> basinOfCell;
    HydrologyFields fields;
    BasinState basins;

    explicit Rig(HydrologyTerrain t) : terrain(std::move(t))
    {
        const BiomeRegistry& reg = T::ShippedBiomeRegistry();
        params = MakeTestParameters(reg);
        const uint32_t n = terrain.width * terrain.height;
        const BiomeIndex grass = T::B("Biome.Grassland");
        for (uint32_t c = 0; c < n; ++c) terrain.biome[c] = grass;
        basinOfCell.assign(n, kNoBasin);
        curves.resize(terrain.basins.Size());
        for (uint32_t b = 0; b < terrain.basins.Size(); ++b)
        {
            curves[b].Build(terrain, terrain.basins[b], params.basinDepthScale);
            const BasinRecord& r = terrain.basins[b];
            for (uint32_t i = 0; i < r.cellCount; ++i) basinOfCell[terrain.basinCells[r.firstCell + i]] = b;
        }
        fields.Resize(n);
        basins.Resize(terrain.basins.Size());
    }

    void SetLevel(uint32_t b, float level) { basins.volume[b] = curves[b].VolumeForLevel(level); }
    void Derive()
    {
        RederiveCommitted(terrain, params, T::ShippedBiomeRegistry(), curves.data(), basinOfCell.data(),
                          terrain.basins.Size(), fields, basins);
    }
    uint32_t CellOf(uint32_t b, uint32_t i) const { return terrain.basinCells[terrain.basins[b].firstCell + i]; }
    Passability Pass(uint32_t c) const { return static_cast<Passability>(fields.passability[c]); }
};
}

TEST(HydrologyBasinCurve, CapacityMatchesHandSum)
{
    HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
    BasinCurve c;
    c.Build(t, t.basins[0], 20.0f);
    // beds 8, 7.5, 7.5, 8.5 under spill 9: (1 + 1.5 + 1.5 + 0.5) * 20
    EXPECT_NEAR(c.Capacity(), 90.0f, 1e-3f);

    HydrologyTerrain h = MakeThreeCellBasin();
    BasinCurve c3;
    c3.Build(h, h.basins[0], 20.0f);
    // (0.5 + 0.4 + 0.2) * 20
    EXPECT_NEAR(c3.Capacity(), 22.0f, 1e-4f);
    EXPECT_NEAR(c3.LowestBed(), 0.0f, 1e-6f);
    EXPECT_NEAR(c3.SpillHeight(), 0.5f, 1e-6f);
}

TEST(HydrologyBasinCurve, RoundTripsAndEnds)
{
    HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
    BasinCurve c;
    c.Build(t, t.basins[0], 20.0f);
    const float levels[] = { 7.51f, 7.75f, 8.0f, 8.2f, 8.5f, 8.75f, 8.99f };
    for (float x : levels) EXPECT_NEAR(c.LevelForVolume(c.VolumeForLevel(x)), x, 1e-5f) << x;
    EXPECT_NEAR(c.LevelForVolume(0.0f), 7.5f, 1e-6f);
    EXPECT_NEAR(c.LevelForVolume(c.Capacity()), 9.0f, 1e-6f);
    EXPECT_NEAR(c.LevelForVolume(c.Capacity() * 3.0f), 9.0f, 1e-6f);
    EXPECT_FLOAT_EQ(c.VolumeForLevel(7.0f), 0.0f);
    EXPECT_FLOAT_EQ(c.VolumeForLevel(7.5f), 0.0f);
    EXPECT_NEAR(c.VolumeForLevel(12.0f), c.Capacity(), 1e-3f);
}

TEST(HydrologyBasinCurve, HandThreeCellBasinBetweenSecondAndThirdBed)
{
    HydrologyTerrain h = MakeThreeCellBasin();
    BasinCurve c;
    c.Build(h, h.basins[0], 20.0f);
    // level 0.2: cells 0.0 and 0.1 are below -> (0.2 + 0.1) * 20 = 6
    EXPECT_NEAR(c.VolumeForLevel(0.2f), 6.0f, 1e-4f);
    // level 0.4: all three -> (0.4 + 0.3 + 0.1) * 20 = 16
    EXPECT_NEAR(c.VolumeForLevel(0.4f), 16.0f, 1e-4f);
    // level 0.05: one cell -> 0.05 * 20 = 1
    EXPECT_NEAR(c.VolumeForLevel(0.05f), 1.0f, 1e-4f);
    EXPECT_NEAR(c.LevelForVolume(6.0f), 0.2f, 1e-5f);
    EXPECT_NEAR(c.LevelForVolume(16.0f), 0.4f, 1e-5f);
}

TEST(HydrologyBasinCurve, TiedBedsAndEmptyVolumeAreStable)
{
    HydrologyTerrain t = MakeTwoLakesDryBasinRiver();   // two cells share bed 7.5
    BasinCurve c;
    c.Build(t, t.basins[2], 20.0f);
    // level 7.75: two cells at 7.5 -> 2 * 0.25 * 20 = 10
    EXPECT_NEAR(c.VolumeForLevel(7.75f), 10.0f, 1e-4f);
    EXPECT_NEAR(c.LevelForVolume(10.0f), 7.75f, 1e-5f);
}

TEST(HydrologyDerive, LevelsMatchVolumes)
{
    Rig r(MakeTwoLakesDryBasinRiver());
    r.basins.volume[0] = 0.0f;
    r.basins.volume[1] = 45.0f;
    r.basins.volume[2] = r.curves[2].Capacity();
    r.Derive();
    EXPECT_NEAR(r.basins.level[0], 7.5f, 1e-6f);
    EXPECT_NEAR(r.basins.level[1], r.curves[1].LevelForVolume(45.0f), 1e-6f);
    EXPECT_NEAR(r.basins.level[2], 9.0f, 1e-6f);
}

TEST(HydrologyDerive, OpenWaterOceanInundatedIceAndRiver)
{
    Rig r(MakeTwoLakesDryBasinRiver());
    r.SetLevel(0, 8.75f);
    r.SetLevel(1, 8.75f);
    r.basins.iceFraction[1] = 0.25f;
    const uint32_t ocean = 0;   // an unrelated corner cell
    r.terrain.biome[ocean] = T::ShippedBiomeRegistry().Role(BiomeRole::Ocean);
    r.Derive();
    // basin 0 bed 7.5 (cell 1) is inundated, no ice
    EXPECT_FLOAT_EQ(r.fields.openWater[r.CellOf(0, 1)], 1.0f);
    // basin 1 iced 0.25 -> 0.75
    EXPECT_NEAR(r.fields.openWater[r.CellOf(1, 1)], 0.75f, 1e-6f);
    // bed 8.5 < 8.75 as well; bed values 8.5 inundated in both; dry basin untouched
    EXPECT_FLOAT_EQ(r.fields.openWater[r.CellOf(2, 1)], 0.0f);
    EXPECT_FLOAT_EQ(r.fields.openWater[ocean], 1.0f);

    // river cell: first cell of the chain at (2,7)
    const uint32_t river = 7 * r.terrain.width + 2;
    ASSERT_EQ(r.terrain.isRiver[river], 1);
    r.fields.meanFlow[river] = 4.0f;
    r.fields.riverFlow[river] = 0.0f;
    r.Derive();
    EXPECT_FLOAT_EQ(r.fields.openWater[river], 0.0f);
    r.fields.riverFlow[river] = 4.0f;
    r.Derive();
    EXPECT_NEAR(r.fields.openWater[river], r.params.wetnessRiverOpenWater, 1e-6f);
    r.fields.riverFlow[river] = 40.0f;   // bounded
    r.Derive();
    EXPECT_NEAR(r.fields.openWater[river], r.params.wetnessRiverOpenWater, 1e-6f);
    r.fields.riverFlow[river] = 2.0f;
    r.Derive();
    EXPECT_NEAR(r.fields.openWater[river], 0.5f * r.params.wetnessRiverOpenWater, 1e-6f);

    // Ocean wins over inundated, river and ice
    r.terrain.biome[river] = T::ShippedBiomeRegistry().Role(BiomeRole::Ocean);
    r.Derive();
    EXPECT_FLOAT_EQ(r.fields.openWater[river], 1.0f);
}

TEST(HydrologyDerive, OpenWaterOceanBeatsInundatedBasinCell)
{
    Rig r(MakeTwoLakesDryBasinRiver());
    r.SetLevel(1, 8.75f);
    r.basins.iceFraction[1] = 0.5f;
    r.terrain.biome[r.CellOf(1, 1)] = T::ShippedBiomeRegistry().Role(BiomeRole::Ocean);
    r.Derive();
    EXPECT_FLOAT_EQ(r.fields.openWater[r.CellOf(1, 1)], 1.0f);
}

namespace
{
// Dry basin, beds {7.99, 7.9, 7.0, 8.5}, spill 9, level 8.0 -> depths 0.2, 2, 20 and one dry cell (8.5).
HydrologyTerrain MakePassabilityTerrain()
{
    HydrologyTerrain t = TestGridDetail::Blank();
    const float beds[4] = { 7.99f, 7.9f, 7.0f, 8.5f };
    TestGridDetail::AddColumnBasin(t, 3, 1, 4, beds, 9.0f, false);
    return t;
}
}

TEST(HydrologyDerive, PassabilityDeepFordableDry)
{
    Rig r(MakePassabilityTerrain());
    r.SetLevel(0, 8.0f);
    r.Derive();
    EXPECT_EQ(r.Pass(r.CellOf(0, 0)), Passability::Fordable);   // depth 0.2 <= 0.5
    EXPECT_EQ(r.Pass(r.CellOf(0, 1)), Passability::Deep);       // depth 2
    EXPECT_EQ(r.Pass(r.CellOf(0, 2)), Passability::Deep);       // depth 20
    EXPECT_EQ(r.Pass(r.CellOf(0, 3)), Passability::Dry);        // bed above level
    EXPECT_EQ(r.Pass(0), Passability::Dry);
}

TEST(HydrologyDerive, PassabilityProtectedDeepCellCappedAtFordable)
{
    Rig r(MakePassabilityTerrain());
    r.terrain.isProtected[r.CellOf(0, 2)] = 1;
    r.SetLevel(0, 8.0f);
    r.Derive();
    EXPECT_EQ(r.Pass(r.CellOf(0, 2)), Passability::Fordable);
    EXPECT_EQ(r.Pass(r.CellOf(0, 1)), Passability::Deep);
}

TEST(HydrologyDerive, PassabilityFrozenBeatsDeepAndRespectsThreshold)
{
    Rig r(MakePassabilityTerrain());
    r.SetLevel(0, 8.0f);
    r.basins.iceFraction[0] = 0.7f;
    r.terrain.isProtected[r.CellOf(0, 2)] = 1;
    r.Derive();
    EXPECT_EQ(r.Pass(r.CellOf(0, 0)), Passability::Frozen);
    EXPECT_EQ(r.Pass(r.CellOf(0, 1)), Passability::Frozen);
    EXPECT_EQ(r.Pass(r.CellOf(0, 2)), Passability::Frozen);
    EXPECT_EQ(r.Pass(r.CellOf(0, 3)), Passability::Dry);   // not inundated: ice does not freeze dry land
    r.basins.iceFraction[0] = 0.59f;
    r.Derive();
    EXPECT_EQ(r.Pass(r.CellOf(0, 1)), Passability::Deep);
}

TEST(HydrologyDerive, PassabilityRiverIceFloodedAndOrder)
{
    Rig r(MakeTwoLakesDryBasinRiver());
    const uint32_t river = 7 * r.terrain.width + 2;
    ASSERT_EQ(r.terrain.isRiver[river], 1);
    EXPECT_NO_FATAL_FAILURE(r.Derive());
    EXPECT_EQ(r.Pass(river), Passability::Dry);
    r.fields.ice[river] = 0.7f;
    r.Derive();
    EXPECT_EQ(r.Pass(river), Passability::Frozen);
    r.fields.ice[river] = 0.1f;
    r.fields.flooded[river] = 1;
    r.Derive();
    EXPECT_EQ(r.Pass(river), Passability::Wet);
    // Wet only below Fordable: an inundated flooded cell is Fordable/Deep, not Wet
    r.SetLevel(0, 8.0f);
    r.fields.flooded[r.CellOf(0, 1)] = 1;
    r.Derive();
    EXPECT_EQ(r.Pass(r.CellOf(0, 1)), Passability::Deep);
}

TEST(HydrologyDerive, LakesOnlyWorldLakeCellsDeepProtectedFordable)
{
    Rig r(MakeLakesOnlyWorld());
    r.terrain.isProtected[r.CellOf(0, 1)] = 1;
    r.Derive();   // volume 0: no usable depth in lakes-only worlds
    for (uint32_t i = 0; i < 4; ++i)
        EXPECT_EQ(r.Pass(r.CellOf(0, i)), i == 1 ? Passability::Fordable : Passability::Deep) << i;
    EXPECT_EQ(r.Pass(r.CellOf(1, 0)), Passability::Deep);
    EXPECT_EQ(r.Pass(0), Passability::Dry);
    r.basins.iceFraction[1] = 0.8f;
    r.Derive();
    EXPECT_EQ(r.Pass(r.CellOf(1, 0)), Passability::Frozen);
    EXPECT_EQ(r.Pass(r.CellOf(0, 0)), Passability::Deep);
}

TEST(HydrologyDerive, DroppedBasinCellIsNeverInundated)
{
    Rig r(MakePassabilityTerrain());
    r.SetLevel(0, 8.0f);
    const uint32_t c = r.CellOf(0, 1);
    r.basinOfCell[c] = kNoBasin;
    r.Derive();
    EXPECT_FALSE(IsInundated(r.terrain, r.basins, c, kNoBasin));
    EXPECT_TRUE(IsInundated(r.terrain, r.basins, r.CellOf(0, 2), 0));
    EXPECT_EQ(r.Pass(c), Passability::Dry);
    EXPECT_FLOAT_EQ(r.fields.openWater[c], 0.0f);
}

// ---- Feature 1 task 6: HydrologySimulation::Initialise structural validation ----
#include <DraoiHexWorldHydrology/HydrologySimulation.h>

#include <cstring>
#include <cmath>
#include <algorithm>
#include <DiaParallelExecutor/SerialExecutor.h>

namespace
{
using Dia::Core::Containers::String256;

struct InitRig
{
    HydrologyParameters params;
    HydrologySimulation sim;
    String256 err;
    InitRig() : params(MakeTestParameters(T::ShippedBiomeRegistry())) {}
    bool Init(const HydrologyTerrain& t) { err.Clear(); return sim.Initialise(t, params, T::ShippedBiomeRegistry(), err); }
    bool Has(const char* s) const { return err.Contains(s); }
};

template <class A>
bool SameBytes(const A& a, const A& b)
{
    return a.Size() == b.Size() && (a.Size() == 0 || std::memcmp(&a[0], &b[0], a.Size() * sizeof(a[0])) == 0);
}
}

TEST(HydrologyInitialiseValidate, ValidTerrainInitialisesAndSizesState)
{
    InitRig r;
    const HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
    EXPECT_FALSE(r.sim.IsInitialised());
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    EXPECT_TRUE(r.sim.IsInitialised());
    const uint32_t n = t.width * t.height;
    EXPECT_EQ(r.sim.Fields().CellCount(), n);
    EXPECT_EQ(r.sim.Fields().riverFlow.Size(), n);
    EXPECT_EQ(r.sim.Fields().passability.Size(), n);
    for (uint32_t i = 0; i < n; ++i) { EXPECT_EQ(r.sim.Fields().surfaceWater[i], 0.0f); EXPECT_EQ(r.sim.Fields().flooded[i], 0); }
    EXPECT_EQ(r.sim.Basins().volume.Size(), t.basins.Size());
    EXPECT_EQ(r.sim.Basins().iceFraction.Size(), t.basins.Size());
    EXPECT_EQ(r.sim.Basins().level.Size(), t.basins.Size());
    EXPECT_EQ(r.sim.Terrain().width, t.width);
    EXPECT_TRUE(SameBytes(r.sim.Terrain().elevation, t.elevation));
}

namespace
{
struct BadCase { const char* name; const char* keyword; HydrologyTerrain (*make)(); };

HydrologyTerrain Base() { return MakeTwoLakesDryBasinRiver(); }
void DropLast(HydrologyTerrain& t, uint32_t which)
{
    switch (which)
    {
    case 0: t.elevation.RemoveAll(); break;
    case 1: t.bedElevation.RemoveAt(t.bedElevation.Size() - 1); break;
    case 2: t.flowDirection.RemoveAt(0); break;
    case 3: t.biome.RemoveAt(0); break;
    case 4: t.soilDepthMult.RemoveAt(0); break;
    default: break;
    }
}
}

TEST(HydrologyInitialiseValidate, WrongLengthArraysRejectedNamingTheArray)
{
    static const char* kKeys[] = { "elevation", "bedElevation", "flowDirection", "biome", "soilDepthMult" };
    for (uint32_t i = 0; i < 5; ++i)
    {
        InitRig r;
        HydrologyTerrain t = Base();
        DropLast(t, i);
        EXPECT_FALSE(r.Init(t)) << kKeys[i];
        EXPECT_TRUE(r.Has(kKeys[i])) << kKeys[i] << ": " << r.err.AsCStr();
        EXPECT_FALSE(r.sim.IsInitialised());
    }
}

TEST(HydrologyInitialiseValidate, ZeroSizedGridRejected)
{
    InitRig r;
    HydrologyTerrain t = Base();
    t.width = 0;
    EXPECT_FALSE(r.Init(t));
    EXPECT_GT(r.err.Length(), 0u);
    EXPECT_FALSE(r.sim.IsInitialised());
}

TEST(HydrologyInitialiseValidate, FlowDirectionSevenRejectedWithIndexAndValue)
{
    InitRig r;
    HydrologyTerrain t = Base();
    t.flowDirection[17] = 7;
    EXPECT_FALSE(r.Init(t));
    EXPECT_TRUE(r.Has("flowDirection[17] = 7")) << r.err.AsCStr();
    EXPECT_FALSE(r.sim.IsInitialised());
}

TEST(HydrologyInitialiseValidate, BasinCellIndexOutOfRangeRejected)
{
    InitRig r;
    HydrologyTerrain t = Base();
    t.basinCells[0] = t.width * t.height + 5;
    EXPECT_FALSE(r.Init(t));
    EXPECT_TRUE(r.Has("basinCells")) << r.err.AsCStr();
    EXPECT_FALSE(r.sim.IsInitialised());
}

TEST(HydrologyInitialiseValidate, BasinRangeBeyondBasinCellsRejected)
{
    InitRig r;
    HydrologyTerrain t = Base();
    t.basins[0].cellCount = t.basinCells.Size() + 1;
    EXPECT_FALSE(r.Init(t));
    EXPECT_GT(r.err.Length(), 0u);
    EXPECT_FALSE(r.sim.IsInitialised());
}

TEST(HydrologyInitialiseValidate, CellInTwoBasinsRejected)
{
    InitRig r;
    HydrologyTerrain t = Base();
    ASSERT_GE(t.basins.Size(), 2u);
    t.basinCells[t.basins[1].firstCell] = t.basinCells[t.basins[0].firstCell];
    EXPECT_FALSE(r.Init(t));
    EXPECT_TRUE(r.Has("basin")) << r.err.AsCStr();
    EXPECT_TRUE(r.Has("0") && r.Has("1")) << r.err.AsCStr();
    EXPECT_FALSE(r.sim.IsInitialised());
}

TEST(HydrologyInitialiseValidate, SpillCellOutOfRangeRejected)
{
    InitRig r;
    HydrologyTerrain t = Base();
    t.basins[0].spillCell = t.width * t.height;
    EXPECT_FALSE(r.Init(t));
    EXPECT_TRUE(r.Has("spill")) << r.err.AsCStr();
    EXPECT_FALSE(r.sim.IsInitialised());
}

TEST(HydrologyInitialiseValidate, SpillCellInsideOwnFootprintRejected)
{
    InitRig r;
    HydrologyTerrain t = Base();
    t.basins[0].spillCell = t.basinCells[t.basins[0].firstCell];
    EXPECT_FALSE(r.Init(t));
    EXPECT_TRUE(r.Has("spill")) << r.err.AsCStr();
    EXPECT_FALSE(r.sim.IsInitialised());
}

TEST(HydrologyInitialiseValidate, BedAboveElevationRejected)
{
    InitRig r;
    HydrologyTerrain t = Base();
    t.bedElevation[23] = t.elevation[23] + 1.0f;
    EXPECT_FALSE(r.Init(t));
    EXPECT_TRUE(r.Has("bed")) << r.err.AsCStr();
    EXPECT_TRUE(r.Has("23")) << r.err.AsCStr();
    EXPECT_FALSE(r.sim.IsInitialised());
}

TEST(HydrologyInitialiseValidate, LakesOnlyWorldWithDryBasinRejected)
{
    InitRig r;
    const HydrologyTerrain t = MakeLakesOnlyWorldWithDryBasin();
    EXPECT_TRUE(t.basinsFromLakesOnly);
    EXPECT_FALSE(r.Init(t));
    EXPECT_TRUE(r.Has("isLake")) << r.err.AsCStr();
    EXPECT_FALSE(r.sim.IsInitialised());
}

TEST(HydrologyInitialiseValidate, LakesOnlyWorldAccepted)
{
    InitRig r;
    EXPECT_TRUE(r.Init(MakeLakesOnlyWorld())) << r.err.AsCStr();
}

TEST(HydrologyInitialiseValidate, FailedCallAfterSuccessLeavesEarlierWorldIntact)
{
    InitRig r;
    const HydrologyTerrain good = MakeTwoLakesDryBasinRiver();
    ASSERT_TRUE(r.Init(good));
    // Make the committed state non-trivial so a clobber would show.
    const HydrologyFields& f = r.sim.Fields();
    const_cast<HydrologyFields&>(f).riverFlow[3] = 4.5f;
    const HydrologyFields before = r.sim.Fields();
    const BasinState basinsBefore = r.sim.Basins();
    const HydrologyTerrain terrainBefore = r.sim.Terrain();

    HydrologyTerrain bad = MakeLakesOnlyWorld();
    bad.flowDirection[2] = 9;
    EXPECT_FALSE(r.Init(bad));
    EXPECT_GT(r.err.Length(), 0u);
    EXPECT_TRUE(r.sim.IsInitialised());
    EXPECT_EQ(r.sim.Terrain().width, terrainBefore.width);
    EXPECT_EQ(r.sim.Terrain().height, terrainBefore.height);
    EXPECT_TRUE(SameBytes(r.sim.Terrain().elevation, terrainBefore.elevation));
    EXPECT_EQ(r.sim.Fields().CellCount(), before.CellCount());
    EXPECT_TRUE(SameBytes(r.sim.Fields().riverFlow, before.riverFlow));
    EXPECT_TRUE(SameBytes(r.sim.Fields().surfaceWater, before.surfaceWater));
    EXPECT_TRUE(SameBytes(r.sim.Fields().passability, before.passability));
    EXPECT_TRUE(SameBytes(r.sim.Basins().volume, basinsBefore.volume));
    EXPECT_EQ(r.sim.Basins().volume.Size(), basinsBefore.volume.Size());
}

// ---- Feature 1 task 7: Initialise seeding (AC 1, AC 10, AC 13 size half) ----

namespace
{
struct SeedRig
{
    HydrologyParameters params;
    HydrologySimulation sim;
    String256 err;
    SeedRig() : params(MakeTestParameters(T::ShippedBiomeRegistry())) { params.freezeRate = 0.0f; }   // absent T reads as 0: keep P1 out of the seed tests

    static HydrologyTerrain Grassland(HydrologyTerrain t)
    {
        const BiomeIndex grass = T::B("Biome.Grassland");
        for (uint32_t c = 0; c < t.biome.Size(); ++c) t.biome[c] = grass;
        return t;
    }
    bool Init(const HydrologyTerrain& t) { err.Clear(); return sim.Initialise(t, params, T::ShippedBiomeRegistry(), err); }
    float Soil(uint32_t c) const { return sim.Fields().soilMoisture[c]; }
    float Ground(uint32_t c) const { return sim.Fields().groundWater[c]; }
};

bool InBasin(const HydrologyTerrain& t, uint32_t b, uint32_t cell)
{
    const BasinRecord& r = t.basins[b];
    for (uint32_t i = 0; i < r.cellCount; ++i)
        if (t.basinCells[r.firstCell + i] == cell) return true;
    return false;
}
}

TEST(HydrologyInitialiseSeed, BasinVolumesIceAndArraySizes)
{
    SeedRig r;
    const HydrologyTerrain t = SeedRig::Grassland(MakeTwoLakesDryBasinRiver());
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    const uint32_t n = t.width * t.height;
    ASSERT_EQ(r.sim.WorkingBasins().Size(), 3u);
    EXPECT_EQ(r.sim.DroppedBasinCount(), 0u);
    // beds 8, 7.5, 7.5, 8.5 under spill 9: (1 + 1.5 + 1.5 + 0.5) * 20 = 90
    EXPECT_NEAR(r.sim.Basins().volume[0], 90.0f, 1e-3f);
    EXPECT_NEAR(r.sim.Basins().volume[1], 90.0f, 1e-3f);
    EXPECT_NEAR(r.sim.Basins().volume[0], Capacity(t, 0), 1e-3f);
    EXPECT_FLOAT_EQ(r.sim.Basins().volume[2], 0.0f);
    EXPECT_EQ(r.sim.Basins().volume.Size(), 3u);
    EXPECT_EQ(r.sim.Basins().iceFraction.Size(), 3u);
    EXPECT_EQ(r.sim.Basins().level.Size(), 3u);
    for (uint32_t b = 0; b < 3; ++b) EXPECT_FLOAT_EQ(r.sim.Basins().iceFraction[b], 0.0f);
    const HydrologyFields& f = r.sim.Fields();
    EXPECT_EQ(f.surfaceWater.Size(), n);   EXPECT_EQ(f.soilMoisture.Size(), n);   EXPECT_EQ(f.groundWater.Size(), n);
    EXPECT_EQ(f.riverStore.Size(), n);     EXPECT_EQ(f.riverFlow.Size(), n);      EXPECT_EQ(f.meanFlow.Size(), n);
    EXPECT_EQ(f.ice.Size(), n);            EXPECT_EQ(f.glacier.Size(), n);        EXPECT_EQ(f.openWater.Size(), n);
    EXPECT_EQ(f.inundatedWeeks.Size(), n); EXPECT_EQ(f.exposedWeeks.Size(), n);   EXPECT_EQ(f.snowYears.Size(), n);
    EXPECT_EQ(f.lowFlowWeeks.Size(), n);   EXPECT_EQ(f.glacierWeeks.Size(), n);   EXPECT_EQ(f.glacierFreeWeeks.Size(), n);
    EXPECT_EQ(f.glacierEligible.Size(), n); EXPECT_EQ(f.flooded.Size(), n);       EXPECT_EQ(f.passability.Size(), n);
    EXPECT_EQ(r.sim.EffectiveSoilCapacity().Size(), n);
    for (uint32_t b = 0; b < 3; ++b) EXPECT_EQ(r.sim.WorkingBasins()[b], b);
}

TEST(HydrologyInitialiseSeed, LandStoresFollowFractionsAndCapacity)
{
    SeedRig r;
    const HydrologyTerrain t = SeedRig::Grassland(MakeTwoLakesDryBasinRiver());
    ASSERT_TRUE(r.Init(t));
    const BiomeIndex grass = T::B("Biome.Grassland");
    EXPECT_FLOAT_EQ(r.params.soilCapacity[grass], 0.6f);
    const uint32_t land = 5 * t.width + 6;   // free land cell, not in any basin
    EXPECT_NEAR(r.Soil(land), 0.5f * 0.6f * 1.0f, 1e-6f);
    EXPECT_NEAR(r.Ground(land), 0.3f * 2.0f, 1e-6f);
    EXPECT_NEAR(r.sim.EffectiveSoilCapacity()[land], 0.6f, 1e-6f);
}

TEST(HydrologyInitialiseSeed, ZeroFractionsGiveZeroStores)
{
    SeedRig r;
    r.params.initSoilFraction = 0.0f;
    r.params.initGroundFraction = 0.0f;
    const HydrologyTerrain t = SeedRig::Grassland(MakeTwoLakesDryBasinRiver());
    ASSERT_TRUE(r.Init(t));
    for (uint32_t c = 0; c < t.width * t.height; ++c)
    {
        EXPECT_EQ(r.Soil(c), 0.0f) << c;
        EXPECT_EQ(r.Ground(c), 0.0f) << c;
    }
    EXPECT_NEAR(r.sim.EffectiveSoilCapacity()[5 * t.width + 6], 0.6f, 1e-6f);
}

TEST(HydrologyInitialiseSeed, SoilDepthMultiplierScalesCapacity)
{
    SeedRig r;
    HydrologyTerrain t = SeedRig::Grassland(MakeTwoLakesDryBasinRiver());
    const uint32_t land = 5 * t.width + 6;
    t.soilDepthMult[land] = 0.4f;
    ASSERT_TRUE(r.Init(t));
    EXPECT_NEAR(r.sim.EffectiveSoilCapacity()[land], 0.4f * 0.6f, 1e-6f);
    EXPECT_NEAR(r.Soil(land), 0.5f * 0.4f * 0.6f, 1e-6f);
    EXPECT_NEAR(r.Ground(land), 0.6f, 1e-6f);   // ground water is not scaled by soil depth
}

TEST(HydrologyInitialiseSeed, LakeAndOceanCellsHoldNoLandStoresDryBasinDoes)
{
    SeedRig r;
    HydrologyTerrain t = SeedRig::Grassland(MakeTwoLakesDryBasinRiver());
    const uint32_t ocean = 5 * t.width + 7;
    t.biome[ocean] = T::ShippedBiomeRegistry().Role(BiomeRole::Ocean);
    ASSERT_TRUE(r.Init(t));
    for (uint32_t b = 0; b < 3; ++b)
        for (uint32_t i = 0; i < t.basins[b].cellCount; ++i)
        {
            const uint32_t c = t.basinCells[t.basins[b].firstCell + i];
            if (t.basins[b].isLake)
            {
                EXPECT_EQ(r.Soil(c), 0.0f) << "lake " << b << " cell " << c;
                EXPECT_EQ(r.Ground(c), 0.0f) << "lake " << b << " cell " << c;
            }
            else
            {
                EXPECT_NEAR(r.Soil(c), 0.3f, 1e-6f) << c;
                EXPECT_NEAR(r.Ground(c), 0.6f, 1e-6f) << c;
            }
        }
    EXPECT_EQ(r.Soil(ocean), 0.0f);
    EXPECT_EQ(r.Ground(ocean), 0.0f);
}

TEST(HydrologyInitialiseSeed, FlowAndIceFieldsStartZero)
{
    SeedRig r;
    const HydrologyTerrain t = SeedRig::Grassland(MakeTwoLakesDryBasinRiver());
    ASSERT_TRUE(r.Init(t));
    const HydrologyFields& f = r.sim.Fields();
    for (uint32_t c = 0; c < t.width * t.height; ++c)
    {
        EXPECT_EQ(f.meanFlow[c], 0.0f);
        EXPECT_EQ(f.riverStore[c], 0.0f);
        EXPECT_EQ(f.riverFlow[c], 0.0f);
        EXPECT_EQ(f.surfaceWater[c], 0.0f);
        EXPECT_EQ(f.ice[c], 0.0f);
        EXPECT_EQ(f.glacier[c], 0.0f);
    }
}

TEST(HydrologyInitialiseSeed, DerivedFieldsConsistentWithSeededVolumes)
{
    SeedRig r;
    const HydrologyTerrain t = SeedRig::Grassland(MakeTwoLakesDryBasinRiver());
    ASSERT_TRUE(r.Init(t));
    for (uint32_t b = 0; b < 3; ++b)
    {
        BasinCurve curve;
        curve.Build(t, t.basins[b], 20.0f);
        EXPECT_NEAR(r.sim.Basins().level[b], curve.LevelForVolume(r.sim.Basins().volume[b]), 1e-6f) << b;
    }
    EXPECT_NEAR(r.sim.Basins().level[0], 9.0f, 1e-6f);   // full lake sits at the spill height
    for (uint32_t b = 0; b < 2; ++b)
        for (uint32_t i = 0; i < t.basins[b].cellCount; ++i)
        {
            const uint32_t c = t.basinCells[t.basins[b].firstCell + i];
            EXPECT_FLOAT_EQ(r.sim.Fields().openWater[c], 1.0f) << c;
            // beds 8, 7.5, 7.5, 8.5 under level 9: depths 1, 1.5, 1.5, 0.5, times depth scale 20 -> all beyond ford depth 0.5
            const Passability want = Passability::Deep;
            EXPECT_EQ(static_cast<Passability>(r.sim.Fields().passability[c]), want) << b << "/" << i;
        }
    for (uint32_t i = 0; i < t.basins[2].cellCount; ++i)
    {
        const uint32_t c = t.basinCells[t.basins[2].firstCell + i];
        EXPECT_EQ(static_cast<Passability>(r.sim.Fields().passability[c]), Passability::Dry);
        EXPECT_FLOAT_EQ(r.sim.Fields().openWater[c], 0.0f);
    }
    EXPECT_FALSE(InBasin(t, 2, 0));
}

TEST(HydrologyInitialiseSeed, ProtectedLakeCellIsCappedAtFordable)
{
    SeedRig r;
    HydrologyTerrain t = SeedRig::Grassland(MakeTwoLakesDryBasinRiver());
    const uint32_t deep = t.basinCells[t.basins[0].firstCell + 1];
    t.isProtected[deep] = 1;
    ASSERT_TRUE(r.Init(t));
    EXPECT_EQ(static_cast<Passability>(r.sim.Fields().passability[deep]), Passability::Fordable);
}

TEST(HydrologyInitialiseSeed, UnknownBiomeResolvesToFallbackRow)
{
    SeedRig r;
    const BiomeIndex fb = T::ShippedBiomeRegistry().Role(BiomeRole::Fallback);
    r.params.soilCapacity[fb] = 0.77f;
    HydrologyTerrain t = SeedRig::Grassland(MakeTwoLakesDryBasinRiver());
    const uint32_t a = 5 * t.width + 6, b = 5 * t.width + 7;
    t.biome[a] = 250;
    t.biome[b] = kNoBiome;
    t.soilDepthMult[a] = 0.5f;
    ASSERT_TRUE(r.Init(t));
    EXPECT_NEAR(r.sim.EffectiveSoilCapacity()[a], 0.77f * 0.5f, 1e-6f);
    EXPECT_NEAR(r.sim.EffectiveSoilCapacity()[b], 0.77f, 1e-6f);
    EXPECT_NEAR(r.Soil(b), 0.5f * 0.77f, 1e-6f);
}

TEST(HydrologyInitialiseSeed, ReinitialiseReplacesEarlierWorld)
{
    SeedRig r;
    ASSERT_TRUE(r.Init(SeedRig::Grassland(MakeTwoLakesDryBasinRiver())));
    ASSERT_TRUE(r.Init(SeedRig::Grassland(MakeLakesOnlyWorld())));
    EXPECT_EQ(r.sim.WorkingBasins().Size(), 2u);
    EXPECT_EQ(r.sim.Basins().volume.Size(), 2u);
}

// ---- Feature 1 task 8: tiny-depression filter (AC 16) ----

namespace
{
struct FilterRig : SeedRig
{
    bool Kept(uint32_t original) const
    {
        for (uint32_t w = 0; w < sim.WorkingBasins().Size(); ++w)
            if (sim.WorkingBasins()[w] == original) return true;
        return false;
    }
};
}

TEST(HydrologyInitialiseFilter, DefaultsDropTwoTinyDepressionsKeepBigOneAndLake)
{
    FilterRig r;
    const HydrologyTerrain t = SeedRig::Grassland(MakeTinyDepressions());
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    EXPECT_FALSE(r.Kept(0));
    EXPECT_FALSE(r.Kept(1));
    EXPECT_TRUE(r.Kept(2));
    EXPECT_TRUE(r.Kept(3));
    EXPECT_EQ(r.sim.DroppedBasinCount(), 2u);
    ASSERT_EQ(r.sim.WorkingBasins().Size(), 2u);
    EXPECT_EQ(r.sim.WorkingBasins()[0], 2u);   // original relative order
    EXPECT_EQ(r.sim.WorkingBasins()[1], 3u);
    EXPECT_EQ(r.sim.Basins().volume.Size(), 2u);
    EXPECT_EQ(r.sim.Basins().iceFraction.Size(), 2u);
    EXPECT_EQ(r.sim.Basins().level.Size(), 2u);
}

TEST(HydrologyInitialiseFilter, DroppedCellsActAsPlainLand)
{
    FilterRig r;
    const HydrologyTerrain t = SeedRig::Grassland(MakeTinyDepressions());
    ASSERT_TRUE(r.Init(t));
    ASSERT_TRUE(SameBytes(r.sim.Terrain().flowDirection, t.flowDirection));
    for (uint32_t b = 0; b < 2; ++b)
        for (uint32_t i = 0; i < t.basins[b].cellCount; ++i)
        {
            const uint32_t c = t.basinCells[t.basins[b].firstCell + i];
            EXPECT_EQ(static_cast<Passability>(r.sim.Fields().passability[c]), Passability::Dry) << c;
            EXPECT_FLOAT_EQ(r.sim.Fields().openWater[c], 0.0f) << c;
            EXPECT_EQ(r.sim.Terrain().flowDirection[c], t.flowDirection[c]) << c;
            EXPECT_GT(r.Soil(c), 0.0f) << c;
            EXPECT_GT(r.Ground(c), 0.0f) << c;
        }
    // the surviving lake is still inundated
    const uint32_t lakeCell = t.basinCells[t.basins[3].firstCell];
    EXPECT_FLOAT_EQ(r.sim.Fields().openWater[lakeCell], 1.0f);
}

TEST(HydrologyInitialiseFilter, MinCellsTwoWithZeroCapacityKeepsAll)
{
    FilterRig r;
    r.params.basinMinCells = 2;
    r.params.basinMinCapacity = 0.0f;
    ASSERT_TRUE(r.Init(SeedRig::Grassland(MakeTinyDepressions())));
    EXPECT_EQ(r.sim.DroppedBasinCount(), 0u);
    EXPECT_EQ(r.sim.WorkingBasins().Size(), 4u);
    EXPECT_EQ(r.sim.Basins().volume.Size(), 4u);
}

TEST(HydrologyInitialiseFilter, MinCellsTwoStillDropsLowCapacity)
{
    FilterRig r;
    r.params.basinMinCells = 2;   // capacity floor stays 1.0
    ASSERT_TRUE(r.Init(SeedRig::Grassland(MakeTinyDepressions())));
    EXPECT_FALSE(r.Kept(0));
    EXPECT_FALSE(r.Kept(1));
    EXPECT_EQ(r.sim.DroppedBasinCount(), 2u);
}

TEST(HydrologyInitialiseFilter, LowerCapacityKeepsFiveCellButNotTwoCell)
{
    FilterRig r;
    r.params.basinMinCapacity = 0.4f;
    ASSERT_TRUE(r.Init(SeedRig::Grassland(MakeTinyDepressions())));
    EXPECT_FALSE(r.Kept(0));   // 2 cells < min_cells 3
    EXPECT_TRUE(r.Kept(1));    // 5 cells, capacity 0.5
    EXPECT_TRUE(r.Kept(2));
    EXPECT_TRUE(r.Kept(3));
    EXPECT_EQ(r.sim.DroppedBasinCount(), 1u);
}

TEST(HydrologyInitialiseFilter, MinCellsOneZeroCapacityDropsNothing)
{
    FilterRig r;
    r.params.basinMinCells = 1;
    r.params.basinMinCapacity = 0.0f;
    ASSERT_TRUE(r.Init(SeedRig::Grassland(MakeTinyDepressions())));
    EXPECT_EQ(r.sim.DroppedBasinCount(), 0u);
    EXPECT_EQ(r.sim.WorkingBasins().Size(), 4u);
}

TEST(HydrologyInitialiseFilter, HugeCapacityFloorKeepsOnlyLake)
{
    FilterRig r;
    r.params.basinMinCapacity = 1000.0f;
    ASSERT_TRUE(r.Init(SeedRig::Grassland(MakeTinyDepressions())));
    ASSERT_EQ(r.sim.WorkingBasins().Size(), 1u);
    EXPECT_EQ(r.sim.WorkingBasins()[0], 3u);
    EXPECT_EQ(r.sim.DroppedBasinCount(), 3u);
}

TEST(HydrologyInitialiseFilter, TwoLakesDryBasinRiverDropsNothingByDefault)
{
    FilterRig r;
    ASSERT_TRUE(r.Init(SeedRig::Grassland(MakeTwoLakesDryBasinRiver())));
    EXPECT_EQ(r.sim.DroppedBasinCount(), 0u);
    EXPECT_EQ(r.sim.WorkingBasins().Size(), 3u);
    EXPECT_NEAR(r.sim.Basins().volume[0], 90.0f, 1e-3f);
}

// ---- Feature 1 task 9: in-basin flow directions (AC 17) ----

namespace
{
struct DirRig : SeedRig
{
    uint32_t Pit(const HydrologyTerrain& t, uint32_t b) const
    {
        const BasinRecord& r = t.basins[b];
        uint32_t pit = t.basinCells[r.firstCell];
        for (uint32_t k = 1; k < r.cellCount; ++k)
        {
            const uint32_t c = t.basinCells[r.firstCell + k];
            if (t.bedElevation[c] < t.bedElevation[pit] || (t.bedElevation[c] == t.bedElevation[pit] && c < pit)) pit = c;
        }
        return pit;
    }

    // Follows FlowDirection() from every footprint cell; each step must stay in the footprint and either drop the bed
    // strictly or have no strictly lower in-footprint neighbour (hop fallback). The walk must reach the pit.
    void ExpectReachesPit(const HydrologyTerrain& t, uint32_t b)
    {
        const HexTopology topo(t.width, t.height);
        const BasinRecord& r = t.basins[b];
        const uint32_t pit = Pit(t, b);
        for (uint32_t k = 0; k < r.cellCount; ++k)
        {
            uint32_t cur = t.basinCells[r.firstCell + k];
            uint32_t steps = 0;
            while (cur != pit && steps <= r.cellCount)
            {
                const uint8_t d = sim.FlowDirection()[cur];
                ASSERT_LT(d, 6) << "cell " << cur;
                const uint32_t next = topo.NeighbourAt(cur, d);
                ASSERT_NE(next, kNoCell);
                ASSERT_TRUE(InBasin(t, b, next)) << "step leaves footprint from " << cur;
                if (!(t.bedElevation[next] < t.bedElevation[cur]))
                {
                    for (uint32_t e = 0; e < 6; ++e)
                    {
                        const uint32_t nb = topo.NeighbourAt(cur, e);
                        if (nb != kNoCell && InBasin(t, b, nb))
                            EXPECT_FALSE(t.bedElevation[nb] < t.bedElevation[cur]) << "fallback used though a lower neighbour exists at " << cur;
                    }
                }
                cur = next;
                ++steps;
            }
            EXPECT_EQ(cur, pit) << "cell " << t.basinCells[r.firstCell + k] << " does not reach the pit";
        }
    }
};
}

TEST(HydrologyInitialiseDirections, DryBasinCrossedFlowsToPit)
{
    DirRig r;
    const HydrologyTerrain t = SeedRig::Grassland(MakeDryBasinCrossedBySpillDirections());
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    r.ExpectReachesPit(t, 0);
    const uint32_t pit = r.Pit(t, 0);
    EXPECT_EQ(pit, 3u * t.width + 3u);
    EXPECT_EQ(r.sim.FlowDirection()[Cell(t, 3, 2)], 4);   // N-side cell steps S to the pit
    EXPECT_EQ(r.sim.FlowDirection()[Cell(t, 3, 4)], 1);   // below the pit: steps N
    EXPECT_EQ(r.sim.FlowDirection()[Cell(t, 3, 5)], 1);   // bed tie with row 4: hop fallback toward the pit
}

TEST(HydrologyInitialiseDirections, OutsideFootprintAndTerrainCopyUntouched)
{
    DirRig r;
    const HydrologyTerrain t = SeedRig::Grassland(MakeDryBasinCrossedBySpillDirections());
    ASSERT_TRUE(r.Init(t));
    ASSERT_EQ(r.sim.FlowDirection().Size(), t.flowDirection.Size());
    for (uint32_t c = 0; c < t.flowDirection.Size(); ++c)
        if (!InBasin(t, 0, c)) EXPECT_EQ(r.sim.FlowDirection()[c], t.flowDirection[c]) << c;
    EXPECT_TRUE(SameBytes(r.sim.Terrain().flowDirection, t.flowDirection));
    EXPECT_NE(r.sim.FlowDirection()[Cell(t, 3, 4)], t.flowDirection[Cell(t, 3, 4)]);   // the override is real
}

TEST(HydrologyInitialiseDirections, PitKeepsWorldGenerationDirection)
{
    DirRig r;
    HydrologyTerrain t = SeedRig::Grassland(MakeDryBasinCrossedBySpillDirections());
    const uint32_t pit = r.Pit(t, 0);
    t.flowDirection[pit] = 2;
    ASSERT_TRUE(r.Init(t));
    EXPECT_EQ(r.sim.FlowDirection()[pit], 2);
}

TEST(HydrologyInitialiseDirections, LocalPitFallsBackTowardGlobalPit)
{
    DirRig r;
    HydrologyTerrain t = SeedRig::Grassland(MakeDryBasinCrossedBySpillDirections());
    const uint32_t local = Cell(t, 3, 5);
    t.bedElevation[local] = 7.5f;   // local minimum: both footprint neighbours (8.0, 8.5) are higher
    t.elevation[local] = 7.5f;
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    EXPECT_EQ(r.Pit(t, 0), Cell(t, 3, 3));
    EXPECT_EQ(r.sim.FlowDirection()[local], 1);   // hop fallback, not a descent
    r.ExpectReachesPit(t, 0);
}

TEST(HydrologyInitialiseDirections, TiesResolveToLowestDirectionIndex)
{
    DirRig r;
    HydrologyTerrain t = SeedRig::Grassland(TestGridDetail::Blank());
    const float beds[3] = { 7.0f, 8.0f, 7.0f };
    TestGridDetail::AddColumnBasin(t, 2, 1, 3, beds, 9.0f, false);
    for (uint32_t y = 1; y <= 3; ++y) t.flowDirection[Cell(t, 2, y)] = 4;
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    EXPECT_EQ(r.Pit(t, 0), Cell(t, 2, 1));                 // pit tie: lowest cell index
    EXPECT_EQ(r.sim.FlowDirection()[Cell(t, 2, 1)], 4);    // pit unchanged
    EXPECT_EQ(r.sim.FlowDirection()[Cell(t, 2, 2)], 1);    // N (1) beats S (4), both equally low
    EXPECT_EQ(r.sim.FlowDirection()[Cell(t, 2, 3)], 1);    // local minimum: fallback toward the pit
    r.ExpectReachesPit(t, 0);
}

TEST(HydrologyInitialiseDirections, LakesOnlyWorldHasNoOverride)
{
    DirRig r;
    HydrologyTerrain t = SeedRig::Grassland(MakeLakesOnlyWorld());
    for (uint32_t b = 0; b < t.basins.Size(); ++b)
        for (uint32_t k = 0; k < t.basins[b].cellCount; ++k) t.flowDirection[t.basinCells[t.basins[b].firstCell + k]] = 4;
    ASSERT_TRUE(r.Init(t));
    EXPECT_TRUE(SameBytes(r.sim.FlowDirection(), t.flowDirection));
}

TEST(HydrologyInitialiseDirections, DroppedTinyDepressionKeepsWorldGenerationDirections)
{
    DirRig r;
    HydrologyTerrain t = SeedRig::Grassland(MakeTinyDepressions());
    for (uint32_t b = 0; b < t.basins.Size(); ++b)
        for (uint32_t k = 0; k < t.basins[b].cellCount; ++k) t.flowDirection[t.basinCells[t.basins[b].firstCell + k]] = 4;
    ASSERT_TRUE(r.Init(t));
    ASSERT_EQ(r.sim.DroppedBasinCount(), 2u);
    for (uint32_t b = 0; b < 2; ++b)
        for (uint32_t k = 0; k < t.basins[b].cellCount; ++k)
        {
            const uint32_t c = t.basinCells[t.basins[b].firstCell + k];
            EXPECT_EQ(r.sim.FlowDirection()[c], 4) << "dropped basin " << b << " cell " << c;
        }
    // the kept dry basin (2, equal beds) is overridden: second cell falls back toward the pit
    EXPECT_EQ(r.sim.FlowDirection()[Cell(t, 5, 2)], 1);
    EXPECT_TRUE(SameBytes(r.sim.Terrain().flowDirection, t.flowDirection));
}

TEST(HydrologyInitialiseDirections, LakeBasinsOnNormalWorldAreOverriddenToo)
{
    DirRig r;
    const HydrologyTerrain t = SeedRig::Grassland(MakeTwoLakesDryBasinRiver());
    ASSERT_TRUE(r.Init(t));
    ASSERT_EQ(t.basins[0].isLake, 1);
    r.ExpectReachesPit(t, 0);
    r.ExpectReachesPit(t, 1);
    r.ExpectReachesPit(t, 2);
    EXPECT_EQ(r.Pit(t, 0), Cell(t, 1, 2));
    EXPECT_EQ(r.sim.FlowDirection()[Cell(t, 1, 1)], 4);
    EXPECT_EQ(r.sim.FlowDirection()[Cell(t, 1, 4)], 1);
    EXPECT_EQ(r.sim.FlowDirection()[Cell(t, 1, 2)], 6);   // pit keeps its direction
}

// Dead-end local minimum next to a higher cell must not produce an A -> B -> A flow cycle (amendment 8 task 20).
namespace
{
// Walks FlowDirection() from every footprint cell: stays in the footprint, never repeats a cell, reaches the pit.
void ExpectAcyclicToPit(DirRig& r, const HydrologyTerrain& t, uint32_t b, const char* label)
{
    const HexTopology topo(t.width, t.height);
    const BasinRecord& rec = t.basins[b];
    const uint32_t pit = r.Pit(t, b);
    for (uint32_t k = 0; k < rec.cellCount; ++k)
    {
        uint32_t cur = t.basinCells[rec.firstCell + k];
        std::vector<uint8_t> seen(t.width * t.height, 0);
        while (cur != pit)
        {
            ASSERT_EQ(seen[cur], 0) << label << ": repeated cell " << cur;
            seen[cur] = 1;
            const uint8_t d = r.sim.FlowDirection()[cur];
            ASSERT_LT(d, 6) << label << ": cell " << cur;
            const uint32_t next = topo.NeighbourAt(cur, d);
            ASSERT_NE(next, kNoCell) << label;
            ASSERT_TRUE(InBasin(t, b, next)) << label << ": leaves footprint from " << cur;
            cur = next;
        }
    }
}
}

TEST(HydrologyInitialiseDirections, DeadEndMinimumNextToHigherCellDoesNotCycle)
{
    DirRig r;
    HydrologyTerrain t = SeedRig::Grassland(TestGridDetail::Blank());
    // pit 5.0, C 8.5, B 8.0, A 7.0: A is a dead end whose only neighbour B is higher; B's lowest lower neighbour is A.
    const float beds[4] = { 5.0f, 8.5f, 8.0f, 7.0f };
    TestGridDetail::AddColumnBasin(t, 2, 1, 4, beds, 9.0f, false);
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    EXPECT_EQ(r.Pit(t, 0), Cell(t, 2, 1));
    ExpectAcyclicToPit(r, t, 0, "column");
    EXPECT_EQ(r.sim.FlowDirection()[Cell(t, 2, 4)], 1);   // A steps N to B (closer to the pit)
    EXPECT_EQ(r.sim.FlowDirection()[Cell(t, 2, 3)], 1);   // B steps N to C (the only closer cell), not back to A
}

TEST(HydrologyInitialiseDirections, BumpyBedsAlwaysReachThePitWithoutCycles)
{
    uint32_t state = 12345u;
    auto rnd = [&state]() { state = state * 1664525u + 1013904223u; return static_cast<float>((state >> 8) & 0xFFFF) / 65535.0f; };
    const uint32_t sizes[2] = { 8, 16 };
    for (uint32_t s = 0; s < 2; ++s)
        for (uint32_t trial = 0; trial < 12; ++trial)
        {
            const uint32_t w = sizes[s], h = sizes[s];
            DirRig r;
            HydrologyTerrain t = SeedRig::Grassland(TestGridDetail::BlankSized(w, h));
            BasinRecord rec{};
            rec.firstCell = 0;
            rec.spillHeight = 9.0f;
            rec.spillCell = Cell(t, 0, 0);
            rec.isLake = 0;
            for (uint32_t y = 1; y + 1 < h; ++y)
                for (uint32_t x = 1; x + 1 < w; ++x)
                {
                    const uint32_t c = Cell(t, x, y);
                    const float bed = 1.0f + 7.0f * rnd();
                    t.basinCells.Add(c);
                    t.bedElevation[c] = bed;
                    t.elevation[c] = bed;
                    ++rec.cellCount;
                }
            t.elevation[rec.spillCell] = 9.0f;
            t.bedElevation[rec.spillCell] = 9.0f;
            t.basins.Add(rec);
            const std::string label = "size " + std::to_string(w) + " trial " + std::to_string(trial);
            ASSERT_TRUE(r.Init(t)) << label << ": " << r.err.AsCStr();
            ExpectAcyclicToPit(r, t, 0, label.c_str());
        }
}

// ---- Feature 1 task 10: downstream index, topological order and EC-14 failures (AC 18, AC 11 EC-14 half) ----
#include <algorithm>
#include <string>

namespace
{
struct OrderRig : SeedRig
{
    bool Has(const char* s) const { return err.Contains(s); }
    uint32_t Node(uint32_t pos) const { return sim.TopologicalOrder()[pos]; }

    // Position of each node in the order; asserts the order is a permutation of 0..total-1.
    std::vector<uint32_t> Positions(uint32_t total)
    {
        std::vector<uint32_t> pos(total, 0xFFFFFFFFu);
        EXPECT_EQ(sim.TopologicalOrder().Size(), total);
        for (uint32_t i = 0; i < sim.TopologicalOrder().Size(); ++i)
        {
            const uint32_t v = sim.TopologicalOrder()[i];
            EXPECT_LT(v, total);
            if (v < total)
            {
                EXPECT_EQ(pos[v], 0xFFFFFFFFu) << "node " << v << " twice";
                pos[v] = i;
            }
        }
        for (uint32_t v = 0; v < total; ++v) EXPECT_NE(pos[v], 0xFFFFFFFFu) << "node " << v << " missing";
        return pos;
    }

    // Cell and basin ordering rules. The pit of a working basin whose own step lands in its footprint is exempt (the
    // basin node subsumes it).
    void ExpectValidOrder(const HydrologyTerrain& t)
    {
        const uint32_t n = t.width * t.height;
        const uint32_t wc = sim.WorkingBasins().Size();
        const std::vector<uint32_t> pos = Positions(n + wc);
        ASSERT_EQ(sim.Downstream().Size(), n);
        for (uint32_t c = 0; c < n; ++c)
        {
            const uint32_t d = sim.Downstream()[c];
            if (d == kNoCell) continue;
            bool exempt = false;
            for (uint32_t w = 0; w < wc; ++w)
            {
                const BasinRecord& r = t.basins[sim.WorkingBasins()[w]];
                uint32_t pit = t.basinCells[r.firstCell];
                for (uint32_t k = 1; k < r.cellCount; ++k)
                {
                    const uint32_t x = t.basinCells[r.firstCell + k];
                    if (t.bedElevation[x] < t.bedElevation[pit] || (t.bedElevation[x] == t.bedElevation[pit] && x < pit)) pit = x;
                }
                if (c == pit && InFootprint(t, sim.WorkingBasins()[w], d)) exempt = true;
            }
            if (!exempt) EXPECT_LT(pos[c], pos[d]) << "cell " << c << " must precede its downstream " << d;
        }
        for (uint32_t w = 0; w < wc; ++w)
        {
            const uint32_t b = sim.WorkingBasins()[w];
            const BasinRecord& r = t.basins[b];
            for (uint32_t k = 0; k < r.cellCount; ++k)
                EXPECT_LT(pos[t.basinCells[r.firstCell + k]], pos[n + w]) << "footprint cell before basin " << b;
            EXPECT_LT(pos[n + w], pos[r.spillCell]) << "basin " << b << " before its spill cell";
            for (uint32_t c = 0; c < n; ++c)
            {
                const uint32_t d = sim.Downstream()[c];
                if (d != kNoCell && InFootprint(t, b, d) && !InFootprint(t, b, c))
                    EXPECT_LT(pos[c], pos[n + w]) << "upstream cell " << c << " before basin " << b;
            }
        }
    }
};

// Smallest-ready-first Kahn over cell edges only (reference for tie-breaking).
std::vector<uint32_t> ReferenceOrder(const DynamicArray<uint32_t>& downstream)
{
    const uint32_t n = downstream.Size();
    std::vector<uint32_t> indeg(n, 0), out;
    std::vector<bool> done(n, false);
    for (uint32_t c = 0; c < n; ++c) if (downstream[c] != kNoCell) ++indeg[downstream[c]];
    for (uint32_t step = 0; step < n; ++step)
    {
        uint32_t pick = 0xFFFFFFFFu;
        for (uint32_t c = 0; c < n && pick == 0xFFFFFFFFu; ++c)
            if (!done[c] && indeg[c] == 0) pick = c;
        done[pick] = true;
        out.push_back(pick);
        if (downstream[pick] != kNoCell) --indeg[downstream[pick]];
    }
    return out;
}
}

TEST(HydrologyInitialiseOrder, TwoLakesDryBasinRiverOrderIsValidPermutation)
{
    OrderRig r;
    const HydrologyTerrain t = SeedRig::Grassland(MakeTwoLakesDryBasinRiver());
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    EXPECT_EQ(r.sim.TopologicalOrder().Size(), t.width * t.height + 3u);
    r.ExpectValidOrder(t);
}

TEST(HydrologyInitialiseOrder, DownstreamFollowsEffectiveDirections)
{
    OrderRig r;
    const HydrologyTerrain t = SeedRig::Grassland(MakeTwoLakesDryBasinRiver());
    ASSERT_TRUE(r.Init(t));
    const HexTopology topo(t.width, t.height);
    for (uint32_t c = 0; c < t.width * t.height; ++c)
    {
        const uint8_t d = r.sim.FlowDirection()[c];
        EXPECT_EQ(r.sim.Downstream()[c], d < 6 ? topo.NeighbourAt(c, d) : kNoCell) << c;
    }
    EXPECT_EQ(r.sim.Downstream()[Cell(t, 1, 1)], Cell(t, 1, 2));   // overridden toward the pit
    EXPECT_EQ(r.sim.Downstream()[Cell(t, 1, 2)], kNoCell);         // pit sink
}

TEST(HydrologyInitialiseOrder, CellsUpstreamOfABasinComeBeforeItsNode)
{
    OrderRig r;
    HydrologyTerrain t = SeedRig::Grassland(MakeTwoLakesDryBasinRiver());
    const HexTopology topo(t.width, t.height);
    const uint32_t f = Cell(t, 1, 2);
    uint32_t up = kNoCell;
    for (uint32_t d = 0; d < 6 && up == kNoCell; ++d)
    {
        const uint32_t nb = topo.NeighbourAt(f, d);
        if (nb == kNoCell || nb == t.basins[0].spillCell) continue;
        bool inAny = false;
        for (uint32_t b = 0; b < t.basins.Size(); ++b) inAny = inAny || InFootprint(t, b, nb);
        if (inAny) continue;
        for (uint32_t e = 0; e < 6; ++e)
            if (topo.NeighbourAt(nb, e) == f) { t.flowDirection[nb] = static_cast<uint8_t>(e); up = nb; }
    }
    ASSERT_NE(up, kNoCell);
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    EXPECT_EQ(r.sim.Downstream()[up], f);
    r.ExpectValidOrder(t);
    const std::vector<uint32_t> pos = r.Positions(t.width * t.height + 3u);
    EXPECT_LT(pos[up], pos[t.width * t.height + 0]);
}

TEST(HydrologyInitialiseOrder, NoBasinsGivesAscendingOrderOfAllCells)
{
    OrderRig r;
    const HydrologyTerrain t = SeedRig::Grassland(TestGridDetail::Blank());
    ASSERT_TRUE(r.Init(t));
    const uint32_t n = t.width * t.height;
    ASSERT_EQ(r.sim.TopologicalOrder().Size(), n);
    for (uint32_t i = 0; i < n; ++i) EXPECT_EQ(r.sim.TopologicalOrder()[i], i);
}

TEST(HydrologyInitialiseOrder, ReadyTiesBreakByAscendingIndex)
{
    OrderRig r;
    HydrologyTerrain t = SeedRig::Grassland(TestGridDetail::Blank());
    const HexTopology topo(t.width, t.height);
    t.flowDirection[7] = 0;   // 7 -> a neighbour with a (possibly) lower index, so the order differs from 0..n-1
    ASSERT_NE(topo.NeighbourAt(7, 0), kNoCell);
    t.flowDirection[20] = 1;
    ASSERT_TRUE(r.Init(t));
    const std::vector<uint32_t> ref = ReferenceOrder(r.sim.Downstream());
    ASSERT_EQ(r.sim.TopologicalOrder().Size(), ref.size());
    bool differs = false;
    for (uint32_t i = 0; i < ref.size(); ++i)
    {
        EXPECT_EQ(r.sim.TopologicalOrder()[i], ref[i]) << i;
        differs = differs || ref[i] != i;
    }
    EXPECT_TRUE(differs);
}

TEST(HydrologyInitialiseOrder, TwoRunsGiveByteIdenticalOutput)
{
    OrderRig a, b;
    const HydrologyTerrain t = SeedRig::Grassland(MakeTwoLakesDryBasinRiver());
    ASSERT_TRUE(a.Init(t));
    ASSERT_TRUE(b.Init(t));
    EXPECT_TRUE(SameBytes(a.sim.TopologicalOrder(), b.sim.TopologicalOrder()));
    EXPECT_TRUE(SameBytes(a.sim.Downstream(), b.sim.Downstream()));
    ASSERT_TRUE(b.Init(t));   // re-initialise the same sim
    EXPECT_TRUE(SameBytes(a.sim.TopologicalOrder(), b.sim.TopologicalOrder()));
}

TEST(HydrologyInitialiseOrder, DroppedTinyDepressionIsNotANode)
{
    OrderRig r;
    const HydrologyTerrain t = SeedRig::Grassland(MakeTinyDepressions());
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    ASSERT_EQ(r.sim.WorkingBasins().Size(), 2u);
    EXPECT_EQ(r.sim.TopologicalOrder().Size(), t.width * t.height + 2u);
    r.ExpectValidOrder(t);
}

TEST(HydrologyInitialiseOrder, PitStepIntoOwnFootprintDoesNotFormACycle)
{
    OrderRig r;
    const HydrologyTerrain t = SeedRig::Grassland(MakeDryBasinCrossedBySpillDirections());   // pit keeps direction S
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    r.ExpectValidOrder(t);
}

namespace
{
// Initialises a good world, then attempts `bad`; the earlier world must be unchanged.
void ExpectRejectedAndIntact(OrderRig& r, const HydrologyTerrain& bad)
{
    ASSERT_TRUE(r.Init(SeedRig::Grassland(MakeTwoLakesDryBasinRiver())));
    const HydrologyFields fieldsBefore = r.sim.Fields();
    std::vector<uint32_t> downBefore, orderBefore;
    for (uint32_t i = 0; i < r.sim.Downstream().Size(); ++i) downBefore.push_back(r.sim.Downstream()[i]);
    for (uint32_t i = 0; i < r.sim.TopologicalOrder().Size(); ++i) orderBefore.push_back(r.sim.TopologicalOrder()[i]);
    EXPECT_FALSE(r.Init(bad));
    EXPECT_GT(r.err.Length(), 0u);
    EXPECT_TRUE(r.sim.IsInitialised());
    EXPECT_TRUE(SameBytes(r.sim.Fields().soilMoisture, fieldsBefore.soilMoisture));
    ASSERT_EQ(r.sim.Downstream().Size(), downBefore.size());
    ASSERT_EQ(r.sim.TopologicalOrder().Size(), orderBefore.size());
    EXPECT_EQ(0, std::memcmp(&r.sim.Downstream()[0], downBefore.data(), downBefore.size() * sizeof(uint32_t)));
    EXPECT_EQ(0, std::memcmp(&r.sim.TopologicalOrder()[0], orderBefore.data(), orderBefore.size() * sizeof(uint32_t)));
}
}

TEST(HydrologyInitialiseOrder, FlowCycleRejectedNamingLowestCell)
{
    OrderRig r;
    const HydrologyTerrain t = SeedRig::Grassland(MakeFlowCycle());
    const uint32_t lowest = std::min(Cell(t, 2, 2), std::min(Cell(t, 3, 1), Cell(t, 3, 2)));
    EXPECT_FALSE(r.Init(t));
    EXPECT_FALSE(r.sim.IsInitialised());
    EXPECT_EQ(std::string(r.err.AsCStr()), "flow cycle at cell " + std::to_string(lowest));
    OrderRig r2;
    ExpectRejectedAndIntact(r2, t);
    EXPECT_TRUE(r2.Has("cycle"));
}

TEST(HydrologyInitialiseOrder, SpillCellAboveSpillHeightRejected)
{
    OrderRig r;
    const HydrologyTerrain t = SeedRig::Grassland(MakeSpillCellAboveSpillHeight());
    EXPECT_FALSE(r.Init(t));
    EXPECT_FALSE(r.sim.IsInitialised());
    EXPECT_TRUE(r.Has("spill cell above spill height")) << r.err.AsCStr();
    EXPECT_TRUE(r.Has(("cell " + std::to_string(Cell(t, 2, 5))).c_str())) << r.err.AsCStr();
    OrderRig r2;
    ExpectRejectedAndIntact(r2, t);
}

TEST(HydrologyInitialiseOrder, BuilderRiverLeavingFootprintRejected)
{
    const HydrologyTerrain t = SeedRig::Grassland(MakeRiverLeavingFootprint());
    OrderRig r;
    EXPECT_FALSE(r.Init(t));
    EXPECT_FALSE(r.sim.IsInitialised());
    EXPECT_TRUE(r.Has("leaves footprint")) << r.err.AsCStr();
    EXPECT_TRUE(r.Has(("cell " + std::to_string(Cell(t, 2, 2))).c_str())) << r.err.AsCStr();
    OrderRig r2;
    ExpectRejectedAndIntact(r2, t);
    EXPECT_TRUE(r2.Has("leaves footprint"));
}

TEST(HydrologyInitialiseOrder, RiverInFootprintPointingInFootprintPasses)
{
    OrderRig r;
    HydrologyTerrain t = SeedRig::Grassland(MakeRiverLeavingFootprint());
    t.flowDirection[Cell(t, 2, 2)] = 4;   // S, to (2,3) in the footprint
    t.isRiver[Cell(t, 3, 1)] = 0;
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    r.ExpectValidOrder(t);
}

TEST(HydrologyInitialiseOrder, RiverFlowingIntoSpillCellIsAllowed)
{
    OrderRig r;
    HydrologyTerrain t = SeedRig::Grassland(MakeLakesOnlyWorld());
    const uint32_t c = Cell(t, 1, 4);   // not the pit, sits above the spill cell (1,5)
    t.isRiver[c] = 1;
    t.flowDirection[c] = 4;
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    r.ExpectValidOrder(t);
}

TEST(HydrologyInitialiseOrder, CycleThroughBasinNodeRejectedNamingBasin)
{
    OrderRig r;
    HydrologyTerrain t = SeedRig::Grassland(MakeTwoLakesDryBasinRiver());
    t.flowDirection[t.basins[0].spillCell] = 1;   // spill cell steps back N into the footprint
    EXPECT_FALSE(r.Init(t));
    EXPECT_FALSE(r.sim.IsInitialised());
    EXPECT_TRUE(r.Has("cycle")) << r.err.AsCStr();
    EXPECT_TRUE(r.Has("through basin 0")) << r.err.AsCStr();
    OrderRig r2;
    ExpectRejectedAndIntact(r2, t);
}

// Feature 1 task 11: Initialise lifecycle (lakes-only, re-initialise, determinism, no retention of the caller's terrain).
namespace
{
#define LC_SAME(a, b) EXPECT_TRUE(SameBytes((a), (b))) << #a

void ExpectFieldsSame(const HydrologyFields& a, const HydrologyFields& b)
{
    LC_SAME(a.surfaceWater, b.surfaceWater); LC_SAME(a.soilMoisture, b.soilMoisture); LC_SAME(a.groundWater, b.groundWater);
    LC_SAME(a.riverStore, b.riverStore); LC_SAME(a.riverFlow, b.riverFlow); LC_SAME(a.meanFlow, b.meanFlow);
    LC_SAME(a.ice, b.ice); LC_SAME(a.glacier, b.glacier); LC_SAME(a.openWater, b.openWater);
    LC_SAME(a.inundatedWeeks, b.inundatedWeeks); LC_SAME(a.exposedWeeks, b.exposedWeeks); LC_SAME(a.snowYears, b.snowYears);
    LC_SAME(a.lowFlowWeeks, b.lowFlowWeeks); LC_SAME(a.glacierWeeks, b.glacierWeeks);
    LC_SAME(a.glacierFreeWeeks, b.glacierFreeWeeks); LC_SAME(a.glacierEligible, b.glacierEligible);
    LC_SAME(a.flooded, b.flooded); LC_SAME(a.passability, b.passability);
}

void ExpectTerrainSame(const HydrologyTerrain& a, const HydrologyTerrain& b)
{
    EXPECT_EQ(a.width, b.width); EXPECT_EQ(a.height, b.height);
    EXPECT_EQ(a.basinsFromLakesOnly, b.basinsFromLakesOnly);
    LC_SAME(a.elevation, b.elevation); LC_SAME(a.bedElevation, b.bedElevation); LC_SAME(a.flowDirection, b.flowDirection);
    LC_SAME(a.waterSource, b.waterSource); LC_SAME(a.isRiver, b.isRiver); LC_SAME(a.isProtected, b.isProtected);
    LC_SAME(a.terrainType, b.terrainType); LC_SAME(a.soilDepthMult, b.soilDepthMult); LC_SAME(a.biome, b.biome);
    LC_SAME(a.basinCells, b.basinCells); LC_SAME(a.basins, b.basins);
}

void ExpectSimsSame(const HydrologySimulation& a, const HydrologySimulation& b)
{
    EXPECT_EQ(a.IsInitialised(), b.IsInitialised());
    ExpectFieldsSame(a.Fields(), b.Fields());
    LC_SAME(a.Basins().volume, b.Basins().volume); LC_SAME(a.Basins().iceFraction, b.Basins().iceFraction);
    LC_SAME(a.Basins().level, b.Basins().level);
    LC_SAME(a.Downstream(), b.Downstream()); LC_SAME(a.TopologicalOrder(), b.TopologicalOrder());
    LC_SAME(a.FlowDirection(), b.FlowDirection()); LC_SAME(a.EffectiveSoilCapacity(), b.EffectiveSoilCapacity());
    LC_SAME(a.WorkingBasins(), b.WorkingBasins());
    EXPECT_EQ(a.DroppedBasinCount(), b.DroppedBasinCount());
    ExpectTerrainSame(a.Terrain(), b.Terrain());
}
}

TEST(HydrologyInitialiseLifecycle, LakesOnlyWorldKeepsEveryLakeAndItsDirections)
{
    SeedRig r;
    const HydrologyTerrain t = SeedRig::Grassland(MakeLakesOnlyWorld());
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    EXPECT_EQ(r.sim.DroppedBasinCount(), 0u);
    EXPECT_EQ(r.sim.WorkingBasins().Size(), t.basins.Size());
    EXPECT_TRUE(SameBytes(r.sim.FlowDirection(), t.flowDirection));
}

TEST(HydrologyInitialiseLifecycle, LakesOnlyKeepsTinyLakesToo)
{
    SeedRig r;
    r.params.basinMinCells = 100;
    r.params.basinMinCapacity = 1.0e9f;
    const HydrologyTerrain t = SeedRig::Grassland(MakeLakesOnlyWorld());
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    EXPECT_EQ(r.sim.DroppedBasinCount(), 0u);
    EXPECT_EQ(r.sim.WorkingBasins().Size(), t.basins.Size());
}

TEST(HydrologyInitialiseLifecycle, LakesOnlyWorldWithDryBasinRejected)
{
    SeedRig r;
    EXPECT_FALSE(r.Init(SeedRig::Grassland(MakeLakesOnlyWorldWithDryBasin())));
    EXPECT_FALSE(r.sim.IsInitialised());
    EXPECT_GT(r.err.Length(), 0u);
}

TEST(HydrologyInitialiseLifecycle, ReinitialiseWithDifferentTerrainEqualsFreshSimulation)
{
    SeedRig used, fresh;
    const HydrologyTerrain first = SeedRig::Grassland(MakeTwoLakesDryBasinRiver());
    const HydrologyTerrain second = SeedRig::Grassland(MakeTinyDepressions());
    ASSERT_TRUE(used.Init(first));
    ASSERT_TRUE(used.Init(second));
    ASSERT_TRUE(fresh.Init(second));
    ExpectSimsSame(used.sim, fresh.sim);
}

TEST(HydrologyInitialiseLifecycle, ReinitialiseAcrossEveryGridPairEqualsFresh)
{
    DynamicArray<Named> all = AllGrids();
    for (uint32_t i = 0; i < all.Size(); ++i)
        for (uint32_t j = 0; j < all.Size(); ++j)
        {
            SeedRig used, fresh;
            const HydrologyTerrain a = SeedRig::Grassland(all[i].t), b = SeedRig::Grassland(all[j].t);
            if (!fresh.Init(b)) continue;   // grids built to be rejected are covered elsewhere
            if (!used.Init(a)) continue;
            ASSERT_TRUE(used.Init(b)) << all[i].name << " -> " << all[j].name;
            ExpectSimsSame(used.sim, fresh.sim);
        }
}

TEST(HydrologyInitialiseLifecycle, ReinitialiseToLakesOnlyAfterBasinWorldDropsOldState)
{
    SeedRig used, fresh;
    const HydrologyTerrain lakes = SeedRig::Grassland(MakeLakesOnlyWorld());
    ASSERT_TRUE(used.Init(SeedRig::Grassland(MakeTwoLakesDryBasinRiver())));
    ASSERT_TRUE(used.Init(lakes));
    ASSERT_TRUE(fresh.Init(lakes));
    ExpectSimsSame(used.sim, fresh.sim);
}

TEST(HydrologyInitialiseLifecycle, SameInputsTwiceAreByteIdentical)
{
    SeedRig a, b;
    DynamicArray<Named> all = AllGrids();
    for (uint32_t i = 0; i < all.Size(); ++i)
    {
        const HydrologyTerrain t = SeedRig::Grassland(all[i].t);
        const bool okA = a.Init(t), okB = b.Init(t);
        EXPECT_EQ(okA, okB) << all[i].name;
        if (okA && okB) ExpectSimsSame(a.sim, b.sim);
    }
}

TEST(HydrologyInitialiseLifecycle, CallersTerrainIsNotRetained)
{
    SeedRig r, ref;
    HydrologyTerrain t = SeedRig::Grassland(MakeTwoLakesDryBasinRiver());
    const HydrologyTerrain pristine = t;
    ASSERT_TRUE(r.Init(t));
    ASSERT_TRUE(ref.Init(pristine));
    for (uint32_t c = 0; c < t.elevation.Size(); ++c)
    {
        t.elevation[c] += 5.0f; t.bedElevation[c] += 5.0f; t.flowDirection[c] = 6; t.biome[c] = 0;
    }
    for (uint32_t b = 0; b < t.basins.Size(); ++b) t.basins[b].spillHeight += 9.0f;
    for (uint32_t k = 0; k < t.basinCells.Size(); ++k) t.basinCells[k] = 0;
    t.width = 1; t.height = 1;
    ExpectSimsSame(r.sim, ref.sim);
    ExpectTerrainSame(r.sim.Terrain(), pristine);
}

TEST(HydrologyInitialiseLifecycle, ChangedParamsAndReinitialiseChangeDerivedState)
{
    SeedRig r;
    const HydrologyTerrain t = SeedRig::Grassland(MakeTwoLakesDryBasinRiver());
    ASSERT_TRUE(r.Init(t));
    const float before = r.sim.EffectiveSoilCapacity()[0];
    const float soilBefore = r.sim.Fields().soilMoisture[0];
    const BiomeIndex grass = T::B("Biome.Grassland");
    r.params.soilCapacity[grass] *= 2.0f;
    ASSERT_TRUE(r.Init(t));
    EXPECT_FLOAT_EQ(r.sim.EffectiveSoilCapacity()[0], before * 2.0f);
    EXPECT_NE(r.sim.Fields().soilMoisture[0], soilBefore);
}

// ---- Water-pipeline task 6b: neutral-start river seed (AC 28, AC 29, AC 31 baseline plumbing) ----

namespace
{
// Confluence with hand-set World Generation accumulation: feeders 1 and 2, target 3, outlet 6; a non-river cell carries 9.
struct RiverSeedGrid
{
    HydrologyTerrain t;
    uint32_t feederN, feederNW, target, down, dryCell;
    RiverSeedGrid()
    {
        t = SeedRig::Grassland(MakeConfluence());
        const HexTopology topo(t.width, t.height);
        target = 4 * t.width + 4;
        down = topo.NeighbourAt(target, 4);
        feederN = topo.NeighbourAt(target, 1);
        feederNW = topo.NeighbourAt(target, 2);
        dryCell = 1 * t.width + 1;
        t.flowAccumulation[feederN] = 1.0f;
        t.flowAccumulation[feederNW] = 2.0f;
        t.flowAccumulation[target] = 3.0f;
        t.flowAccumulation[down] = 6.0f;
        t.flowAccumulation[dryCell] = 9.0f;
    }
    float SeededTotal(float baseline) const { return baseline * (1.0f + 2.0f + 3.0f + 6.0f); }
};
}

TEST(HydrologyInitialiseRiverSeed, RiverCellsSeededInProportionToAccumulationAndOthersUntouched)
{
    const RiverSeedGrid g;
    SeedRig seeded, zero;
    seeded.params.initRiverBaseline = 0.5f;
    zero.params.initRiverBaseline = 0.0f;
    ASSERT_TRUE(seeded.Init(g.t)) << seeded.err.AsCStr();
    ASSERT_TRUE(zero.Init(g.t));
    const HydrologyFields& f = seeded.sim.Fields();
    const struct { uint32_t cell; float acc; } rivers[] = { { g.feederN, 1.0f }, { g.feederNW, 2.0f }, { g.target, 3.0f }, { g.down, 6.0f } };
    for (const auto& r : rivers)
    {
        EXPECT_FLOAT_EQ(f.riverStore[r.cell], 0.5f * r.acc) << r.cell;   // independent hand value
    }
    EXPECT_FLOAT_EQ(f.riverStore[g.target] / f.riverStore[g.feederN], 3.0f);
    // meanFlow is the equilibrium flow the seeded stores produce: k x (store + upstream flow), cascade order, no new water.
    const auto& k = Draoi::HexWorld::Hydrology::Testing::SimulationAccess::ReleaseRate(seeded.sim);
    const float flowN  = k[g.feederN]  * 0.5f * 1.0f;
    const float flowNW = k[g.feederNW] * 0.5f * 2.0f;
    const float flowT  = k[g.target]   * (0.5f * 3.0f + flowN + flowNW);
    const float flowD  = k[g.down]     * (0.5f * 6.0f + flowT);
    EXPECT_FLOAT_EQ(f.meanFlow[g.feederN], flowN);
    EXPECT_FLOAT_EQ(f.meanFlow[g.feederNW], flowNW);
    EXPECT_FLOAT_EQ(f.meanFlow[g.target], flowT);
    EXPECT_FLOAT_EQ(f.meanFlow[g.down], flowD);
    for (const auto& r : rivers) EXPECT_GT(f.meanFlow[r.cell], 0.0f) << r.cell;   // non-zero wherever the store is
    const HydrologyFields& z = zero.sim.Fields();
    for (uint32_t c = 0; c < g.t.width * g.t.height; ++c)
    {
        if (g.t.isRiver[c]) continue;
        EXPECT_EQ(f.riverStore[c], z.riverStore[c]) << c;
        EXPECT_EQ(f.meanFlow[c], z.meanFlow[c]) << c;
        EXPECT_EQ(f.riverStore[c], 0.0f) << c;
    }
    // Nothing but the two river arrays differs from the baseline-0 start.
    EXPECT_TRUE(SameBytes(f.soilMoisture, z.soilMoisture));
    EXPECT_TRUE(SameBytes(f.groundWater, z.groundWater));
    EXPECT_TRUE(SameBytes(f.surfaceWater, z.surfaceWater));
    EXPECT_TRUE(SameBytes(f.riverFlow, z.riverFlow));
}

TEST(HydrologyInitialiseRiverSeed, OceanRiverCellIsNotSeeded)
{
    RiverSeedGrid g;
    g.t.biome[g.down] = T::ShippedBiomeRegistry().Role(BiomeRole::Ocean);
    SeedRig r;
    r.params.initRiverBaseline = 0.5f;
    ASSERT_TRUE(r.Init(g.t));
    EXPECT_EQ(r.sim.Fields().riverStore[g.down], 0.0f);
    EXPECT_EQ(r.sim.Fields().meanFlow[g.down], 0.0f);
    EXPECT_FLOAT_EQ(r.sim.Fields().riverStore[g.target], 1.5f);
}

TEST(HydrologyInitialiseRiverSeed, BaselineZeroIsBitIdenticalToTheEmptyRiverSeed)
{
    const RiverSeedGrid g;
    SeedRig withAcc, noAcc;
    withAcc.params.initRiverBaseline = 0.0f;
    noAcc.params.initRiverBaseline = 0.0f;
    HydrologyTerrain flat = g.t;
    for (uint32_t c = 0; c < flat.flowAccumulation.Size(); ++c) flat.flowAccumulation[c] = 0.0f;
    ASSERT_TRUE(withAcc.Init(g.t));
    ASSERT_TRUE(noAcc.Init(flat));
    ExpectSimsSame(withAcc.sim, noAcc.sim);
    const HydrologyFields& f = withAcc.sim.Fields();
    DynamicArray<float> zeros;
    zeros.Reserve(f.riverStore.Size() + 8);
    for (uint32_t c = 0; c < f.riverStore.Size(); ++c) zeros.Add(0.0f);
    EXPECT_TRUE(SameBytes(f.riverStore, zeros));
    EXPECT_TRUE(SameBytes(f.meanFlow, zeros));
}

TEST(HydrologyInitialiseRiverSeed, ApplyPhaseSeedDoesNotClobberRiverSeed)
{
    const RiverSeedGrid g;
    SeedRig r;
    r.params.initRiverBaseline = 0.5f;
    ASSERT_TRUE(r.Init(g.t));
    const uint32_t n = g.t.width * g.t.height;
    std::vector<float> store(n), mean(n), cold(n, 1.0f);
    std::vector<uint8_t> snow(n, 1);
    for (uint32_t c = 0; c < n; ++c) { store[c] = r.sim.Fields().riverStore[c]; mean[c] = r.sim.Fields().meanFlow[c]; }
    r.sim.ApplyPhaseSeed(cold.data(), snow.data());
    for (uint32_t c = 0; c < n; ++c)
    {
        EXPECT_EQ(r.sim.Fields().riverStore[c], store[c]) << c;
        EXPECT_EQ(r.sim.Fields().meanFlow[c], mean[c]) << c;
    }
    EXPECT_FLOAT_EQ(r.sim.Fields().riverStore[g.down], 3.0f);
}

TEST(HydrologyInitialiseRiverSeed, FirstStepErrorExcludesSeed)
{
    // Passes are still empty here, so this checks the storage-baseline plumbing only; water-pipeline task 21a covers the
    // balance end to end.
    const RiverSeedGrid g;
    SeedRig r;
    r.params.initRiverBaseline = 0.5f;
    ASSERT_TRUE(r.Init(g.t));
    Dia::ParallelExecutor::SerialExecutor ex;
    r.sim.Step(r.params, WaterInput(), ex);
    const WaterTotals& tot = r.sim.LastTotals();
    // The cascade (P6) now moves seeded river water on; it stays in stores or leaves through seaOut, never vanishes.
    EXPECT_GE(tot.riverStore + tot.surfaceStore + tot.seaOut, static_cast<double>(g.SeededTotal(0.5f)) - 1e-6) << "the seed is stored water";
    EXPECT_LE(std::fabs(tot.error), 1e-4 * std::max({ tot.in, tot.seaOut + tot.etOut + tot.drawOut + tot.basinEvapOut, 1.0 }));
}
