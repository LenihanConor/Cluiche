// TestInstanceBuffer.cpp - pure CPU part of the shared instance buffer helper (no GPU needed):
// submit validation, stride validation, draw plan and counters.

#include <gtest/gtest.h>
#include <DiaBgfx3D/InstanceBuffer.h>

using namespace Dia::Bgfx3D;

TEST(InstanceBuffer, MaxInstancesIs65536)
{
    EXPECT_EQ(65536u, kMaxInstances);
}

TEST(InstanceBuffer, NullDataWithCountIsRejected)
{
    EXPECT_EQ(InstanceSubmitResult::NullData, ValidateInstanceSubmit(nullptr, 1, kMaxInstances));
    EXPECT_EQ(InstanceSubmitResult::NullData, ValidateInstanceSubmit(nullptr, kMaxInstances, kMaxInstances));
}

TEST(InstanceBuffer, CountOverMaxIsRejected)
{
    char byte = 0;
    EXPECT_EQ(InstanceSubmitResult::TooMany, ValidateInstanceSubmit(&byte, kMaxInstances + 1, kMaxInstances));
    EXPECT_EQ(InstanceSubmitResult::TooMany, ValidateInstanceSubmit(&byte, 0xFFFFFFFFu, kMaxInstances));
}

TEST(InstanceBuffer, ExactlyMaxIsAccepted)
{
    char byte = 0;
    EXPECT_EQ(InstanceSubmitResult::Ok, ValidateInstanceSubmit(&byte, kMaxInstances, kMaxInstances));
    EXPECT_EQ(InstanceSubmitResult::Ok, ValidateInstanceSubmit(&byte, 1, kMaxInstances));
}

TEST(InstanceBuffer, ZeroCountIsAValidNoOp)
{
    char byte = 0;
    EXPECT_EQ(InstanceSubmitResult::Empty, ValidateInstanceSubmit(nullptr, 0, kMaxInstances));
    EXPECT_EQ(InstanceSubmitResult::Empty, ValidateInstanceSubmit(&byte, 0, kMaxInstances));
    EXPECT_TRUE(IsAcceptedSubmit(InstanceSubmitResult::Empty));
    EXPECT_TRUE(IsAcceptedSubmit(InstanceSubmitResult::Ok));
    EXPECT_FALSE(IsAcceptedSubmit(InstanceSubmitResult::NullData));
    EXPECT_FALSE(IsAcceptedSubmit(InstanceSubmitResult::TooMany));
}

TEST(InstanceBuffer, CustomMaxIsHonoured)
{
    char byte = 0;
    EXPECT_EQ(InstanceSubmitResult::Ok, ValidateInstanceSubmit(&byte, 10, 10));
    EXPECT_EQ(InstanceSubmitResult::TooMany, ValidateInstanceSubmit(&byte, 11, 10));
}

TEST(InstanceBuffer, StrideMustBeNonZeroMultipleOf16)
{
    EXPECT_TRUE(IsValidInstanceStride(16));
    EXPECT_TRUE(IsValidInstanceStride(32));
    EXPECT_TRUE(IsValidInstanceStride(48));
    EXPECT_FALSE(IsValidInstanceStride(0));
    EXPECT_FALSE(IsValidInstanceStride(36)); // bgfx requires a multiple of 16
    EXPECT_FALSE(IsValidInstanceStride(8));
    EXPECT_FALSE(IsValidInstanceStride(65536)); // does not fit bgfx's uint16 stride
}

TEST(InstanceBuffer, DrawPlanEmptyIsZeroDraws)
{
    const InstanceDrawPlan plan = BuildInstanceDrawPlan(0, 0);
    EXPECT_FALSE(plan.drawStatic);
    EXPECT_FALSE(plan.drawDynamic);
    EXPECT_EQ(0u, plan.DrawCalls());
    EXPECT_EQ(0u, plan.InstanceCount());
}

TEST(InstanceBuffer, DrawPlanOneSetIsOneDraw)
{
    const InstanceDrawPlan s = BuildInstanceDrawPlan(kMaxInstances, 0);
    EXPECT_TRUE(s.drawStatic);
    EXPECT_FALSE(s.drawDynamic);
    EXPECT_EQ(1u, s.DrawCalls());

    const InstanceDrawPlan d = BuildInstanceDrawPlan(0, kMaxInstances);
    EXPECT_FALSE(d.drawStatic);
    EXPECT_TRUE(d.drawDynamic);
    EXPECT_EQ(1u, d.DrawCalls());
}

TEST(InstanceBuffer, DrawPlanBothSetsIsTwoDrawsHoweverLarge)
{
    const InstanceDrawPlan small = BuildInstanceDrawPlan(1, 1);
    EXPECT_EQ(2u, small.DrawCalls());

    const InstanceDrawPlan huge = BuildInstanceDrawPlan(kMaxInstances, kMaxInstances);
    EXPECT_EQ(2u, huge.DrawCalls());
    EXPECT_EQ(2u * kMaxInstances, huge.InstanceCount());
    EXPECT_EQ(kMaxInstances, huge.staticCount);
    EXPECT_EQ(kMaxInstances, huge.dynamicCount);
}

TEST(InstanceBuffer, CountersAccumulateAndReset)
{
    DrawCounters c;
    EXPECT_EQ(0u, c.instancesDrawn);
    EXPECT_EQ(0u, c.drawCalls);

    c.Add(BuildInstanceDrawPlan(100, 50));
    c.Add(BuildInstanceDrawPlan(0, 7));
    EXPECT_EQ(157u, c.instancesDrawn);
    EXPECT_EQ(3u, c.drawCalls);

    c.Reset();
    EXPECT_EQ(0u, c.instancesDrawn);
    EXPECT_EQ(0u, c.drawCalls);
}

TEST(InstanceBuffer, DefaultConstructedHasNoSets)
{
    InstanceBuffer b;
    EXPECT_FALSE(b.IsInitialised());
    EXPECT_EQ(0u, b.StaticCount());
    EXPECT_EQ(0u, b.DynamicCount());
}

TEST(InstanceBuffer, InitRejectsBadStride)
{
    InstanceBuffer b;
    EXPECT_FALSE(b.Init(36));
    EXPECT_FALSE(b.IsInitialised());
    EXPECT_FALSE(b.Init(0));
    EXPECT_FALSE(b.IsInitialised());
}

TEST(InstanceBuffer, RejectedSubmitsNeedNoGpuAndKeepState)
{
    InstanceBuffer b;
    ASSERT_TRUE(b.Init(32));
    char byte = 0;
    EXPECT_FALSE(b.SetStatic(nullptr, 5));
    EXPECT_FALSE(b.SetStatic(&byte, kMaxInstances + 1));
    EXPECT_EQ(0u, b.StaticCount());
    EXPECT_FALSE(b.AcquireDynamic(nullptr, 5));
    EXPECT_FALSE(b.AcquireDynamic(&byte, kMaxInstances + 1));
    EXPECT_EQ(0u, b.DynamicCount());
    b.Shutdown();
    EXPECT_FALSE(b.IsInitialised());
}
