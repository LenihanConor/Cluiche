// HistoryDriverModule integration: the real module and a real CellHistoryRecorder over a scripted 20 simulated years
// (20 * 364 days of SimulationTick on a real bus), in clock mode and in world-step mode, at several speeds.
// Spec: fullworldtestbed/stage-and-run-mode.md AC 8 (exactly one sample per world step, none missed or duplicated).
#include <gtest/gtest.h>

#include <Modules/History/HistoryDriverModule.h>   // first: pulls WorldGenerationModule.h before windows.h
#include "../WorldStep/WorldStepTestRig.h"
#include <DiaCellHistory/CellHistoryRecorder.h>
#include <DiaCellHistory/Testing/StubGrid.h>
#include <DiaCellLayers/CellLayerRegistry.h>
#include <DiaMessageBus/Bus.h>

#include <cstdio>
#include <memory>
#include <string>
#include <vector>

using namespace CoW;
using namespace CoW::History;
using Dia::CellHistory::CellHistoryRecorder;
using Dia::CellHistory::HistoryConfig;
using Dia::Core::StringCRC;

namespace
{
    constexpr uint64_t kYears = 20;
    constexpr uint64_t kTotalDays = kYears * kDaysPerYear;   // days 0 .. 7279

    // A real recorder with the band names the driver maps to (Week .. Century, in TimeBand order minus Day).
    struct RecorderRig
    {
        Dia::CellHistory::Testing::StubGrid grid{ 4, 3 };
        Dia::CellLayers::CellLayerRegistry registry;
        HistoryConfig cfg;
        std::unique_ptr<CellHistoryRecorder> rec;

        explicit RecorderRig(bool weekOnly = false)
        {
            grid.AddCategoryLayer("biome");
            Dia::CellLayers::CellLayerDesc d;
            grid.Describe(0, d);
            d.schemaKey = StringCRC("cells/biome");
            registry.Register(d);
            if (weekOnly) { cfg.mBands[0] = "Week"; cfg.mBandCount = 1; }
            else
            {
                cfg.mBands[0] = "Week"; cfg.mBands[1] = "Season"; cfg.mBands[2] = "Year";
                cfg.mBands[3] = "Decade"; cfg.mBands[4] = "Century"; cfg.mBandCount = 5;
            }
            rec = std::make_unique<CellHistoryRecorder>(registry, nullptr, cfg, 77);
        }
    };

    class DriverProbe : public HistoryDriverModule
    {
    public:
        explicit DriverProbe(const StringCRC& id) : HistoryDriverModule(id) {}
        Dia::ApplicationFlow::StartResult CallStart() { return DoStart(); }
        Dia::ApplicationFlow::StopResult CallStop() { return DoStop(); }
        void CallUpdate() { Dia::SimTime::SimTimeContext ctx{ Dia::Core::TimeAbsolute::Zero(), Dia::Core::TimeRelative::Zero(), 0, 1.0f, false }; DoUpdate(ctx); }
    };

    // The expected label and recorder band index, computed independently of the production code.
    std::string ExpectedLabel(uint64_t day)
    {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "Y%llu W%llu", static_cast<unsigned long long>(day / 364 + 1),
                      static_cast<unsigned long long>((day % 364) / 7 + 1));
        return buf;
    }
    int ExpectedRecorderBand(uint64_t day)   // Week 0, Season 1, Year 2, Decade 3, Century 4
    {
        if (day % 36400 == 0) return 4;
        if (day % 3640 == 0) return 3;
        if (day % 364 == 0) return 2;
        if (day % 91 == 0) return 1;
        return 0;
    }

    struct Env
    {
        RecorderRig r;
        Dia::MessageBus::Bus bus;
        DriverProbe m{ StringCRC("HistoryDriverModule") };
        uint64_t ticksPublished = 0;

        explicit Env(WorldStepModule* worldStep = nullptr, bool weekOnly = false) : r(weekOnly)
        {
            bus.Initialize();
            bus.RegisterType<SimulationTick, 16>();
            bus.RegisterType<WorldGenerationComplete, 4>();
            HistoryDriverModule::TestHosts hosts;
            hosts.bus = &bus; hosts.recorder = r.rec.get(); hosts.worldStep = worldStep;
            m.UseTestHosts(hosts);
            EXPECT_EQ(Dia::ApplicationFlow::StartResult::kReady, m.CallStart());
        }
        ~Env() { m.CallStop(); }

        void PublishTick(uint64_t day)
        {
            SimulationTick t; t.day = day; t.band = ResolveBand(day);
            EXPECT_TRUE(bus.Broadcast(t));
            bus.Update();
            ++ticksPublished;
        }
    };

    // The days (== sample ticks) the recorder holds, in order, with label and band checked against the independent arithmetic.
    std::vector<uint64_t> CollectAndCheckSamples(const CellHistoryRecorder& rec)
    {
        std::vector<uint64_t> ticks;
        EXPECT_EQ(0u, rec.HeaderFirst()) << "a header was evicted; the run is longer than the retention window";
        for (uint32_t i = 0; i < rec.SampleCount(); ++i)
        {
            const Dia::CellHistory::SampleHeader& h = rec.Header(i);
            ticks.push_back(h.mTick);
            EXPECT_STREQ(ExpectedLabel(h.mTick).c_str(), h.mLabel.AsCStr()) << "sample " << i;
            EXPECT_EQ(ExpectedRecorderBand(h.mTick), h.mBand) << "sample " << i << " day " << h.mTick;
        }
        return ticks;
    }

    // One sim frame in production order: this module updates first (flushing the previous frame's request), then the
    // game speed controller publishes its ticks (days of this frame), then the bus delivers.
    void RunClockMode(Env& e, uint64_t daysPerFrame)
    {
        uint64_t day = 0;
        while (day < kTotalDays)
        {
            e.m.CallUpdate();
            for (uint64_t i = 0; i < daysPerFrame && day < kTotalDays; ++i, ++day)
                e.PublishTick(day);
        }
        e.m.CallUpdate();   // the flush of the last frame
    }

    std::vector<uint64_t> EveryWeek()
    {
        std::vector<uint64_t> v;
        for (uint64_t d = 0; d < kTotalDays; d += kDaysPerWeek) v.push_back(d);
        return v;
    }

    void ExpectClockModeOneSamplePerWeek(uint64_t daysPerFrame)
    {
        Env e;
        ASSERT_EQ(HistoryDriverCore::Mode::Clock, e.m.GetMode());
        RunClockMode(e, daysPerFrame);

        EXPECT_EQ(kTotalDays, e.ticksPublished);                // every day published
        EXPECT_EQ(1040u, e.r.rec->SampleCount());               // 20 years * 52 weeks
        EXPECT_EQ(1040u, e.m.GetCore().GetSampleCount());       // the core and the recorder agree
        EXPECT_EQ(0u, e.m.GetSink().DroppedNoRecorder());
        EXPECT_EQ(0u, e.m.GetSink().SkippedBand());
        EXPECT_EQ(EveryWeek(), CollectAndCheckSamples(*e.r.rec));   // in order, none missed, none duplicated

        // Boundary labels and bands.
        EXPECT_STREQ("Y1 W1", e.r.rec->Header(0).mLabel.AsCStr());       // day 0 (also a century boundary)
        EXPECT_EQ(4, e.r.rec->Header(0).mBand);
        EXPECT_EQ(364u, e.r.rec->Header(52).mTick);
        EXPECT_STREQ("Y2 W1", e.r.rec->Header(52).mLabel.AsCStr());      // day 364
        EXPECT_EQ(2, e.r.rec->Header(52).mBand);                         // Year
        EXPECT_EQ(3640u, e.r.rec->Header(520).mTick);
        EXPECT_STREQ("Y11 W1", e.r.rec->Header(520).mLabel.AsCStr());    // the decade boundary
        EXPECT_EQ(3, e.r.rec->Header(520).mBand);                        // Decade
        EXPECT_EQ(91u, e.r.rec->Header(13).mTick);
        EXPECT_STREQ("Y1 W14", e.r.rec->Header(13).mLabel.AsCStr());
        EXPECT_EQ(1, e.r.rec->Header(13).mBand);                         // Season
        EXPECT_STREQ("Y20 W52", e.r.rec->Header(1039).mLabel.AsCStr());  // the last week of year 20
    }

    // World-step mode: only applied steps sample. One step per week; the script includes a retried week (applied with a
    // much later apply key) and an out-of-order apply key. Returns the number of steps applied.
    uint64_t RunWorldStepMode(Env& e, uint64_t daysPerFrame)
    {
        uint64_t applied = 0;
        uint64_t day = 0;
        while (day < kTotalDays)
        {
            e.m.CallUpdate();
            for (uint64_t i = 0; i < daysPerFrame && day < kTotalDays; ++i, ++day)
            {
                e.PublishTick(day);   // ticks keep arriving and must be ignored
                if (day % kDaysPerWeek != 0)
                    continue;
                Dia::DeferredStep::StepChainApplied a;
                a.stepKey = day;
                a.applyKey = day + 7;                       // the normal lag
                if (day == 700)  a.applyKey = day + 63;     // week 101 was retried: it applies much later
                if (day == 350)  a.applyKey = 3;            // out-of-order apply key (lower than earlier ones)
                a.stageCount = 2;
                e.m.OnStepChainApplied(a);
                ++applied;
            }
        }
        e.m.CallUpdate();
        return applied;
    }

    void ExpectWorldStepModeOneSamplePerStep(uint64_t daysPerFrame)
    {
        WsTest::Harness h(WsTest::Config("weather", 7, true));
        Env e(&h.module);
        ASSERT_EQ(HistoryDriverCore::Mode::WorldStep, e.m.GetMode());
        ASSERT_EQ(1u, h.module.ListenerCount());

        const uint64_t applied = RunWorldStepMode(e, daysPerFrame);

        EXPECT_EQ(1040u, applied);
        EXPECT_EQ(kTotalDays, e.ticksPublished);                // ticks arrived the whole time
        EXPECT_EQ(applied, e.r.rec->SampleCount());             // sample count == applied steps, ticks added none
        EXPECT_EQ(applied, e.m.GetCore().GetSampleCount());
        EXPECT_EQ(EveryWeek(), CollectAndCheckSamples(*e.r.rec));   // labelled by stepKey, in step order

        // The retried week and the out-of-order key are labelled by their step day, not their apply key.
        EXPECT_EQ(700u, e.r.rec->Header(100).mTick);
        EXPECT_STREQ("Y2 W49", e.r.rec->Header(100).mLabel.AsCStr());    // 700 = 364 + 336, W(336/7+1) = W49
        EXPECT_EQ(350u, e.r.rec->Header(50).mTick);
        EXPECT_STREQ("Y1 W51", e.r.rec->Header(50).mLabel.AsCStr());
        EXPECT_EQ(364u, e.r.rec->Header(52).mTick);
        EXPECT_STREQ("Y2 W1", e.r.rec->Header(52).mLabel.AsCStr());
        EXPECT_EQ(3, e.r.rec->Header(520).mBand);                        // Decade boundary at day 3640
    }
}

// ---- clock mode ------------------------------------------------------------------------------------------------------

TEST(HistoryDriverIntegration, ClockModeTwentyYearsOneDayPerFrame)   { ExpectClockModeOneSamplePerWeek(1); }
TEST(HistoryDriverIntegration, ClockModeTwentyYearsThreeDaysPerFrame) { ExpectClockModeOneSamplePerWeek(3); }
TEST(HistoryDriverIntegration, ClockModeTwentyYearsSevenDaysPerFrame) { ExpectClockModeOneSamplePerWeek(7); }

// The controller publishes at most one tick per frame, so a burst of 14 days with a single flush is outside normal
// operation. It documents the defensive behaviour of HistoryDriverCore: of two qualifying ticks in one frame the LATER
// wins, so each frame yields one sample (the second week) and the first week of the pair is lost, on purpose.
TEST(HistoryDriverIntegration, ClockModeBurstOfFourteenDaysLaterTickWins)
{
    Env e;
    RunClockMode(e, 14);
    EXPECT_EQ(kTotalDays, e.ticksPublished);
    ASSERT_EQ(520u, e.r.rec->SampleCount());   // 7280 / 14 frames, one sample each
    EXPECT_EQ(520u, e.m.GetCore().GetSampleCount());
    std::vector<uint64_t> expected;
    for (uint64_t f = 0; f < 520; ++f) expected.push_back(14 * f + 7);   // day 14f (earlier) is superseded by 14f + 7
    EXPECT_EQ(expected, CollectAndCheckSamples(*e.r.rec));
    EXPECT_STREQ("Y1 W2", e.r.rec->Header(0).mLabel.AsCStr());           // day 0 was superseded by day 7
}

// ---- world-step mode -------------------------------------------------------------------------------------------------

TEST(HistoryDriverIntegration, WorldStepModeTwentyYearsOneDayPerFrame)    { ExpectWorldStepModeOneSamplePerStep(1); }
TEST(HistoryDriverIntegration, WorldStepModeTwentyYearsThreeDaysPerFrame) { ExpectWorldStepModeOneSamplePerStep(3); }
TEST(HistoryDriverIntegration, WorldStepModeTwentyYearsSevenDaysPerFrame) { ExpectWorldStepModeOneSamplePerStep(7); }
// Steps sample immediately, so unlike clock mode a burst loses nothing.
TEST(HistoryDriverIntegration, WorldStepModeBurstOfFourteenDaysLosesNothing) { ExpectWorldStepModeOneSamplePerStep(14); }

// A step that is never applied (discarded or still in flight) leaves no sample, however many ticks pass.
TEST(HistoryDriverIntegration, WorldStepModeTicksWithoutAppliedStepsRecordNothing)
{
    WsTest::Harness h(WsTest::Config("weather", 7, true));
    Env e(&h.module);
    for (uint64_t d = 0; d < kDaysPerYear * 2; ++d) { e.PublishTick(d); e.m.CallUpdate(); }
    EXPECT_EQ(0u, e.r.rec->SampleCount());
    EXPECT_EQ(0u, e.m.GetCore().GetSampleCount());
}

// ---- a recorder that keeps only "Week" (the real WeatherTestbed history block) ---------------------------------------------
// Season, Year, Decade and Century boundary weeks must still be recorded, as band Week: one sample per week, none dropped.

namespace
{
    void ExpectWeekOnlyOneSamplePerWeek(Env& e)
    {
        EXPECT_EQ(1040u, e.r.rec->SampleCount());
        EXPECT_EQ(0u, e.m.GetSink().SkippedBand());
        EXPECT_EQ(0u, e.m.GetSink().DroppedNoRecorder());
        for (uint32_t i = 0; i < e.r.rec->SampleCount(); ++i)
            ASSERT_EQ(0, e.r.rec->Header(i).mBand) << "sample " << i;
        ASSERT_EQ(1040u, e.r.rec->SampleCount());
        EXPECT_EQ(0u, e.r.rec->Header(0).mTick);
        EXPECT_STREQ("Y1 W1", e.r.rec->Header(0).mLabel.AsCStr());
        EXPECT_EQ(364u, e.r.rec->Header(52).mTick);
        EXPECT_STREQ("Y2 W1", e.r.rec->Header(52).mLabel.AsCStr());
        EXPECT_EQ(3640u, e.r.rec->Header(520).mTick);
        EXPECT_STREQ("Y11 W1", e.r.rec->Header(520).mLabel.AsCStr());
        for (uint32_t i = 0; i < e.r.rec->SampleCount(); ++i)
            EXPECT_EQ(static_cast<uint64_t>(i) * 7, e.r.rec->Header(i).mTick);
    }
}

TEST(HistoryDriverIntegration, WeekOnlyRecorderClockModeKeepsEveryWeekAtSeveralSpeeds)
{
    for (uint64_t perFrame : { 1u, 3u, 7u })
    {
        Env e(nullptr, true);
        RunClockMode(e, perFrame);
        SCOPED_TRACE(perFrame);
        ExpectWeekOnlyOneSamplePerWeek(e);
    }
}

TEST(HistoryDriverIntegration, WeekOnlyRecorderWorldStepModeKeepsEveryWeek)
{
    WsTest::Harness h(WsTest::Config("weather", 7, true));
    Env e(&h.module, true);
    RunWorldStepMode(e, 7);
    ExpectWeekOnlyOneSamplePerWeek(e);
}
