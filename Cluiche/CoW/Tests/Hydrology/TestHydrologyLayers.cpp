// A5 hydrology-debug Task 18: inundation overlay plan (AC 5, AC 6). Suite name contains "Overlay" for the
// *Hydrology*Overlay* filter.
#include <gtest/gtest.h>

#include <World/Hydrology/Debug/InundationOverlayPlan.h>

#include <set>
#include <vector>

namespace
{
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
