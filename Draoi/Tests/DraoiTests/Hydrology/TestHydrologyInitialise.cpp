// Hydrology Feature 1 task 4: shared test grids and MarkProtected.
#include <gtest/gtest.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestGrids.h>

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
    for (uint32_t c = 0; c < t.isCrossing.Size(); ++c)
    {
        bool want = false;
        for (uint32_t e = 0; e < expected.Size(); ++e) want = want || expected[e] == c;
        EXPECT_EQ(t.isCrossing[c] != 0, want) << c;
        marked += t.isCrossing[c];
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
    for (uint32_t c = 0; c < t.isCrossing.Size(); ++c) marked += t.isCrossing[c];
    EXPECT_EQ(marked, 2u);
    EXPECT_EQ(t.isCrossing[40], 1);
    EXPECT_EQ(t.isCrossing[41], 1);
    EXPECT_EQ(t.isCrossing[1], 0);
    EXPECT_EQ(t.isCrossing[5], 0);
    MarkProtected(t, List({}), List({}), List({}), List({}));
    for (uint32_t c = 0; c < t.isCrossing.Size(); ++c) EXPECT_EQ(t.isCrossing[c], 0);
}
