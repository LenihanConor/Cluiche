// SimRunner runner core: PerformanceBlock labelling and statistics (AC 13, runner-independent part).
#include <gtest/gtest.h>

#include <DraoiHexWorldSimRunner/PerformanceBlock.h>

using namespace Draoi::HexWorld::SimRunner;

namespace
{
    PerfBudget Budget(double wall, double step)
    {
        PerfBudget b;
        b.wallMsLimit = wall;
        b.stepCpuMsLimit = step;
        return b;
    }
}

TEST(SimRunnerPerformance, DebugBuildIsAlwaysNotMeasured)
{
    EXPECT_EQ(LabelPerformance(Budget(1.0, 1.0), 1000.0, 1000.0, true), PerformanceLabel::NotMeasured);
}

TEST(SimRunnerPerformance, AbsentBudgetIsNotMeasured)
{
    EXPECT_EQ(LabelPerformance(Budget(0.0, 0.0), 5.0, 5.0, false), PerformanceLabel::NotMeasured);
    EXPECT_EQ(LabelPerformance(PerfBudget(), 5.0, 5.0, false), PerformanceLabel::NotMeasured);
}

TEST(SimRunnerPerformance, WithinAndOverOnEachLimit)
{
    EXPECT_EQ(LabelPerformance(Budget(100.0, 10.0), 100.0, 10.0, false), PerformanceLabel::Within);   // at the limit is within
    EXPECT_EQ(LabelPerformance(Budget(100.0, 10.0), 100.1, 5.0, false), PerformanceLabel::Over);
    EXPECT_EQ(LabelPerformance(Budget(100.0, 10.0), 50.0, 10.1, false), PerformanceLabel::Over);
}

TEST(SimRunnerPerformance, OnlyTheLimitThatIsSetApplies)
{
    EXPECT_EQ(LabelPerformance(Budget(100.0, 0.0), 50.0, 9999.0, false), PerformanceLabel::Within);
    EXPECT_EQ(LabelPerformance(Budget(0.0, 10.0), 9999.0, 5.0, false), PerformanceLabel::Within);
    EXPECT_EQ(LabelPerformance(Budget(0.0, 10.0), 0.0, 11.0, false), PerformanceLabel::Over);
}

TEST(SimRunnerPerformance, PercentileIsNearestRank)
{
    const double s[] = {5, 1, 4, 2, 3, 10, 9, 8, 7, 6, 20, 19, 18, 17, 16, 15, 14, 13, 12, 11};   // 1..20 shuffled
    EXPECT_DOUBLE_EQ(Percentile(s, 20, 0.95), 19.0);
    EXPECT_DOUBLE_EQ(Percentile(s, 20, 1.0), 20.0);
    EXPECT_DOUBLE_EQ(Percentile(s, 20, 0.0), 1.0);
    EXPECT_DOUBLE_EQ(Percentile(s, 1, 0.95), 5.0);
    EXPECT_DOUBLE_EQ(Percentile(nullptr, 0, 0.95), 0.0);
}

TEST(SimRunnerPerformance, ComputeFillsMaxMeanP95WallAndRanges)
{
    const double steps[] = {1.0, 2.0, 3.0, 4.0};
    const RunPerformance p = ComputeRunPerformance(10.0, 30.0, steps, 4, 7, ExecutorKind::ReverseOrder7, Budget(100.0, 5.0), false);
    EXPECT_DOUBLE_EQ(p.maxStepCpuMs, 4.0);
    EXPECT_DOUBLE_EQ(p.meanStepCpuMs, 2.5);
    EXPECT_DOUBLE_EQ(p.p95StepCpuMs, 4.0);
    EXPECT_DOUBLE_EQ(p.spinUpWallMs, 10.0);
    EXPECT_DOUBLE_EQ(p.steppingWallMs, 30.0);
    EXPECT_EQ(p.rangeCount, 7u);
    EXPECT_EQ(p.executor, ExecutorKind::ReverseOrder7);
    EXPECT_EQ(p.label, PerformanceLabel::Within);
}

TEST(SimRunnerPerformance, ComputeWithNoSamplesIsZeroNotNaN)
{
    const RunPerformance p = ComputeRunPerformance(0.0, 0.0, nullptr, 0, 0, ExecutorKind::Capped, PerfBudget(), false);
    EXPECT_DOUBLE_EQ(p.maxStepCpuMs, 0.0);
    EXPECT_DOUBLE_EQ(p.meanStepCpuMs, 0.0);
    EXPECT_DOUBLE_EQ(p.p95StepCpuMs, 0.0);
    EXPECT_EQ(p.label, PerformanceLabel::NotMeasured);
}

TEST(SimRunnerPerformance, WallBudgetCountsSpinUpAndStepping)
{
    const double steps[] = {1.0};
    const RunPerformance p = ComputeRunPerformance(60.0, 50.0, steps, 1, 4, ExecutorKind::Capped, Budget(100.0, 0.0), false);
    EXPECT_EQ(p.label, PerformanceLabel::Over);
}

TEST(SimRunnerPerformance, CombineLabelsPrefersOverThenWithin)
{
    EXPECT_EQ(CombineLabels(PerformanceLabel::NotMeasured, PerformanceLabel::NotMeasured), PerformanceLabel::NotMeasured);
    EXPECT_EQ(CombineLabels(PerformanceLabel::NotMeasured, PerformanceLabel::Within), PerformanceLabel::Within);
    EXPECT_EQ(CombineLabels(PerformanceLabel::Within, PerformanceLabel::Over), PerformanceLabel::Over);
    EXPECT_EQ(CombineLabels(PerformanceLabel::Over, PerformanceLabel::NotMeasured), PerformanceLabel::Over);
}

TEST(SimRunnerPerformance, IsDebugBuildMatchesTheTestBuild)
{
#if defined(DIA_DEBUG) || defined(_DEBUG)
    EXPECT_TRUE(IsDebugBuild());
#else
    EXPECT_FALSE(IsDebugBuild());
#endif
}
