#include <gtest/gtest.h>
#include <Shared/History/HistoryDriverCore.h>
#include <string>
#include <vector>

using namespace CoW;
using namespace CoW::History;

namespace {
struct Rec { uint64_t tick; std::string label; TimeBand band; };
struct FakeSink : IHistorySampleSink
{
    std::vector<Rec> samples; int resets = 0;
    void Sample(uint64_t t, const char* l, TimeBand b) override { samples.push_back({ t, l, b }); }
    void Reset() override { ++resets; }
};
}

TEST(HistoryDriverCore, ClockFlushDeferredToNextFrame)
{
    FakeSink s; HistoryDriverCore c(s, HistoryDriverCore::Mode::Clock);
    c.OnTick(7, TimeBand::Week);
    EXPECT_TRUE(s.samples.empty());
    c.OnFrameStart();
    ASSERT_EQ(s.samples.size(), 1u);
    EXPECT_EQ(s.samples[0].tick, 7u);
    EXPECT_EQ(s.samples[0].label, "Y1 W2");
    EXPECT_EQ(s.samples[0].band, TimeBand::Week);
    c.OnFrameStart();
    EXPECT_EQ(s.samples.size(), 1u);
    EXPECT_EQ(c.GetSampleCount(), 1u);
}
TEST(HistoryDriverCore, ClockIgnoresBandsBelowMinimum)
{
    FakeSink s; HistoryDriverCore c(s, HistoryDriverCore::Mode::Clock);
    c.OnTick(3, TimeBand::Day); c.OnFrameStart();
    EXPECT_TRUE(s.samples.empty());
}
TEST(HistoryDriverCore, ClockMinimumBandConfigurable)
{
    FakeSink s; HistoryDriverCore c(s, HistoryDriverCore::Mode::Clock); c.SetMinimumBand(TimeBand::Year);
    c.OnTick(7, TimeBand::Week); c.OnFrameStart();
    EXPECT_TRUE(s.samples.empty());
    c.OnTick(364, TimeBand::Year); c.OnFrameStart();
    ASSERT_EQ(s.samples.size(), 1u);
    EXPECT_EQ(s.samples[0].band, TimeBand::Year);
}
TEST(HistoryDriverCore, ClockTwoTicksBeforeFlushLaterWinsOneSample)
{
    FakeSink s; HistoryDriverCore c(s, HistoryDriverCore::Mode::Clock);
    c.OnTick(7, TimeBand::Week); c.OnTick(14, TimeBand::Week); c.OnFrameStart();
    ASSERT_EQ(s.samples.size(), 1u);
    EXPECT_EQ(s.samples[0].tick, 14u);
}
TEST(HistoryDriverCore, ClockIgnoresSteps)
{
    FakeSink s; HistoryDriverCore c(s, HistoryDriverCore::Mode::Clock);
    c.OnStepApplied(7); c.OnFrameStart();
    EXPECT_TRUE(s.samples.empty());
}
TEST(HistoryDriverCore, WorldStepSamplesImmediatelyFromStepDay)
{
    FakeSink s; HistoryDriverCore c(s, HistoryDriverCore::Mode::WorldStep);
    c.OnStepApplied(364);
    ASSERT_EQ(s.samples.size(), 1u);
    EXPECT_EQ(s.samples[0].tick, 364u);
    EXPECT_EQ(s.samples[0].label, "Y2 W1");
    EXPECT_EQ(s.samples[0].band, TimeBand::Year);
}
TEST(HistoryDriverCore, WorldStepIgnoresTicksAndFrameStart)
{
    FakeSink s; HistoryDriverCore c(s, HistoryDriverCore::Mode::WorldStep);
    c.OnTick(7, TimeBand::Week); c.OnFrameStart();
    EXPECT_TRUE(s.samples.empty());
}
TEST(HistoryDriverCore, WorldStepFiltersBelowMinimumBand)
{
    FakeSink s; HistoryDriverCore c(s, HistoryDriverCore::Mode::WorldStep);
    c.OnStepApplied(3);   // Day-band day: filtered by band >= minimum
    EXPECT_TRUE(s.samples.empty());
    c.SetMinimumBand(TimeBand::Day);
    c.OnStepApplied(3);
    EXPECT_EQ(s.samples.size(), 1u);
}
TEST(HistoryDriverCore, RetriedStepLabelsFromStepDayNotApplyKey)
{
    FakeSink s; HistoryDriverCore c(s, HistoryDriverCore::Mode::WorldStep);
    // The apply key (a later day) is never passed in: only the step day is used.
    c.OnStepApplied(14);
    EXPECT_EQ(s.samples[0].label, "Y1 W3");
    EXPECT_EQ(s.samples[0].tick, 14u);
}
TEST(HistoryDriverCore, ResetClearsPendingAndResetsSink)
{
    FakeSink s; HistoryDriverCore c(s, HistoryDriverCore::Mode::Clock);
    c.OnTick(7, TimeBand::Week);
    c.Reset();
    c.OnFrameStart();
    EXPECT_TRUE(s.samples.empty());
    EXPECT_EQ(s.resets, 1);
}
TEST(HistoryDriverCore, ClockDecadeBoundaryCoarserBand)
{
    FakeSink s; HistoryDriverCore c(s, HistoryDriverCore::Mode::Clock);
    c.OnTick(kDaysPerDecade, TimeBand::Decade); c.OnFrameStart();
    EXPECT_EQ(s.samples[0].band, TimeBand::Decade);
    EXPECT_EQ(s.samples[0].label, "Y11 W1");
}
TEST(HistoryDriverCore, TwentyYearRunOneSamplePerWeekBothModes)
{
    const uint64_t days = kDaysPerYear * 20;
    for (int mode = 0; mode < 2; ++mode)
    {
        FakeSink s; HistoryDriverCore c(s, mode == 0 ? HistoryDriverCore::Mode::Clock : HistoryDriverCore::Mode::WorldStep);
        for (uint64_t d = 0; d < days; ++d)
        {
            c.OnFrameStart();
            if (mode == 0) c.OnTick(d, ResolveBand(d));
            else if (d % kDaysPerWeek == 0) c.OnStepApplied(d);
        }
        c.OnFrameStart();
        EXPECT_EQ(s.samples.size(), 1040u) << "mode " << mode;
        for (size_t i = 1; i < s.samples.size(); ++i)
            EXPECT_GT(s.samples[i].tick, s.samples[i - 1].tick);
    }
}
