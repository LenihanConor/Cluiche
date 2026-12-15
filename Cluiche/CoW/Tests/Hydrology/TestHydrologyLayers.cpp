// A5 hydrology-debug Task 18: inundation overlay plan (AC 5, AC 6). Suite name contains "Overlay" for the
// *Hydrology*Overlay* filter.
#include <gtest/gtest.h>

#include <World/Hydrology/Debug/BasinFullnessOverlayPlan.h>
#include <World/Hydrology/Debug/FlowArrowsOverlayPlan.h>
#include <World/Hydrology/Debug/InundationOverlayPlan.h>

#include <World/Hydrology/Debug/HydroEventConfig.h>
#include <Shared/WorldSimNames.h>

#include <DiaValueSchema/ValueSchemaLoader.h>
#include <DiaValueSchema/ValueSchemaRegistry.h>
#include <DiaValueSchema/ValueSchemaService.h>
#include <DraoiHexWorld/IHexWorldFieldOffer.h>
#include <DraoiHexWorldView/HexWorldViewConfig.h>
#include <DraoiHexWorldHydrology/HydrologyTypes.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestGrids.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestParams.h>

#include <cmath>
#include <memory>
#include <sstream>
#include <string>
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


// ---- A5 hydrology-debug Task 19: the shipped sidecar + view config (AC 1 data half, 4, 17, 33 config half, 34, 40) ----
namespace
{
using Dia::Core::StringCRC;

std::string ReadShippedHydro(const char* relative)
{
    const std::string path = Draoi::HexWorld::Testing::Detail::FindUpwards(relative, false);
    EXPECT_FALSE(path.empty()) << relative;
    return Draoi::HexWorld::Testing::Detail::ReadFileText(path);
}

Json::Value ParseHydro(const std::string& text)
{
    Json::Value v;
    Json::CharReaderBuilder b;
    std::string errs;
    std::istringstream in(text);
    EXPECT_TRUE(Json::parseFromStream(b, in, &v, &errs)) << errs;
    return v;
}

const char* const kHydroLayersPath = "Cluiche/Assets/CoW/Global/Hydrology/hydrology_layers.schema.json";
const char* const kHydroViewPath = "Cluiche/Assets/CoW/Global/Hydrology/hydrology_view.json";
const char* const kEightFields[8] = { "soil_moisture", "ground_water", "surface_water", "river_flow", "ice", "glacier", "flooded", "passability" };

struct HydroSchemaFixture
{
    HydroSchemaFixture() : service(nullptr)
    {
        const std::string text = ReadShippedHydro(kHydroLayersPath);
        Dia::ValueSchema::LoadResult r = Dia::ValueSchema::ValueSchemaLoader::LoadFromText(text.c_str(), "hydrology_layers.schema.json");
        EXPECT_TRUE(r.mOk);
        for (unsigned i = 0; i < r.mEntries.Size(); ++i)
        {
            EXPECT_EQ(Dia::ValueSchema::RegisterResult::Ok, registry.Register(r.mEntries[i]));
        }
        registry.Publish();
        service = std::make_unique<Dia::ValueSchema::ValueSchemaService>(registry);
    }
    const Dia::ValueSchema::ValueInfo* Field(const char* field) const
    {
        return service->Find(StringCRC(CoW::World::LayerSchemaKey(CoW::World::kHydro, field).c_str()));
    }
    Dia::ValueSchema::ValueSchemaRegistry registry;
    std::unique_ptr<Dia::ValueSchema::ValueSchemaService> service;
};

// An offer exposing a chosen list of ids (the real one is task 20).
class IdListOffer : public Draoi::HexWorld::IHexWorldFieldOffer
{
public:
    explicit IdListOffer(std::vector<std::string> ids) : mIds(std::move(ids)) {}
    Draoi::HexWorld::GridDimensions Dimensions() const override { return { 4, 3 }; }
    uint64_t Revision() const override { return 1; }
    Draoi::HexWorld::Availability GetAvailability() const override { return { true, "" }; }
    uint32_t OfferCount() const override { return static_cast<uint32_t>(mIds.size()); }
    Draoi::HexWorld::FieldOffer OfferAt(uint32_t i) const override
    {
        return { mIds[i].c_str(), "Hydrology", Draoi::HexWorld::FieldKind::Continuous, 0, &Read, &Version, nullptr };
    }
private:
    static void Read(void*, float* out, uint32_t n) { for (uint32_t i = 0; i < n; ++i) { out[i] = 0.0f; } }
    static uint64_t Version(void*) { return 1; }
    std::vector<std::string> mIds;
};

std::vector<std::string> AllIds()
{
    std::vector<std::string> ids;
    for (const char* f : kEightFields) { ids.push_back(CoW::World::LayerId(CoW::World::kHydro, f).c_str()); }
    return ids;
}

Draoi::HexWorld::HexWorldViewConfigResult LoadView(const std::vector<std::string>& offered, const Dia::ValueSchema::ValueSchemaService* schema)
{
    IdListOffer offer(offered);
    const Draoi::HexWorld::HexWorldOfferSource sources[1] = { { &offer, "Hydrology" } };
    return Draoi::HexWorld::HexWorldViewConfig::LoadFromJson(ParseHydro(ReadShippedHydro(kHydroViewPath)), "hydrology_view.json",
        sources, 1, schema, Draoi::HexWorld::HexWorldViewConfig::DefaultReservedKeys());
}
}

TEST(HydrologyLayerSidecar, EightFieldLayersWithLabelRangeAndSchemaKey)
{
    HydroSchemaFixture schema;
    const struct { const char* name; double mx; } ranges[7] = {
        { "soil_moisture", 1.0 }, { "ground_water", 2.0 }, { "surface_water", 1.0 }, { "river_flow", 20.0 },
        { "ice", 1.0 }, { "glacier", 10.0 }, { "flooded", 1.0 } };
    for (const auto& r : ranges)
    {
        const Dia::ValueSchema::ValueInfo* info = schema.Field(r.name);
        ASSERT_NE(nullptr, info) << r.name;
        EXPECT_EQ(Dia::ValueSchema::ValueKind::Field, info->mKind) << r.name;
        EXPECT_EQ(std::string("cow.hydro.layers"), std::string(info->mFor.AsCStr())) << r.name;
        EXPECT_GT(info->mLabel.Length(), 0u) << r.name;
        EXPECT_GT(info->mDescription.Length(), 0u) << r.name;
        ASSERT_TRUE(info->mHasMin && info->mHasMax) << r.name;
        EXPECT_DOUBLE_EQ(0.0, info->mMin) << r.name;
        EXPECT_DOUBLE_EQ(r.mx, info->mMax) << r.name;
    }
    const Dia::ValueSchema::ValueInfo* pass = schema.Field("passability");
    ASSERT_NE(nullptr, pass);
    EXPECT_GT(pass->mLabel.Length(), 0u);
    EXPECT_EQ(Dia::ValueSchema::ValueType::Enum, pass->mType);
}

TEST(HydrologyLayerSidecar, DisplayRangesStayInsideTheSaveGuards)
{
    HydroSchemaFixture layers;
    const std::string text = ReadShippedHydro("Cluiche/Assets/CoW/Global/Hydrology/hydro_state.schema.json");
    const Json::Value state = ParseHydro(text);
    for (const char* f : { "soil_moisture", "ground_water", "surface_water", "river_flow", "ice", "glacier" })
    {
        const Dia::ValueSchema::ValueInfo* info = layers.Field(f);
        ASSERT_NE(nullptr, info) << f;
        bool found = false;
        for (const Json::Value& e : state["entries"])
        {
            if (e["key"].asString() != f) { continue; }
            found = true;
            EXPECT_GE(info->mMin, e["min"].asDouble()) << f;
            EXPECT_LE(info->mMax, e["max"].asDouble()) << f;
        }
        EXPECT_TRUE(found) << f;
    }
}

TEST(HydrologyLayerSidecar, PassabilityEnumFollowsThePassabilityEnumWithFiveSwatches)
{
    using Draoi::HexWorld::Hydrology::Passability;
    HydroSchemaFixture schema;
    const Dia::ValueSchema::ValueInfo* pass = schema.Field("passability");
    ASSERT_NE(nullptr, pass);
    ASSERT_EQ(5u, pass->mEnumValues.Size());
    const char* ids[5] = { "dry", "wet", "fordable", "deep", "frozen" };
    const char* colours[5] = { "grey", "tan", "yellow", "navy", "white" };
    // The sidecar's value order is the enum's order: index == the value the layer reads.
    EXPECT_EQ(0u, static_cast<unsigned>(Passability::Dry));
    EXPECT_EQ(1u, static_cast<unsigned>(Passability::Wet));
    EXPECT_EQ(2u, static_cast<unsigned>(Passability::Fordable));
    EXPECT_EQ(3u, static_cast<unsigned>(Passability::Deep));
    EXPECT_EQ(4u, static_cast<unsigned>(Passability::Frozen));
    const Json::Value raw = ParseHydro(ReadShippedHydro(kHydroLayersPath));
    for (unsigned i = 0; i < 5; ++i)
    {
        EXPECT_EQ(std::string(ids[i]), std::string(pass->mEnumValues[i].mId.AsCStr())) << i;
        EXPECT_TRUE(pass->mEnumValues[i].mHasColour) << i;
        EXPECT_GT(pass->mEnumValues[i].mLabel.Length(), 0u) << i;
        EXPECT_GT(pass->mEnumValues[i].mDescription.Length(), 0u) << i;
    }
    // Swatch intent (grey, tan, yellow, navy, white) is recorded in the value descriptions' colours: all distinct.
    for (unsigned i = 0; i < 5; ++i)
    {
        for (unsigned j = i + 1; j < 5; ++j)
        {
            EXPECT_NE(std::string(pass->mEnumValues[i].mColour.AsCStr()), std::string(pass->mEnumValues[j].mColour.AsCStr())) << colours[i] << "/" << colours[j];
        }
    }
}

TEST(HydrologyLayerSidecar, FiveEventEntriesCarryTheDetectorPayloadNames)
{
    HydroSchemaFixture schema;
    const struct { const char* key; std::vector<const char*> payload; } events[5] = {
        { "hydro.flood_start", { "id", "size", "anchor", "peakRatio" } },
        { "hydro.flood_end", { "id", "weeks", "peakSize" } },
        { "hydro.river_dry", { "id", "size", "anchor", "region" } },
        { "hydro.lake_record", { "basin", "level", "kind", "previous" } },
        { "hydro.freeze_up", { "riverFraction", "week" } } };
    for (const auto& e : events)
    {
        const Dia::ValueSchema::ValueInfo* info = schema.service->FindEvent(StringCRC(e.key));
        ASSERT_NE(nullptr, info) << e.key;
        EXPECT_EQ(Dia::ValueSchema::ValueKind::Event, info->mKind) << e.key;
        EXPECT_GT(info->mLabel.Length(), 0u) << e.key;
        ASSERT_EQ(e.payload.size(), info->mPayload.Size()) << e.key;
        for (unsigned i = 0; i < e.payload.size(); ++i)
        {
            EXPECT_EQ(std::string(e.payload[i]), std::string(info->mPayload[i].mName.AsCStr())) << e.key << " field " << i;
            EXPECT_GT(info->mPayload[i].mDescription.Length(), 0u) << e.key << " field " << i;
        }
    }
}

TEST(HydrologyLayerSidecar, ViewConfigLoadsWithNoIssueAndKeysMatchTheSchemaKeys)
{
    HydroSchemaFixture schema;
    const Draoi::HexWorld::HexWorldViewConfigResult cfg = LoadView(AllIds(), schema.service.get());
    EXPECT_TRUE(cfg.loaded);
    EXPECT_TRUE(cfg.diagnostics.empty());
    ASSERT_EQ(8u, cfg.layers.size());
    for (const char* f : kEightFields)
    {
        const std::string id = CoW::World::LayerId(CoW::World::kHydro, f).c_str();
        const Draoi::HexWorld::HexWorldViewLayer* l = cfg.FindLayer(id.c_str());
        ASSERT_NE(nullptr, l) << id;
        EXPECT_EQ(std::string(CoW::World::LayerSchemaKey(CoW::World::kHydro, f).c_str()), l->schemaKey) << id;
        EXPECT_TRUE(l->fromSidecar) << id;
        EXPECT_FALSE(l->label.empty()) << id;
    }
    EXPECT_TRUE(cfg.tweakables.transitionMs.present);
    EXPECT_TRUE(cfg.tweakables.shadeStrength.present);
    EXPECT_TRUE(cfg.tweakables.overlayAlpha.present);
}

TEST(HydrologyLayerSidecar, HotkeysAreTheSpecTableAndNeverClash)
{
    HydroSchemaFixture schema;
    const Draoi::HexWorld::HexWorldViewConfigResult cfg = LoadView(AllIds(), schema.service.get());
    const struct { const char* field; const char* key; } want[8] = {
        { "river_flow", "f" }, { "surface_water", "u" }, { "soil_moisture", "o" }, { "ground_water", "g" },
        { "ice", "i" }, { "flooded", "n" }, { "glacier", "" }, { "passability", "" } };
    for (const auto& w : want)
    {
        const std::string id = CoW::World::LayerId(CoW::World::kHydro, w.field).c_str();
        const Draoi::HexWorld::HexWorldViewLayer* l = cfg.FindLayer(id.c_str());
        ASSERT_NE(nullptr, l) << id;
        EXPECT_EQ(std::string(w.key), l->hotkey) << id;
    }

    std::vector<std::string> keys;
    for (const Draoi::HexWorld::HexWorldViewLayer& l : cfg.layers) { if (!l.hotkey.empty()) { keys.push_back(l.hotkey); } }
    const Json::Value overlay = ParseHydro(ReadShippedHydro(kHydroViewPath))["hydro_overlay"];
    EXPECT_EQ("b", overlay["basin_fullness"]["hotkey"].asString());
    EXPECT_EQ("v", overlay["flow_arrows"]["hotkey"].asString());
    for (const char* block : { "inundation", "basin_fullness", "flow_arrows" })
    {
        if (overlay[block]["hotkey"].isString()) { keys.push_back(overlay[block]["hotkey"].asString()); }
    }
    EXPECT_EQ(8u, keys.size());   // six layer keys + two overlay keys

    std::vector<std::string> taken = Draoi::HexWorld::HexWorldViewConfig::DefaultReservedKeys();
    for (const char* weather : { "m", "t", "p", "r", "c", "k" }) { taken.push_back(weather); }
    for (size_t i = 0; i < keys.size(); ++i)
    {
        for (const std::string& t : taken) { EXPECT_NE(t, keys[i]) << "clashes with a reserved or Weather key"; }
        for (size_t j = i + 1; j < keys.size(); ++j) { EXPECT_NE(keys[i], keys[j]); }
    }
}

TEST(HydrologyLayerSidecar, OverlayBlocksPassValidationWithLiveTweakableRanges)
{
    const Json::Value view = ParseHydro(ReadShippedHydro(kHydroViewPath));
    CoW::Hydrology::HydroOverlayConfig out;
    CoW::Hydrology::HydroConfigError err;
    EXPECT_TRUE(CoW::Hydrology::ValidateHydroOverlayConfig(view["hydro_overlay"], out, err)) << err.key.AsCStr() << ": " << err.message.AsCStr();
    EXPECT_FALSE(err.IsSet());
    ASSERT_TRUE(view["hydro_overlay"].isObject());
    // Every tunable carries a live range, and the shipped value sits inside it.
    const struct { const char* block; const char* key; double value; } tunables[] = {
        { "inundation", "max_primitives", out.inundation.maxPrimitives },
        { "basin_fullness", "max_primitives", out.basinFullness.maxPrimitives },
        { "flow_arrows", "max_primitives", out.flowArrows.maxPrimitives },
        { "flow_arrows", "scale", out.flowArrows.scale },
        { "flow_arrows", "threshold", out.flowArrows.threshold } };
    for (const auto& t : tunables)
    {
        ASSERT_TRUE(view["hydro_overlay"][t.block].isObject()) << t.block;
        const Json::Value& r = view["hydro_overlay"][t.block]["ranges"][t.key];
        ASSERT_TRUE(r.isObject()) << t.block << "." << t.key;
        EXPECT_LE(r["min"].asDouble(), t.value) << t.block << "." << t.key;
        EXPECT_GE(r["max"].asDouble(), t.value) << t.block << "." << t.key;
        EXPECT_LT(r["min"].asDouble(), r["max"].asDouble()) << t.block << "." << t.key;
    }
    EXPECT_LE(out.inundation.maxPrimitives, CoW::Hydrology::HydroOverlayConfig::kMaxPrimitivesCeiling);
    EXPECT_GT(out.flowArrows.scale, 0.0f);
    EXPECT_GE(out.flowArrows.threshold, 0.0f);
}

TEST(HydrologyLayerSidecar, OfferedButUnlistedFieldIsNotRegisteredAndListedButUnofferedErrorsOnce)   // AC 33 config half
{
    HydroSchemaFixture schema;
    std::vector<std::string> offered = AllIds();
    offered.push_back("hydro.open_water");   // offered, not in the config
    for (auto it = offered.begin(); it != offered.end(); ++it)
    {
        if (*it == "hydro.ice") { offered.erase(it); break; }   // in the config, not offered
    }
    const Draoi::HexWorld::HexWorldViewConfigResult cfg = LoadView(offered, schema.service.get());
    EXPECT_EQ(nullptr, cfg.FindLayer("hydro.open_water"));
    EXPECT_EQ(nullptr, cfg.FindLayer("hydro.ice"));
    EXPECT_EQ(7u, cfg.layers.size());
    EXPECT_EQ(1u, cfg.Count(Draoi::HexWorld::ViewConfigIssue::UnknownOfferId));
    EXPECT_EQ(1u, cfg.ErrorCount());
    ASSERT_EQ(1u, cfg.diagnostics.size());
    EXPECT_TRUE(cfg.diagnostics[0].isError);
    EXPECT_NE(std::string::npos, cfg.diagnostics[0].message.find("hydro.ice"));
}
