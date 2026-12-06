// HistoryDriverModule edge cases (gap audit for ACs 8 to 11): no recorder, resets, mode detection, listener refusal, config,
// paused and gapped ticks, stop/start re-entry, world id changes.
// Spec: fullworldtestbed/stage-and-run-mode.md (HistoryDriverModule).
#include <gtest/gtest.h>

#include <Modules/History/HistoryDriverModule.h>   // first: pulls WorldGenerationModule.h before windows.h
#include "../WorldStep/WorldStepTestRig.h"
#include <DiaCellHistory/CellHistoryRecorder.h>
#include <DiaCellHistory/Testing/StubGrid.h>
#include <DiaCellLayers/CellLayerRegistry.h>
#include <DiaCellLayers/Testing/LogCapture.h>
#include <DiaMessageBus/Bus.h>
#include <DraoiHexWorldTerrain/WorldGenSession.h>

#include <cstring>
#include <memory>
#include <string>

using namespace CoW;
using namespace CoW::History;
using Dia::CellHistory::CellHistoryRecorder;
using Dia::CellHistory::HistoryConfig;
using Dia::Core::StringCRC;

namespace
{
    // A real recorder; `allBands` configures Day..Century (to test every config band), else Week, Season, Year.
    struct RecorderRig
    {
        Dia::CellHistory::Testing::StubGrid grid{ 4, 3 };
        Dia::CellLayers::CellLayerRegistry registry;
        HistoryConfig cfg;
        std::unique_ptr<CellHistoryRecorder> rec;

        explicit RecorderRig(uint64_t seed = 1234, bool allBands = false)
        {
            grid.AddCategoryLayer("biome");
            Dia::CellLayers::CellLayerDesc d;
            grid.Describe(0, d);
            d.schemaKey = StringCRC("cells/biome");
            registry.Register(d);
            if (allBands)
            {
                const char* names[] = { "Day", "Week", "Season", "Year", "Decade", "Century" };
                for (int i = 0; i < 6; ++i) cfg.mBands[i] = names[i];
                cfg.mBandCount = 6;
            }
            else
            {
                cfg.mBands[0] = "Week"; cfg.mBands[1] = "Season"; cfg.mBands[2] = "Year"; cfg.mBandCount = 3;
            }
            rec = std::make_unique<CellHistoryRecorder>(registry, nullptr, cfg, seed);
        }
    };

    class DriverProbe : public HistoryDriverModule
    {
    public:
        explicit DriverProbe(const StringCRC& id) : HistoryDriverModule(id) {}
        Dia::ApplicationFlow::StartResult CallStart() { return DoStart(); }
        Dia::ApplicationFlow::StopResult CallStop() { return DoStop(); }
        void CallConfigure(const char* json) { OnConfigure(json); }
        void CallUpdate(bool paused = false)
        {
            Dia::SimTime::SimTimeContext ctx{ Dia::Core::TimeAbsolute::Zero(), Dia::Core::TimeRelative::Zero(), 0, 1.0f, paused };
            DoUpdate(ctx);
        }
    };

    struct BusRig
    {
        Dia::MessageBus::Bus bus;
        BusRig()
        {
            bus.Initialize();
            bus.RegisterType<SimulationTick, 8>();
            bus.RegisterType<WorldGenerationComplete, 4>();
        }
        void Tick(uint64_t day)
        {
            SimulationTick t; t.day = day; t.band = ResolveBand(day);
            ASSERT_TRUE(bus.Broadcast(t));
            bus.Update();
        }
        void WorldComplete(uint64_t revision = 2)
        {
            WorldGenerationComplete done; done.worldRevision = revision;
            ASSERT_TRUE(bus.Broadcast(done));
            bus.Update();
        }
    };

    Draoi::HexWorld::WorldStructure MakeWorld(const char* preset, uint64_t seed, Draoi::HexWorld::WorldSize size)
    {
        Draoi::HexWorld::WorldStructure w;
        w.dimensions = Draoi::HexWorld::WorldSizeDimensions(size);
        w.provenance = Draoi::HexWorld::WorldProvenance{};
        w.provenance.seed = seed;
        std::strncpy(w.provenance.presetId, preset, sizeof(w.provenance.presetId) - 1);
        return w;
    }

    class DummyListener : public Dia::DeferredStep::IStepChainListener
    {
    public:
        void OnStepChainApplied(const Dia::DeferredStep::StepChainApplied&) override {}
    };

    Dia::DeferredStep::StepChainApplied Applied(uint64_t stepKey, uint64_t applyKey)
    {
        Dia::DeferredStep::StepChainApplied a;
        a.stepKey = stepKey; a.applyKey = applyKey; a.stageCount = 1;
        return a;
    }
}

// ---- (1) no recorder yet -----------------------------------------------------------------------------------------------

TEST(HistoryDriverEdges, NoRecorderDropsSamplesWithOneWarningThenRecoversWhenItAppears)
{
    Dia::CellLayers::Testing::LogCapture log("CoW");
    RecorderRig r;
    BusRig b;
    DriverProbe m(StringCRC("HistoryDriverModule"));
    HistoryDriverModule::TestHosts hosts;
    hosts.bus = &b.bus;   // no recorder
    m.UseTestHosts(hosts);
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, m.CallStart());

    for (uint64_t day : { 7u, 14u, 21u })
    {
        b.Tick(day);
        m.CallUpdate();
    }
    EXPECT_EQ(3u, m.GetSink().DroppedNoRecorder());
    EXPECT_EQ(1u, log.Warnings("recorder"));   // ONE warning, not one per dropped sample
    EXPECT_EQ(0u, r.rec->SampleCount());
    EXPECT_EQ(0u, log.Errors());

    // The recorder appears (CellHistoryModule's first update). A request pending at that moment is not lost.
    hosts.recorder = r.rec.get();
    hosts.world = []() -> const Draoi::HexWorld::WorldStructure* { return nullptr; };
    m.UseTestHosts(hosts);
    b.Tick(28);
    m.CallUpdate();
    ASSERT_EQ(1u, r.rec->SampleCount());
    EXPECT_EQ(28u, r.rec->Header(0).mTick);
    EXPECT_STREQ("Y1 W5", r.rec->Header(0).mLabel.AsCStr());
    EXPECT_EQ(3u, m.GetSink().DroppedNoRecorder());   // nothing more dropped
    EXPECT_EQ(1u, log.Warnings("recorder"));
    EXPECT_NE(nullptr, r.rec->WorldId());              // the world id provider got installed on arrival
    b.Tick(35);
    m.CallUpdate();
    EXPECT_EQ(2u, r.rec->SampleCount());
    m.CallStop();
}

TEST(HistoryDriverEdges, NoRecorderInWorldStepModeDropsAndRecovers)
{
    Dia::CellLayers::Testing::LogCapture log("CoW");
    WsTest::Harness h(WsTest::Config("weather", 7, true));
    RecorderRig r;
    DriverProbe m(StringCRC("HistoryDriverModule"));
    HistoryDriverModule::TestHosts hosts;
    hosts.worldStep = &h.module;
    m.UseTestHosts(hosts);
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, m.CallStart());
    m.OnStepChainApplied(Applied(7, 14));
    m.OnStepChainApplied(Applied(14, 21));
    EXPECT_EQ(2u, m.GetSink().DroppedNoRecorder());
    EXPECT_EQ(1u, log.Warnings("recorder"));
    hosts.recorder = r.rec.get();
    m.UseTestHosts(hosts);
    m.CallUpdate();   // resolves the recorder
    m.OnStepChainApplied(Applied(21, 28));
    ASSERT_EQ(1u, r.rec->SampleCount());
    EXPECT_EQ(21u, r.rec->Header(0).mTick);
    m.CallStop();
}

// ---- (2) world reset ----------------------------------------------------------------------------------------------------

TEST(HistoryDriverEdges, WorldGenerationCompleteDuringPendingClockRequestStartsANewRun)
{
    RecorderRig r(1234);
    RecorderRig expectedRun(55);
    BusRig b;
    DriverProbe m(StringCRC("HistoryDriverModule"));
    HistoryDriverModule::TestHosts hosts;
    hosts.bus = &b.bus; hosts.recorder = r.rec.get();
    m.UseTestHosts(hosts);
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, m.CallStart());
    m.GetSink().SetResetSeed(55);

    b.Tick(7);
    m.CallUpdate();
    ASSERT_EQ(1u, r.rec->SampleCount());
    const uint64_t firstRun = r.rec->RunId();

    b.Tick(14);                 // pending
    b.WorldComplete();          // regenerated before the flush
    EXPECT_EQ(0u, r.rec->SampleCount());
    EXPECT_NE(firstRun, r.rec->RunId());
    EXPECT_EQ(expectedRun.rec->RunId(), r.rec->RunId());   // a fresh run id from the reset seed
    m.CallUpdate();
    EXPECT_EQ(0u, r.rec->SampleCount());                    // the pending request died with the reset, no sample into the new run

    b.Tick(21);                 // the new run samples normally
    m.CallUpdate();
    ASSERT_EQ(1u, r.rec->SampleCount());
    EXPECT_EQ(21u, r.rec->Header(0).mTick);
    m.CallStop();
}

TEST(HistoryDriverEdges, DirectOnWorldResetClearsPendingAndStartsANewRun)
{
    RecorderRig r(1234);
    RecorderRig expectedRun(8);
    BusRig b;
    DriverProbe m(StringCRC("HistoryDriverModule"));
    HistoryDriverModule::TestHosts hosts;
    hosts.bus = &b.bus; hosts.recorder = r.rec.get();
    m.UseTestHosts(hosts);
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, m.CallStart());
    m.GetSink().SetResetSeed(8);
    const uint64_t before = r.rec->RunId();
    b.Tick(7);
    m.OnWorldReset();
    EXPECT_NE(before, r.rec->RunId());
    EXPECT_EQ(expectedRun.rec->RunId(), r.rec->RunId());
    m.CallUpdate();
    EXPECT_EQ(0u, r.rec->SampleCount());
    m.CallStop();
}

TEST(HistoryDriverEdges, ResetDuringWorldStepInFlightDoesNotDoubleSample)
{
    WsTest::Harness h(WsTest::Config("weather", 7, true));
    RecorderRig r(1234);
    RecorderRig expectedRun(9);
    BusRig b;
    DriverProbe m(StringCRC("HistoryDriverModule"));
    HistoryDriverModule::TestHosts hosts;
    hosts.worldStep = &h.module; hosts.bus = &b.bus; hosts.recorder = r.rec.get();
    m.UseTestHosts(hosts);
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, m.CallStart());
    m.GetSink().SetResetSeed(9);

    m.OnStepChainApplied(Applied(0, 7));     // day 0 is a Century boundary: recorded as the recorder's coarsest band
    m.OnStepChainApplied(Applied(7, 14));
    m.OnStepChainApplied(Applied(14, 21));
    ASSERT_EQ(3u, r.rec->SampleCount());
    const uint64_t firstRun = r.rec->RunId();

    b.Tick(21);                 // a step for day 21 is in flight (not applied yet) when the world is regenerated
    b.WorldComplete();
    EXPECT_EQ(0u, r.rec->SampleCount());                   // the reset itself samples nothing
    EXPECT_NE(firstRun, r.rec->RunId());
    EXPECT_EQ(expectedRun.rec->RunId(), r.rec->RunId());
    m.CallUpdate();
    EXPECT_EQ(0u, r.rec->SampleCount());

    m.OnStepChainApplied(Applied(21, 28));                  // the in-flight step lands after the reset: exactly one sample
    ASSERT_EQ(1u, r.rec->SampleCount());
    EXPECT_EQ(21u, r.rec->Header(0).mTick);
    m.CallUpdate();
    EXPECT_EQ(1u, r.rec->SampleCount());                    // nothing else appears later
    m.CallStop();
}

// ---- (3) WorldStepModule absent at DoStart, present later ----------------------------------------------------------------

// Mode is detected once, in DoStart. A WorldStepModule that shows up later is NOT adopted: the driver stays in clock mode,
// is not registered as a listener, and an applied step it never hears about (or is handed directly) never samples. So the
// same week can never be recorded by both triggers.
TEST(HistoryDriverEdges, WorldStepAppearingAfterStartStaysClockModeAndNeverDoublesSamples)
{
    WsTest::Harness h(WsTest::Config("weather", 7, true));
    RecorderRig r;
    BusRig b;
    DriverProbe m(StringCRC("HistoryDriverModule"));
    HistoryDriverModule::TestHosts hosts;
    hosts.bus = &b.bus; hosts.recorder = r.rec.get();   // no world step yet
    m.UseTestHosts(hosts);
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, m.CallStart());
    ASSERT_EQ(HistoryDriverCore::Mode::Clock, m.GetMode());

    hosts.worldStep = &h.module;                         // the world step starts after the driver
    m.UseTestHosts(hosts);
    m.CallUpdate();
    EXPECT_EQ(HistoryDriverCore::Mode::Clock, m.GetMode());
    EXPECT_EQ(0u, h.module.ListenerCount());             // never registered

    b.Tick(7);
    m.CallUpdate();
    m.OnStepChainApplied(Applied(7, 14));                // the same week, as the step chain would report it
    EXPECT_EQ(1u, r.rec->SampleCount());                 // one sample for the week, never two
    EXPECT_EQ(7u, r.rec->Header(0).mTick);
    b.Tick(14);
    m.CallUpdate();
    m.OnStepChainApplied(Applied(14, 21));
    EXPECT_EQ(2u, r.rec->SampleCount());
    m.CallStop();
}

// ---- (4) RegisterListener refused ---------------------------------------------------------------------------------------

TEST(HistoryDriverEdges, ListenerRefusedFallsBackToClockModeAndLogsAnError)
{
    Dia::CellLayers::Testing::LogCapture log("CoW");
    WsTest::Harness h(WsTest::Config("weather", 7, true));
    DummyListener dummies[WorldStepModule::kMaxListeners];
    for (DummyListener& d : dummies)
        ASSERT_TRUE(h.module.RegisterListener(d));
    ASSERT_EQ(4u, h.module.ListenerCount());

    RecorderRig r;
    BusRig b;
    DriverProbe m(StringCRC("HistoryDriverModule"));
    HistoryDriverModule::TestHosts hosts;
    hosts.worldStep = &h.module; hosts.bus = &b.bus; hosts.recorder = r.rec.get();
    m.UseTestHosts(hosts);
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, m.CallStart());

    EXPECT_EQ(HistoryDriverCore::Mode::Clock, m.GetMode());
    EXPECT_EQ(1u, log.Errors("refused"));
    EXPECT_EQ(4u, h.module.ListenerCount());              // not added

    // It works as a clock-mode driver: ticks sample, direct step reports do not.
    b.Tick(7);
    m.CallUpdate();
    m.OnStepChainApplied(Applied(7, 14));
    ASSERT_EQ(1u, r.rec->SampleCount());
    EXPECT_EQ(7u, r.rec->Header(0).mTick);

    m.CallStop();
    EXPECT_EQ(4u, h.module.ListenerCount());              // stop must not unregister somebody else's slot
    for (DummyListener& d : dummies)
        h.module.UnregisterListener(d);
}

// ---- (5) config band -----------------------------------------------------------------------------------------------------

TEST(HistoryDriverEdges, EveryConfiguredBandSamplesThatBandAndCoarserOnly)
{
    const char* names[] = { "Day", "Week", "Season", "Year", "Decade", "Century" };
    const uint64_t days[] = { 3, 7, 91, 364, 3640, 36400 };   // one tick of each band, in band order
    for (int minBand = 0; minBand < 6; ++minBand)
    {
        RecorderRig r(1234, true);
        BusRig b;
        DriverProbe m(StringCRC("HistoryDriverModule"));
        const std::string json = std::string("{\"band\":\"") + names[minBand] + "\"}";
        m.CallConfigure(json.c_str());
        EXPECT_EQ(static_cast<TimeBand>(minBand), m.GetConfig().band) << names[minBand];
        HistoryDriverModule::TestHosts hosts;
        hosts.bus = &b.bus; hosts.recorder = r.rec.get();
        m.UseTestHosts(hosts);
        ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, m.CallStart());
        for (int i = 0; i < 6; ++i)
        {
            b.Tick(days[i]);
            m.CallUpdate();
        }
        EXPECT_EQ(static_cast<uint32_t>(6 - minBand), r.rec->SampleCount()) << "min band " << names[minBand];
        if (r.rec->SampleCount() > 0)
            EXPECT_EQ(days[minBand], r.rec->Header(0).mTick) << "min band " << names[minBand];   // the finest sample is the configured band
        for (uint32_t i = 0; i < r.rec->SampleCount(); ++i)
            EXPECT_EQ(static_cast<uint8_t>(minBand + i), r.rec->Header(i).mBand);
        m.CallStop();
    }
}

TEST(HistoryDriverEdges, InvalidBandConfigFallsBackToWeekAndStillSamples)
{
    Dia::CellLayers::Testing::LogCapture log("CoW");
    RecorderRig r;
    BusRig b;
    DriverProbe m(StringCRC("HistoryDriverModule"));
    m.CallConfigure("{\"band\":\"Year\"}");
    ASSERT_EQ(TimeBand::Year, m.GetConfig().band);
    m.CallConfigure("{\"band\":\"Fortnight\"}");     // a later invalid config discards the earlier valid one
    EXPECT_EQ(TimeBand::Week, m.GetConfig().band);
    EXPECT_FALSE(m.GetConfig().ok);
    EXPECT_EQ(1u, log.Warnings("band"));
    HistoryDriverModule::TestHosts hosts;
    hosts.bus = &b.bus; hosts.recorder = r.rec.get();
    m.UseTestHosts(hosts);
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, m.CallStart());
    b.Tick(7);
    m.CallUpdate();
    EXPECT_EQ(1u, r.rec->SampleCount());             // week samples under the fallback
    m.CallStop();
}

// ---- (6) paused and gapped ticks -----------------------------------------------------------------------------------------

TEST(HistoryDriverEdges, PausedFramesWithNoTicksNeverResample)
{
    RecorderRig r;
    BusRig b;
    DriverProbe m(StringCRC("HistoryDriverModule"));
    HistoryDriverModule::TestHosts hosts;
    hosts.bus = &b.bus; hosts.recorder = r.rec.get();
    m.UseTestHosts(hosts);
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, m.CallStart());
    b.Tick(7);
    m.CallUpdate();
    ASSERT_EQ(1u, r.rec->SampleCount());
    for (int i = 0; i < 500; ++i)
        m.CallUpdate(true);                          // paused for a long time: the controller publishes nothing
    EXPECT_EQ(1u, r.rec->SampleCount());
    EXPECT_EQ(1u, m.GetCore().GetSampleCount());
    b.Tick(14);                                      // resumed
    m.CallUpdate(true);                              // the flush does not depend on the pause flag
    EXPECT_EQ(2u, r.rec->SampleCount());
    EXPECT_EQ(14u, r.rec->Header(1).mTick);
    m.CallStop();
}

TEST(HistoryDriverEdges, GapInDaysRecordsOnlyTheTicksThatArriveWithoutBackfill)
{
    RecorderRig r;
    BusRig b;
    DriverProbe m(StringCRC("HistoryDriverModule"));
    HistoryDriverModule::TestHosts hosts;
    hosts.bus = &b.bus; hosts.recorder = r.rec.get();
    m.UseTestHosts(hosts);
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, m.CallStart());
    // 7, then a jump to 49 (skipping 14..42), then a jump across a year boundary: 350 then 735.
    for (uint64_t day : { 7u, 49u, 350u, 735u })
    {
        b.Tick(day);
        m.CallUpdate();
    }
    m.CallUpdate();
    ASSERT_EQ(4u, r.rec->SampleCount());
    const uint64_t ticks[] = { 7, 49, 350, 735 };
    const char* labels[] = { "Y1 W2", "Y1 W8", "Y1 W51", "Y3 W2" };   // 735 = 728 + 7
    for (uint32_t i = 0; i < 4; ++i)
    {
        EXPECT_EQ(ticks[i], r.rec->Header(i).mTick);
        EXPECT_STREQ(labels[i], r.rec->Header(i).mLabel.AsCStr());
    }
    EXPECT_EQ(0u, m.GetSink().DroppedNoRecorder());
    m.CallStop();
}

TEST(HistoryDriverEdges, FinerThanWeekTicksAreFilteredAndNeverCountAsDropped)
{
    RecorderRig r;
    BusRig b;
    DriverProbe m(StringCRC("HistoryDriverModule"));
    HistoryDriverModule::TestHosts hosts;
    hosts.bus = &b.bus; hosts.recorder = r.rec.get();
    m.UseTestHosts(hosts);
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, m.CallStart());
    for (uint64_t day = 1; day < 7; ++day)
    {
        b.Tick(day);
        m.CallUpdate();
    }
    EXPECT_EQ(0u, r.rec->SampleCount());
    EXPECT_EQ(0u, m.GetCore().GetSampleCount());
    m.CallStop();
}

// ---- (7) stop then start again -------------------------------------------------------------------------------------------

TEST(HistoryDriverEdges, RestartInClockModeDropsAndRestoresSubscriptionsWithoutDuplicateSamples)
{
    RecorderRig r;
    BusRig b;
    ASSERT_EQ(0u, b.bus.GetHandlerCount());
    DriverProbe m(StringCRC("HistoryDriverModule"));
    HistoryDriverModule::TestHosts hosts;
    hosts.bus = &b.bus; hosts.recorder = r.rec.get();
    hosts.world = []() -> const Draoi::HexWorld::WorldStructure* { return nullptr; };
    m.UseTestHosts(hosts);

    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, m.CallStart());
    EXPECT_EQ(2u, b.bus.GetHandlerCount());               // SimulationTick + WorldGenerationComplete
    b.Tick(7);
    m.CallUpdate();
    ASSERT_EQ(1u, r.rec->SampleCount());

    m.CallStop();
    EXPECT_EQ(0u, b.bus.GetHandlerCount());               // both subscriptions dropped
    EXPECT_EQ(nullptr, m.GetSink().GetRecorder());
    b.Tick(14);                                           // nobody listens
    m.CallUpdate();
    EXPECT_EQ(1u, r.rec->SampleCount());

    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, m.CallStart());
    EXPECT_EQ(2u, b.bus.GetHandlerCount());               // re-subscribed once, not accumulated
    m.CallUpdate();
    EXPECT_EQ(1u, r.rec->SampleCount());                  // nothing is re-sampled by the restart
    EXPECT_EQ(r.rec.get(), m.GetSink().GetRecorder());
    b.Tick(21);
    m.CallUpdate();
    ASSERT_EQ(2u, r.rec->SampleCount());
    EXPECT_EQ(21u, r.rec->Header(1).mTick);
    m.CallUpdate();
    EXPECT_EQ(2u, r.rec->SampleCount());
    m.CallStop();
    EXPECT_EQ(0u, b.bus.GetHandlerCount());
}

TEST(HistoryDriverEdges, RestartInWorldStepModeReRegistersTheListenerOnce)
{
    WsTest::Harness h(WsTest::Config("weather", 7, true));
    RecorderRig r;
    BusRig b;
    DriverProbe m(StringCRC("HistoryDriverModule"));
    HistoryDriverModule::TestHosts hosts;
    hosts.worldStep = &h.module; hosts.bus = &b.bus; hosts.recorder = r.rec.get();
    m.UseTestHosts(hosts);

    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, m.CallStart());
    EXPECT_EQ(1u, h.module.ListenerCount());
    EXPECT_EQ(1u, b.bus.GetHandlerCount());               // world-step mode does not subscribe to ticks
    m.OnStepChainApplied(Applied(7, 14));
    ASSERT_EQ(1u, r.rec->SampleCount());

    m.CallStop();
    EXPECT_EQ(0u, h.module.ListenerCount());              // unregistered
    EXPECT_EQ(0u, b.bus.GetHandlerCount());

    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, m.CallStart());
    EXPECT_EQ(HistoryDriverCore::Mode::WorldStep, m.GetMode());
    EXPECT_EQ(1u, h.module.ListenerCount());              // registered again, exactly once
    EXPECT_EQ(1u, b.bus.GetHandlerCount());
    m.OnStepChainApplied(Applied(14, 21));
    ASSERT_EQ(2u, r.rec->SampleCount());
    EXPECT_EQ(14u, r.rec->Header(1).mTick);
    m.CallStop();
}

TEST(HistoryDriverEdges, StepReportedAfterStopIsDroppedNotRecorded)
{
    Dia::CellLayers::Testing::LogCapture log("CoW");
    WsTest::Harness h(WsTest::Config("weather", 7, true));
    RecorderRig r;
    DriverProbe m(StringCRC("HistoryDriverModule"));
    HistoryDriverModule::TestHosts hosts;
    hosts.worldStep = &h.module; hosts.recorder = r.rec.get();
    m.UseTestHosts(hosts);
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, m.CallStart());
    m.CallStop();
    m.OnStepChainApplied(Applied(7, 14));                  // a straggler through a stale pointer
    EXPECT_EQ(0u, r.rec->SampleCount());
    EXPECT_EQ(1u, m.GetSink().DroppedNoRecorder());
    EXPECT_EQ(1u, log.Warnings("recorder"));
}

TEST(HistoryDriverEdges, StopRemovesTheWorldIdProviderOnlyFromTheRecorderItInstalledOn)
{
    RecorderRig a(1), other(2);
    const auto w = MakeWorld("islands", 9, Draoi::HexWorld::WorldSize::Small);
    DriverProbe m(StringCRC("HistoryDriverModule"));
    HistoryDriverModule::TestHosts hosts;
    hosts.recorder = a.rec.get();
    hosts.world = [&w]() { return &w; };
    m.UseTestHosts(hosts);
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, m.CallStart());
    EXPECT_STREQ("preset:islands:9:Small", a.rec->WorldId());

    // The published recorder is replaced (or gone) before the stop: the stale recorder must not be touched.
    hosts.recorder = other.rec.get();
    m.UseTestHosts(hosts);
    m.CallStop();
    EXPECT_STREQ("preset:islands:9:Small", a.rec->WorldId());   // untouched
    EXPECT_STREQ("", other.rec->WorldId());                      // never installed (no update ran)

    // Normal case: still the published recorder -> removed on stop, and installed again after a restart.
    hosts.recorder = a.rec.get();
    m.UseTestHosts(hosts);
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, m.CallStart());
    EXPECT_STREQ("preset:islands:9:Small", a.rec->WorldId());
    m.CallStop();
    EXPECT_STREQ("", a.rec->WorldId());
}

// ---- (8) world id follows the world source and is read at export time ---------------------------------------------------------

TEST(HistoryDriverEdges, WorldIdFollowsTheSourceAndIsReadEachTimeItIsAsked)
{
    RecorderRig r;
    Draoi::HexWorld::WorldStructure world = MakeWorld("islands", 9, Draoi::HexWorld::WorldSize::Small);
    const Draoi::HexWorld::WorldStructure* current = nullptr;   // none yet
    DriverProbe m(StringCRC("HistoryDriverModule"));
    HistoryDriverModule::TestHosts hosts;
    hosts.recorder = r.rec.get();
    hosts.world = [&current]() { return current; };
    m.UseTestHosts(hosts);
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, m.CallStart());
    m.CallUpdate();

    EXPECT_STREQ("", r.rec->WorldId());                           // none -> empty id

    current = &world;                                              // a preset world appears: no module call needed
    EXPECT_STREQ("preset:islands:9:Small", r.rec->WorldId());

    world = MakeWorld("dunes", 3, Draoi::HexWorld::WorldSize::Large);   // preset to preset
    EXPECT_STREQ("preset:dunes:3:Large", r.rec->WorldId());

    world.provenance.presetId[0] = '\0';                           // the world was modified: provenance drops the preset
    m.NotifyWorldEdited();
    EXPECT_STREQ("edited:1", r.rec->WorldId());                    // preset -> edited
    m.NotifyWorldEdited();
    EXPECT_STREQ("edited:2", r.rec->WorldId());                    // and it changes with each edit
    EXPECT_EQ(2u, m.EditCount());
    EXPECT_STREQ("edited:2", m.CurrentWorldId());

    current = nullptr;                                             // the world is gone
    EXPECT_STREQ("", r.rec->WorldId());

    world = MakeWorld("islands", 10, Draoi::HexWorld::WorldSize::Standard);
    current = &world;
    m.OnWorldReset();                                              // a reset keeps the provider and the next read is the new world
    EXPECT_STREQ("preset:islands:10:Standard", r.rec->WorldId());
    m.CallStop();
}
