// A5 hydrology-debug Task 18: inundation overlay plan (AC 5, AC 6). Suite name contains "Overlay" for the
// *Hydrology*Overlay* filter.
#include <gtest/gtest.h>

#include <World/Hydrology/Debug/BasinFullnessOverlayPlan.h>
#include <World/Hydrology/Debug/FlowArrowsOverlayPlan.h>
#include <World/Hydrology/Debug/InundationOverlayPlan.h>

#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestGrids.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestParams.h>

#include <cmath>
#include <set>
#include <vector>

namespace
{
using CoW::Hydrology::BasinFullnessInput;
using CoW::Hydrology::BasinFullnessOverlayPlan;
using CoW::Hydrology::InundationOverlayPlan;
using CoW::Hydrology::InundationPrimitive;
using Kind = InundationPrimitive::Kind;

std::vector<float> Water(uint32_t w, uint32_t h, std::initializer_list<uint32_t> wet)
{
    std::vector<float> v(w * h, 0.0f);
    for (uint32_t c : wet) { v[c] = 1.0f; }
    return v;
}

std::set<uint32_t> Cells(const InundationOverlayPlan& p, Kind k)
{
    std::set<uint32_t> s;
    for (uint32_t i = 0; i < p.PrimitiveCount(); ++i) { if (p.Plan()[i].kind == k) { s.insert(p.Plan()[i].cell); } }
    return s;
}
}

// 5x5 grid, a 3x3 block of wet cells at cols 1-3, rows 1-3. Interior cell (2,2)=12 has a hex neighbour set entirely
// inside the block (odd-q: col 2 even -> (1,1),(1,2),(3,1),(3,2),(2,1),(2,3)), so it is the only non-outline cell.
TEST(HydrologyInundationOverlayPlan, FillCoversExactlyWetCellsAndOutlineIsBoundary)
{
    const uint32_t w = 5, h = 5;
    std::vector<float> ow(w * h, 0.0f);
    std::set<uint32_t> wet;
    for (uint32_t r = 1; r <= 3; ++r) { for (uint32_t c = 1; c <= 3; ++c) { ow[r * w + c] = 0.5f; wet.insert(r * w + c); } }
    InundationOverlayPlan plan(w, h, 4000);
    EXPECT_TRUE(plan.Update(1, ow.data()));
    EXPECT_EQ(Cells(plan, Kind::Fill), wet);
    std::set<uint32_t> expectedOutline = wet;
    expectedOutline.erase(12u);
    EXPECT_EQ(Cells(plan, Kind::Outline), expectedOutline);
    EXPECT_EQ(plan.FillCount(), 9u);
    EXPECT_EQ(plan.OutlineCount(), 8u);
    EXPECT_EQ(plan.PrimitiveCount(), 17u);
    EXPECT_FALSE(plan.Truncated());
    EXPECT_EQ(plan.CoarseStride(), 1u);
}

TEST(HydrologyInundationOverlayPlan, TinyPositiveWaterCountsAndZeroOrNegativeDoesNot)
{
    std::vector<float> ow = {0.0f, 1e-6f, -1.0f, 0.0f};
    InundationOverlayPlan plan(2, 2, 100);
    plan.Update(1, ow.data());
    EXPECT_EQ(Cells(plan, Kind::Fill), (std::set<uint32_t>{1u}));
}

TEST(HydrologyInundationOverlayPlan, RecomputesOnlyOnVersionChange)
{
    auto ow = Water(4, 4, {5, 6});
    InundationOverlayPlan plan(4, 4, 100);
    EXPECT_TRUE(plan.Update(7, ow.data()));
    EXPECT_EQ(plan.RecomputeCount(), 1u);
    ow[10] = 1.0f;  // data changes but version does not: plan is not rebuilt
    EXPECT_FALSE(plan.Update(7, ow.data()));
    EXPECT_EQ(plan.RecomputeCount(), 1u);
    EXPECT_EQ(plan.FillCount(), 2u);
    EXPECT_TRUE(plan.Update(8, ow.data()));
    EXPECT_EQ(plan.RecomputeCount(), 2u);
    EXPECT_EQ(plan.FillCount(), 3u);
}

TEST(HydrologyInundationOverlayPlan, FirstUpdateWithVersionZeroStillComputes)
{
    auto ow = Water(3, 3, {4});
    InundationOverlayPlan plan(3, 3, 100);
    EXPECT_TRUE(plan.Update(0, ow.data()));
    EXPECT_EQ(plan.FillCount(), 1u);
}

TEST(HydrologyInundationOverlayPlan, NoWaterGivesEmptyPlan)
{
    auto ow = Water(4, 4, {});
    InundationOverlayPlan plan(4, 4, 100);
    EXPECT_TRUE(plan.Update(1, ow.data()));
    EXPECT_EQ(plan.PrimitiveCount(), 0u);
    EXPECT_FALSE(plan.Truncated());
}

TEST(HydrologyInundationOverlayPlan, AllWaterHasNoOutlineAwayFromNothingAndNoEdgeOutline)
{
    std::vector<float> ow(16, 2.0f);
    InundationOverlayPlan plan(4, 4, 100);
    plan.Update(1, ow.data());
    EXPECT_EQ(plan.FillCount(), 16u);
    EXPECT_EQ(plan.OutlineCount(), 0u);  // grid edge is not a basin boundary
}

TEST(HydrologyInundationOverlayPlan, EmptyGrid)
{
    InundationOverlayPlan plan(0, 0, 100);
    EXPECT_TRUE(plan.Update(1, nullptr));
    EXPECT_EQ(plan.PrimitiveCount(), 0u);
    InundationOverlayPlan plan2(0, 5, 100);
    EXPECT_TRUE(plan2.Update(1, nullptr));
    EXPECT_EQ(plan2.PrimitiveCount(), 0u);
}

TEST(HydrologyInundationOverlayPlan, OneCellGrid)
{
    float dry = 0.0f, wet = 3.0f;
    InundationOverlayPlan plan(1, 1, 100);
    plan.Update(1, &dry);
    EXPECT_EQ(plan.PrimitiveCount(), 0u);
    plan.Update(2, &wet);
    EXPECT_EQ(plan.FillCount(), 1u);
    EXPECT_EQ(plan.OutlineCount(), 0u);
}

TEST(HydrologyInundationOverlayPlan, AtCapIsNotTruncated)
{
    std::vector<float> ow(16, 2.0f);
    InundationOverlayPlan plan(4, 4, 16);  // exactly 16 fills, 0 outlines
    plan.Update(1, ow.data());
    EXPECT_EQ(plan.PrimitiveCount(), 16u);
    EXPECT_FALSE(plan.Truncated());
    EXPECT_FALSE(plan.TruncatedThisWorld());
    EXPECT_FALSE(plan.TakeTruncationWarning());
}

TEST(HydrologyInundationOverlayPlan, OverCapUsesCoarserMaskWithinCap)
{
    std::vector<float> ow(100 * 100, 1.0f);
    InundationOverlayPlan plan(100, 100, 3000);
    plan.Update(1, ow.data());
    EXPECT_LE(plan.PrimitiveCount(), 3000u);
    EXPECT_GT(plan.PrimitiveCount(), 0u);
    EXPECT_TRUE(plan.Truncated());
    EXPECT_GE(plan.CoarseStride(), 2u);
    for (uint32_t i = 0; i < plan.PrimitiveCount(); ++i)
    {
        const uint32_t cell = plan.Plan()[i].cell;
        EXPECT_EQ((cell % 100) % plan.CoarseStride(), 0u);
        EXPECT_EQ((cell / 100) % plan.CoarseStride(), 0u);
    }
}

TEST(HydrologyInundationOverlayPlan, ThinningIsDeterministic)
{
    std::vector<float> ow(100 * 100, 1.0f);
    InundationOverlayPlan a(100, 100, 500), b(100, 100, 500);
    a.Update(1, ow.data());
    b.Update(9, ow.data());
    ASSERT_EQ(a.PrimitiveCount(), b.PrimitiveCount());
    for (uint32_t i = 0; i < a.PrimitiveCount(); ++i)
    {
        EXPECT_EQ(a.Plan()[i].cell, b.Plan()[i].cell);
        EXPECT_EQ(a.Plan()[i].kind, b.Plan()[i].kind);
    }
}

TEST(HydrologyInundationOverlayPlan, TinyCapNeverExceeded)
{
    std::vector<float> ow(30 * 30, 1.0f);
    for (uint32_t cap : {1u, 2u, 3u, 7u})
    {
        InundationOverlayPlan plan(30, 30, cap);
        plan.Update(1, ow.data());
        EXPECT_LE(plan.PrimitiveCount(), cap) << cap;
        EXPECT_GE(plan.PrimitiveCount(), 1u) << cap;
    }
}

TEST(HydrologyInundationOverlayPlan, TruncationWarningOncePerWorld)
{
    std::vector<float> ow(40 * 40, 1.0f);
    InundationOverlayPlan plan(40, 40, 100);
    plan.Update(1, ow.data());
    EXPECT_TRUE(plan.TruncatedThisWorld());
    EXPECT_TRUE(plan.TakeTruncationWarning());
    EXPECT_FALSE(plan.TakeTruncationWarning());
    plan.Update(2, ow.data());  // still truncated, flag latched, no second warning
    EXPECT_TRUE(plan.Truncated());
    EXPECT_TRUE(plan.TruncatedThisWorld());
    EXPECT_FALSE(plan.TakeTruncationWarning());
    plan.ResetWorld();
    EXPECT_FALSE(plan.TruncatedThisWorld());
    EXPECT_EQ(plan.PrimitiveCount(), 0u);
    EXPECT_TRUE(plan.Update(2, ow.data()));  // same version recomputes after a world reset
    EXPECT_TRUE(plan.TakeTruncationWarning());
}

TEST(HydrologyInundationOverlayPlan, FlagLatchesWhenLaterUpdateFitsButPlanNoLongerTruncated)
{
    std::vector<float> big(40 * 40, 1.0f), none(40 * 40, 0.0f);
    InundationOverlayPlan plan(40, 40, 100);
    plan.Update(1, big.data());
    plan.Update(2, none.data());
    EXPECT_FALSE(plan.Truncated());
    EXPECT_TRUE(plan.TruncatedThisWorld());
}

// ---- BasinFullnessOverlayPlan (task 18a, AC 37) ----

namespace
{
BasinFullnessInput Basin(const std::vector<uint32_t>& cells, float volume, float capacity)
{
    BasinFullnessInput b;
    b.cells = cells.data();
    b.cellCount = static_cast<uint32_t>(cells.size());
    b.volume = volume;
    b.capacity = capacity;
    return b;
}
}  // namespace

TEST(HydrologyBasinFullnessOverlayPlan, KnownVolumesGiveZeroHalfAndFull)
{
    const std::vector<uint32_t> a = { 0, 1 }, b = { 4, 5, 6 }, c = { 10 };
    const BasinFullnessInput in[3] = { Basin(a, 0.0f, 10.0f), Basin(b, 5.0f, 10.0f), Basin(c, 10.0f, 10.0f) };
    BasinFullnessOverlayPlan plan(4, 4, 100);
    EXPECT_TRUE(plan.Update(1, in, 3));
    ASSERT_EQ(plan.PrimitiveCount(), 6u);
    EXPECT_EQ(plan.Plan()[0u].cell, 0u);
    EXPECT_FLOAT_EQ(plan.Plan()[0u].fullness, 0.0f);
    EXPECT_FLOAT_EQ(plan.Plan()[1u].fullness, 0.0f);
    EXPECT_EQ(plan.Plan()[2u].cell, 4u);
    EXPECT_FLOAT_EQ(plan.Plan()[2u].fullness, 0.5f);
    EXPECT_FLOAT_EQ(plan.Plan()[4u].fullness, 0.5f);
    EXPECT_EQ(plan.Plan()[5u].cell, 10u);
    EXPECT_FLOAT_EQ(plan.Plan()[5u].fullness, 1.0f);
    EXPECT_FALSE(plan.Truncated());
}

TEST(HydrologyBasinFullnessOverlayPlan, ClampsAboveCapacityAndBelowZero)
{
    EXPECT_FLOAT_EQ(CoW::Hydrology::BasinFullnessValue(25.0f, 10.0f), 1.0f);
    EXPECT_FLOAT_EQ(CoW::Hydrology::BasinFullnessValue(-3.0f, 10.0f), 0.0f);
    const std::vector<uint32_t> a = { 3 };
    const BasinFullnessInput in = Basin(a, 25.0f, 10.0f);
    BasinFullnessOverlayPlan plan(4, 4, 100);
    plan.Update(1, &in, 1);
    ASSERT_EQ(plan.PrimitiveCount(), 1u);
    EXPECT_FLOAT_EQ(plan.Plan()[0u].fullness, 1.0f);
}

TEST(HydrologyBasinFullnessOverlayPlan, ZeroCapacityGivesZeroWithoutDividing)
{
    EXPECT_FLOAT_EQ(CoW::Hydrology::BasinFullnessValue(5.0f, 0.0f), 0.0f);
    EXPECT_FLOAT_EQ(CoW::Hydrology::BasinFullnessValue(0.0f, 0.0f), 0.0f);
    EXPECT_FLOAT_EQ(CoW::Hydrology::BasinFullnessValue(5.0f, -1.0f), 0.0f);
    const std::vector<uint32_t> a = { 2 };
    const BasinFullnessInput in = Basin(a, 5.0f, 0.0f);
    BasinFullnessOverlayPlan plan(4, 4, 100);
    plan.Update(1, &in, 1);
    ASSERT_EQ(plan.PrimitiveCount(), 1u);
    EXPECT_FLOAT_EQ(plan.Plan()[0u].fullness, 0.0f);
}

TEST(HydrologyBasinFullnessOverlayPlan, RecomputesOnlyOnVersionChange)
{
    const std::vector<uint32_t> a = { 1 };
    BasinFullnessInput in = Basin(a, 2.0f, 10.0f);
    BasinFullnessOverlayPlan plan(4, 4, 100);
    EXPECT_TRUE(plan.Update(0, &in, 1));  // version 0 still computes first time
    EXPECT_EQ(plan.RecomputeCount(), 1u);
    in.volume = 9.0f;
    EXPECT_FALSE(plan.Update(0, &in, 1));
    EXPECT_FLOAT_EQ(plan.Plan()[0u].fullness, 0.2f);
    EXPECT_TRUE(plan.Update(1, &in, 1));
    EXPECT_EQ(plan.RecomputeCount(), 2u);
    EXPECT_FLOAT_EQ(plan.Plan()[0u].fullness, 0.9f);
}

TEST(HydrologyBasinFullnessOverlayPlan, NoBasinsGivesEmptyPlan)
{
    BasinFullnessOverlayPlan plan(4, 4, 100);
    EXPECT_TRUE(plan.Update(1, nullptr, 0));
    EXPECT_EQ(plan.PrimitiveCount(), 0u);
    EXPECT_FALSE(plan.Truncated());
    EXPECT_EQ(plan.CoarseStride(), 1u);
}

TEST(HydrologyBasinFullnessOverlayPlan, OneCellBasin)
{
    const std::vector<uint32_t> a = { 15 };
    const BasinFullnessInput in = Basin(a, 1.0f, 4.0f);
    BasinFullnessOverlayPlan plan(4, 4, 100);
    plan.Update(1, &in, 1);
    ASSERT_EQ(plan.PrimitiveCount(), 1u);
    EXPECT_EQ(plan.Plan()[0u].cell, 15u);
    EXPECT_FLOAT_EQ(plan.Plan()[0u].fullness, 0.25f);
}

TEST(HydrologyBasinFullnessOverlayPlan, OutOfGridCellsSkipped)
{
    const std::vector<uint32_t> a = { 3, 16, 99 };
    const BasinFullnessInput in = Basin(a, 1.0f, 2.0f);
    BasinFullnessOverlayPlan plan(4, 4, 100);
    plan.Update(1, &in, 1);
    ASSERT_EQ(plan.PrimitiveCount(), 1u);
    EXPECT_EQ(plan.Plan()[0u].cell, 3u);
}

TEST(HydrologyBasinFullnessOverlayPlan, OverCapUsesCoarserMaskWithinCapAndWarnsOncePerWorld)
{
    std::vector<uint32_t> all(100 * 100);
    for (uint32_t i = 0; i < all.size(); ++i) { all[i] = i; }
    const BasinFullnessInput in = Basin(all, 1.0f, 2.0f);
    BasinFullnessOverlayPlan plan(100, 100, 3000);
    plan.Update(1, &in, 1);
    EXPECT_GT(plan.CoarseStride(), 1u);
    EXPECT_TRUE(plan.Truncated());
    EXPECT_LE(plan.PrimitiveCount(), 3000u);
    EXPECT_GT(plan.PrimitiveCount(), 0u);
    for (uint32_t i = 0; i < plan.PrimitiveCount(); ++i)
    {
        EXPECT_EQ((plan.Plan()[i].cell % 100u) % plan.CoarseStride(), 0u);
        EXPECT_EQ((plan.Plan()[i].cell / 100u) % plan.CoarseStride(), 0u);
    }
    EXPECT_TRUE(plan.TakeTruncationWarning());
    EXPECT_FALSE(plan.TakeTruncationWarning());
    plan.Update(2, &in, 1);
    EXPECT_FALSE(plan.TakeTruncationWarning());
    plan.ResetWorld();
    EXPECT_FALSE(plan.TruncatedThisWorld());
    EXPECT_EQ(plan.PrimitiveCount(), 0u);
    EXPECT_TRUE(plan.Update(2, &in, 1));
    EXPECT_TRUE(plan.TakeTruncationWarning());
}

TEST(HydrologyBasinFullnessOverlayPlan, TinyCapNeverExceeded)
{
    std::vector<uint32_t> all(30 * 30);
    for (uint32_t i = 0; i < all.size(); ++i) { all[i] = i; }
    const BasinFullnessInput in = Basin(all, 1.0f, 2.0f);
    for (uint32_t cap : { 0u, 1u, 2u, 7u })
    {
        BasinFullnessOverlayPlan plan(30, 30, cap);
        plan.Update(1, &in, 1);
        EXPECT_LE(plan.PrimitiveCount(), plan.MaxPrimitives());
    }
}

// ---- FlowArrowsOverlayPlan (task 18b, AC 38) ----

namespace
{
using CoW::Hydrology::FlowArrowsOverlayPlan;
using CoW::Hydrology::FlowArrowMagnitude;

// 4x4 grid, all sinks (6) unless set.
struct ArrowGrid
{
    std::vector<float>   flow = std::vector<float>(16, 0.0f);
    std::vector<uint8_t> dir = std::vector<uint8_t>(16, 6);
};
}  // namespace

TEST(HydrologyFlowArrowsOverlayPlan, DirectionAndMagnitudeMapping)
{
    ArrowGrid g;
    g.flow[5] = 2.0f; g.dir[5] = 4;
    g.flow[6] = 8.0f; g.dir[6] = 0;     // above scale: clamps to 1
    g.flow[9] = 1.0f; g.dir[9] = 2;
    FlowArrowsOverlayPlan plan(4, 4, 100);
    plan.SetConfig(4.0f, 0.5f);
    EXPECT_TRUE(plan.Update(1, g.flow.data(), g.dir.data()));
    ASSERT_EQ(plan.PrimitiveCount(), 3u);
    EXPECT_EQ(plan.Plan()[0u].cell, 5u);
    EXPECT_EQ(plan.Plan()[0u].direction, 4u);
    EXPECT_FLOAT_EQ(plan.Plan()[0u].flow, 2.0f);
    EXPECT_FLOAT_EQ(plan.Plan()[0u].magnitude, 0.5f);
    EXPECT_EQ(plan.Plan()[1u].cell, 6u);
    EXPECT_EQ(plan.Plan()[1u].direction, 0u);
    EXPECT_FLOAT_EQ(plan.Plan()[1u].magnitude, 1.0f);
    EXPECT_EQ(plan.Plan()[2u].cell, 9u);
    EXPECT_EQ(plan.Plan()[2u].direction, 2u);
    EXPECT_FLOAT_EQ(plan.Plan()[2u].magnitude, 0.25f);
}

TEST(HydrologyFlowArrowsOverlayPlan, MagnitudeClampsAndGuards)
{
    EXPECT_FLOAT_EQ(FlowArrowMagnitude(10.0f, 4.0f), 1.0f);
    EXPECT_FLOAT_EQ(FlowArrowMagnitude(-1.0f, 4.0f), 0.0f);
    EXPECT_FLOAT_EQ(FlowArrowMagnitude(1.0f, 4.0f), 0.25f);
    EXPECT_FLOAT_EQ(FlowArrowMagnitude(1.0f, 0.0f), 0.0f);
    EXPECT_FLOAT_EQ(FlowArrowMagnitude(std::nanf(""), 4.0f), 0.0f);
}

TEST(HydrologyFlowArrowsOverlayPlan, BelowThresholdSkippedAtThresholdKept)
{
    ArrowGrid g;
    g.flow[1] = 0.49f; g.dir[1] = 1;
    g.flow[2] = 0.5f;  g.dir[2] = 1;
    g.flow[3] = 0.9f;  g.dir[3] = 1;
    FlowArrowsOverlayPlan plan(4, 4, 100);
    plan.SetConfig(1.0f, 0.5f);
    plan.Update(1, g.flow.data(), g.dir.data());
    ASSERT_EQ(plan.PrimitiveCount(), 2u);
    EXPECT_EQ(plan.Plan()[0u].cell, 2u);
    EXPECT_EQ(plan.Plan()[1u].cell, 3u);
}

TEST(HydrologyFlowArrowsOverlayPlan, SinkCellsGetNoArrow)
{
    ArrowGrid g;
    g.flow[1] = 5.0f;   // dir stays 6 (sink)
    g.flow[2] = 5.0f; g.dir[2] = 3;
    FlowArrowsOverlayPlan plan(4, 4, 100);
    plan.Update(1, g.flow.data(), g.dir.data());
    ASSERT_EQ(plan.PrimitiveCount(), 1u);
    EXPECT_EQ(plan.Plan()[0u].cell, 2u);
}

TEST(HydrologyFlowArrowsOverlayPlan, RecomputesOnlyOnVersionChange)
{
    ArrowGrid g;
    g.flow[3] = 1.0f; g.dir[3] = 4;
    FlowArrowsOverlayPlan plan(4, 4, 100);
    EXPECT_TRUE(plan.Update(0, g.flow.data(), g.dir.data()));
    EXPECT_EQ(plan.RecomputeCount(), 1u);
    g.dir[3] = 1;
    EXPECT_FALSE(plan.Update(0, g.flow.data(), g.dir.data()));
    EXPECT_EQ(plan.Plan()[0u].direction, 4u);
    EXPECT_TRUE(plan.Update(1, g.flow.data(), g.dir.data()));
    EXPECT_EQ(plan.RecomputeCount(), 2u);
    EXPECT_EQ(plan.Plan()[0u].direction, 1u);
}

TEST(HydrologyFlowArrowsOverlayPlan, ChangingScaleOrThresholdChangesPlanAtSameVersion)
{
    ArrowGrid g;
    g.flow[2] = 1.0f; g.dir[2] = 4;
    g.flow[3] = 3.0f; g.dir[3] = 4;
    FlowArrowsOverlayPlan plan(4, 4, 100);
    plan.SetConfig(4.0f, 0.5f);
    plan.Update(7, g.flow.data(), g.dir.data());
    ASSERT_EQ(plan.PrimitiveCount(), 2u);
    EXPECT_FLOAT_EQ(plan.Plan()[1u].magnitude, 0.75f);

    plan.SetConfig(6.0f, 0.5f);   // scale only
    EXPECT_TRUE(plan.Update(7, g.flow.data(), g.dir.data()));
    EXPECT_FLOAT_EQ(plan.Plan()[1u].magnitude, 0.5f);

    plan.SetConfig(6.0f, 2.0f);   // threshold only
    EXPECT_TRUE(plan.Update(7, g.flow.data(), g.dir.data()));
    ASSERT_EQ(plan.PrimitiveCount(), 1u);
    EXPECT_EQ(plan.Plan()[0u].cell, 3u);

    plan.SetConfig(6.0f, 2.0f);   // unchanged: no invalidation
    EXPECT_FALSE(plan.Update(7, g.flow.data(), g.dir.data()));
    plan.SetConfig(0.0f, -1.0f);  // invalid values ignored
    EXPECT_FLOAT_EQ(plan.Scale(), 6.0f);
    EXPECT_FLOAT_EQ(plan.Threshold(), 2.0f);
    EXPECT_FALSE(plan.Update(7, g.flow.data(), g.dir.data()));
}

TEST(HydrologyFlowArrowsOverlayPlan, EmptyGrid)
{
    FlowArrowsOverlayPlan plan(0, 0, 10);
    EXPECT_TRUE(plan.Update(1, nullptr, nullptr));
    EXPECT_EQ(plan.PrimitiveCount(), 0u);
    EXPECT_FALSE(plan.Truncated());
    EXPECT_EQ(plan.CoarseStride(), 1u);
}

TEST(HydrologyFlowArrowsOverlayPlan, OverCapThinsDeterministicallyAndWarnsOncePerWorld)
{
    const uint32_t n = 100 * 100;
    std::vector<float> flow(n, 1.0f);
    std::vector<uint8_t> dir(n, 4);
    FlowArrowsOverlayPlan plan(100, 100, 3000);
    plan.Update(1, flow.data(), dir.data());
    EXPECT_GT(plan.CoarseStride(), 1u);
    EXPECT_TRUE(plan.Truncated());
    EXPECT_LE(plan.PrimitiveCount(), 3000u);
    EXPECT_GT(plan.PrimitiveCount(), 0u);
    for (uint32_t i = 0; i < plan.PrimitiveCount(); ++i)
    {
        EXPECT_EQ((plan.Plan()[i].cell % 100u) % plan.CoarseStride(), 0u);
        EXPECT_EQ((plan.Plan()[i].cell / 100u) % plan.CoarseStride(), 0u);
    }
    std::vector<uint32_t> first;
    for (uint32_t i = 0; i < plan.PrimitiveCount(); ++i) { first.push_back(plan.Plan()[i].cell); }
    FlowArrowsOverlayPlan again(100, 100, 3000);
    again.Update(1, flow.data(), dir.data());
    ASSERT_EQ(again.PrimitiveCount(), first.size());
    for (uint32_t i = 0; i < first.size(); ++i) { EXPECT_EQ(again.Plan()[i].cell, first[i]); }

    EXPECT_TRUE(plan.TakeTruncationWarning());
    EXPECT_FALSE(plan.TakeTruncationWarning());
    plan.Update(2, flow.data(), dir.data());
    EXPECT_FALSE(plan.TakeTruncationWarning());
    plan.ResetWorld();
    EXPECT_FALSE(plan.TruncatedThisWorld());
    EXPECT_EQ(plan.PrimitiveCount(), 0u);
    EXPECT_TRUE(plan.Update(2, flow.data(), dir.data()));
    EXPECT_TRUE(plan.TakeTruncationWarning());
}

TEST(HydrologyFlowArrowsOverlayPlan, CapOfOneNeverExceeded)
{
    const uint32_t n = 30 * 30;
    std::vector<float> flow(n, 1.0f);
    std::vector<uint8_t> dir(n, 4);
    for (uint32_t cap : { 0u, 1u, 2u })
    {
        FlowArrowsOverlayPlan plan(30, 30, cap);
        plan.Update(1, flow.data(), dir.data());
        EXPECT_LE(plan.PrimitiveCount(), plan.MaxPrimitives());
        EXPECT_EQ(plan.PrimitiveCount(), 1u);
        EXPECT_TRUE(plan.TruncatedThisWorld());
    }
}

// AC 38 in-basin override: the sim's effective direction descends the bed toward the pit; World Generation's points S.
TEST(HydrologyFlowArrowsOverlayPlan, AdapterUsesInBasinOverriddenDirection)
{
    using namespace Draoi::HexWorld::Hydrology;
    HydrologyTerrain t = MakeDryBasinCrossedBySpillDirections();
    const Draoi::HexWorld::BiomeIndex land = Draoi::HexWorld::Testing::B("Biome.Grassland");
    for (uint32_t i = 0; i < t.biome.Size(); ++i) { t.biome[i] = land; }
    HydrologySimulation sim;
    const HydrologyParameters params = MakeTestParameters(Draoi::HexWorld::Testing::ShippedBiomeRegistry());
    Dia::Core::Containers::String256 err;
    ASSERT_TRUE(sim.Initialise(t, params, Draoi::HexWorld::Testing::ShippedBiomeRegistry(), err)) << err.AsCStr();

    const uint32_t cell = 5u * t.width + 3u;   // footprint cell below the pit (row 3)
    ASSERT_EQ(sim.Terrain().flowDirection[cell], 4u);
    ASSERT_NE(sim.FlowDirection()[cell], 4u);

    FlowArrowsOverlayPlan plan(t.width, t.height, 1000);
    plan.SetConfig(1.0f, 0.0f);   // riverFlow is 0 before stepping; threshold 0 keeps every non-sink cell
    EXPECT_TRUE(plan.Update(1, sim));
    bool found = false;
    for (uint32_t i = 0; i < plan.PrimitiveCount(); ++i)
    {
        if (plan.Plan()[i].cell == cell)
        {
            found = true;
            EXPECT_EQ(plan.Plan()[i].direction, sim.FlowDirection()[cell]);
            EXPECT_NE(plan.Plan()[i].direction, 4u);
        }
    }
    EXPECT_TRUE(found);
    EXPECT_FALSE(plan.Update(1, sim));
}
