// HistoryDriverModule: the seams of the thin adapter over HistoryDriverCore (mode detection, config, recorder sink,
// world id) plus a headless module lifecycle through the test-hosts seam. Spec: fullworldtestbed/stage-and-run-mode.md ACs 8-11.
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
    // A real recorder with the bands Week, Season, Year over one category layer (no schema: layers aggregate over 256 ids).
    struct RecorderRig
    {
        Dia::CellHistory::Testing::StubGrid grid{ 4, 3 };
        Dia::CellLayers::CellLayerRegistry registry;
        HistoryConfig cfg;
        std::unique_ptr<CellHistoryRecorder> rec;

        explicit RecorderRig(uint64_t seed = 1234)
        {
            grid.AddCategoryLayer("biome");
            Dia::CellLayers::CellLayerDesc d;
            grid.Describe(0, d);
            d.schemaKey = StringCRC("cells/biome");
            registry.Register(d);
            cfg.mBands[0] = "Week"; cfg.mBands[1] = "Season"; cfg.mBands[2] = "Year"; cfg.mBandCount = 3;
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
        void CallUpdate() { Dia::SimTime::SimTimeContext ctx{ Dia::Core::TimeAbsolute::Zero(), Dia::Core::TimeRelative::Zero(), 0, 1.0f, false }; DoUpdate(ctx); }
    };

    Draoi::HexWorld::WorldStructure MakeWorld(const char* preset, uint64_t seed, Draoi::HexWorld::GridDimensions dims)
    {
        Draoi::HexWorld::WorldStructure w;
        w.dimensions = dims;
        w.provenance = Draoi::HexWorld::WorldProvenance{};
        w.provenance.seed = seed;
        std::strncpy(w.provenance.presetId, preset, sizeof(w.provenance.presetId) - 1);
        return w;
    }
}

// ---- AC 8: mode auto-detect ------------------------------------------------------------------------------------------

TEST(HistoryDriverModule, DetectModeWorldStepPresentIsWorldStep)
{
    EXPECT_EQ(HistoryDriverCore::Mode::WorldStep, DetectHistoryMode(true));
}

TEST(HistoryDriverModule, DetectModeAbsentIsClock)
{
    EXPECT_EQ(HistoryDriverCore::Mode::Clock, DetectHistoryMode(false));
}

// ---- config ----------------------------------------------------------------------------------------------------------

TEST(HistoryDriverModule, ConfigDefaultsToWeekWhenAbsent)
{
    for (const char* json : { static_cast<const char*>(nullptr), "", "{}" })
    {
        const HistoryDriverConfig c = ParseHistoryDriverConfig(json);
        EXPECT_TRUE(c.ok);
        EXPECT_EQ(TimeBand::Week, c.band);
    }
}

TEST(HistoryDriverModule, ConfigAcceptsEveryBandName)
{
    const char* names[] = { "Day", "Week", "Season", "Year", "Decade", "Century" };
    for (int i = 0; i < 6; ++i)
    {
        const std::string json = std::string("{\"band\":\"") + names[i] + "\"}";
        const HistoryDriverConfig c = ParseHistoryDriverConfig(json.c_str());
        EXPECT_TRUE(c.ok) << names[i];
        EXPECT_EQ(static_cast<TimeBand>(i), c.band) << names[i];
    }
}

TEST(HistoryDriverModule, ConfigInvalidBandIsRejectedWithDefaultAndKeyNamed)
{
    const HistoryDriverConfig c = ParseHistoryDriverConfig("{\"band\":\"Fortnight\"}");
    EXPECT_FALSE(c.ok);
    EXPECT_EQ(TimeBand::Week, c.band);
    EXPECT_EQ("band", c.errorKey);
}

TEST(HistoryDriverModule, ConfigWrongTypeUnknownKeyAndNonObjectAreRejected)
{
    HistoryDriverConfig c = ParseHistoryDriverConfig("{\"band\":3}");
    EXPECT_FALSE(c.ok); EXPECT_EQ("band", c.errorKey);
    c = ParseHistoryDriverConfig("{\"bnad\":\"Day\"}");
    EXPECT_FALSE(c.ok); EXPECT_EQ("bnad", c.errorKey); EXPECT_EQ(TimeBand::Week, c.band);
    c = ParseHistoryDriverConfig("[1]");
    EXPECT_FALSE(c.ok); EXPECT_EQ(TimeBand::Week, c.band);
    c = ParseHistoryDriverConfig("{not json");
    EXPECT_FALSE(c.ok); EXPECT_EQ(TimeBand::Week, c.band);
}

TEST(HistoryDriverModule, InvalidConfigLogsOneWarningAndModuleUsesWeek)
{
    Dia::CellLayers::Testing::LogCapture log("CoW");
    DriverProbe m(StringCRC("HistoryDriverModule"));
    m.CallConfigure("{\"band\":\"Nope\"}");
    EXPECT_EQ(1u, log.Warnings("HistoryDriver"));
    EXPECT_EQ(TimeBand::Week, m.GetConfig().band);
    m.CallConfigure("{\"band\":\"Year\"}");
    EXPECT_EQ(TimeBand::Year, m.GetConfig().band);
}

// ---- sink adapter over a real recorder (AC 8, AC 10) -------------------------------------------------------------------

TEST(HistoryDriverModule, SinkMapsBandsByNameToRecorderIndex)
{
    RecorderRig r;
    RecorderHistorySink sink;
    sink.SetRecorder(r.rec.get());
    sink.Sample(7, "Y1 W2", TimeBand::Week);
    sink.Sample(91, "Y1 W14", TimeBand::Season);
    sink.Sample(364, "Y2 W1", TimeBand::Year);
    ASSERT_EQ(3u, r.rec->SampleCount());
    EXPECT_EQ(0, r.rec->Header(0).mBand);
    EXPECT_EQ(1, r.rec->Header(1).mBand);
    EXPECT_EQ(2, r.rec->Header(2).mBand);
    EXPECT_EQ(7u, r.rec->Header(0).mTick);
    EXPECT_STREQ("Y1 W14", r.rec->Header(1).mLabel.AsCStr());
    EXPECT_EQ(0, RecorderBandIndex(*r.rec, TimeBand::Week));
    EXPECT_EQ(2, RecorderBandIndex(*r.rec, TimeBand::Year));
}

TEST(HistoryDriverModule, SinkSkipsOnlySamplesFinerThanEveryConfiguredBandWithoutError)
{
    Dia::CellLayers::Testing::LogCapture log("CoW");
    RecorderRig r;   // Week, Season, Year
    RecorderHistorySink sink;
    sink.SetRecorder(r.rec.get());
    sink.Sample(1, "Y1 W1", TimeBand::Day);        // finer than everything the recorder keeps
    EXPECT_EQ(0u, r.rec->SampleCount());
    EXPECT_EQ(1u, sink.SkippedBand());
    sink.Sample(3640, "Y11 W1", TimeBand::Decade); // coarser than the coarsest band: recorded as Year (the coarsest <= Decade)
    ASSERT_EQ(1u, r.rec->SampleCount());
    EXPECT_EQ(2, r.rec->Header(0).mBand);
    EXPECT_EQ(1u, sink.SkippedBand());
    EXPECT_EQ(0u, sink.DroppedNoRecorder());
    EXPECT_EQ(0u, log.Warnings());
    EXPECT_EQ(0u, log.Errors());
    EXPECT_EQ(-1, RecorderBandIndex(*r.rec, TimeBand::Day));
    EXPECT_EQ(2, RecorderBandIndex(*r.rec, TimeBand::Decade));
    EXPECT_EQ(2, RecorderBandIndex(*r.rec, TimeBand::Century));
}

namespace
{
    struct BandRig
    {
        Dia::CellHistory::Testing::StubGrid grid{ 4, 3 };
        Dia::CellLayers::CellLayerRegistry registry;
        HistoryConfig cfg;
        std::unique_ptr<CellHistoryRecorder> rec;
        BandRig(std::initializer_list<const char*> bands)
        {
            grid.AddCategoryLayer("biome");
            Dia::CellLayers::CellLayerDesc d;
            grid.Describe(0, d);
            d.schemaKey = StringCRC("cells/biome");
            registry.Register(d);
            for (const char* b : bands) cfg.mBands[cfg.mBandCount++] = b;
            rec = std::make_unique<CellHistoryRecorder>(registry, nullptr, cfg, 1);
        }
    };
}

TEST(HistoryDriverModule, WeekOnlyRecorderRecordsEveryCoarserBandAsWeek)
{
    BandRig r({ "Week" });
    for (TimeBand b : { TimeBand::Week, TimeBand::Season, TimeBand::Year, TimeBand::Decade, TimeBand::Century })
        EXPECT_EQ(0, RecorderBandIndex(*r.rec, b)) << TimeBandName(b);
    EXPECT_EQ(-1, RecorderBandIndex(*r.rec, TimeBand::Day));
    RecorderHistorySink sink;
    sink.SetRecorder(r.rec.get());
    sink.Sample(91, "Y1 W14", TimeBand::Season);
    sink.Sample(364, "Y2 W1", TimeBand::Year);
    sink.Sample(3640, "Y11 W1", TimeBand::Decade);
    sink.Sample(36400, "Y101 W1", TimeBand::Century);
    ASSERT_EQ(4u, r.rec->SampleCount());
    for (uint32_t i = 0; i < 4; ++i) EXPECT_EQ(0, r.rec->Header(i).mBand);
    EXPECT_EQ(0u, sink.SkippedBand());
}

TEST(HistoryDriverModule, MapsToTheCoarsestConfiguredBandNotAboveTheSample)
{
    BandRig r({ "Week", "Year" });
    EXPECT_EQ(0, RecorderBandIndex(*r.rec, TimeBand::Week));
    EXPECT_EQ(0, RecorderBandIndex(*r.rec, TimeBand::Season));
    EXPECT_EQ(1, RecorderBandIndex(*r.rec, TimeBand::Year));
    EXPECT_EQ(1, RecorderBandIndex(*r.rec, TimeBand::Decade));
    EXPECT_EQ(1, RecorderBandIndex(*r.rec, TimeBand::Century));
}

TEST(HistoryDriverModule, SampleFinerThanEveryConfiguredBandIsSkippedAndCounted)
{
    BandRig r({ "Season" });
    EXPECT_EQ(-1, RecorderBandIndex(*r.rec, TimeBand::Week));
    RecorderHistorySink sink;
    sink.SetRecorder(r.rec.get());
    sink.Sample(7, "Y1 W2", TimeBand::Week);
    EXPECT_EQ(0u, r.rec->SampleCount());
    EXPECT_EQ(1u, sink.SkippedBand());
    sink.Sample(91, "Y1 W14", TimeBand::Season);
    EXPECT_EQ(1u, r.rec->SampleCount());
}

TEST(HistoryDriverModule, UnknownRecorderBandNamesAreIgnoredWhenMapping)
{
    BandRig r({ "Fortnight", "Week", "Epoch" });
    EXPECT_EQ(1, RecorderBandIndex(*r.rec, TimeBand::Century));
    EXPECT_EQ(1, RecorderBandIndex(*r.rec, TimeBand::Week));
}

TEST(HistoryDriverModule, SinkWithoutRecorderDropsAndWarnsOnce)
{
    Dia::CellLayers::Testing::LogCapture log("CoW");
    RecorderRig r;
    RecorderHistorySink sink;
    sink.Sample(7, "Y1 W2", TimeBand::Week);
    sink.Sample(14, "Y1 W3", TimeBand::Week);
    sink.Sample(21, "Y1 W4", TimeBand::Week);
    EXPECT_EQ(3u, sink.DroppedNoRecorder());
    EXPECT_EQ(1u, log.Warnings("recorder"));
    // Once the recorder arrives samples are recorded, nothing was queued.
    sink.SetRecorder(r.rec.get());
    sink.Sample(28, "Y1 W5", TimeBand::Week);
    EXPECT_EQ(1u, r.rec->SampleCount());
    EXPECT_EQ(28u, r.rec->Header(0).mTick);
    // Losing it again warns again (a new gap), not per sample.
    sink.SetRecorder(nullptr);
    sink.Sample(35, "Y1 W6", TimeBand::Week);
    sink.Sample(42, "Y1 W7", TimeBand::Week);
    EXPECT_EQ(2u, log.Warnings("recorder"));
}

TEST(HistoryDriverModule, SinkResetStartsANewRunAndClearsSamples)
{
    RecorderRig r(1);
    RecorderRig expected(99);
    RecorderHistorySink sink;
    sink.SetRecorder(r.rec.get());
    sink.SetResetSeed(99);
    sink.Sample(7, "Y1 W2", TimeBand::Week);
    ASSERT_EQ(1u, r.rec->SampleCount());
    const uint64_t before = r.rec->RunId();
    sink.Reset();
    EXPECT_EQ(0u, r.rec->SampleCount());
    EXPECT_NE(before, r.rec->RunId());
    EXPECT_EQ(expected.rec->RunId(), r.rec->RunId());
}

TEST(HistoryDriverModule, SinkResetWithoutRecorderIsHarmless)
{
    RecorderHistorySink sink;
    sink.Reset();
    EXPECT_EQ(0u, sink.DroppedNoRecorder());
}

// ---- AC 11: world id from the world's provenance -----------------------------------------------------------------------

TEST(HistoryDriverModule, WorldIdInputNoWorldIsFalse)
{
    HistoryWorldIdInput in;
    in.editCount = 77;
    EXPECT_FALSE(BuildHistoryWorldIdInput(nullptr, 0, in));
    EXPECT_EQ(77u, in.editCount);
}

TEST(HistoryDriverModule, WorldIdPresetUnedited)
{
    const auto dims = Draoi::HexWorld::WorldSizeDimensions(Draoi::HexWorld::WorldSize::Standard);
    const auto w = MakeWorld("islands", 42, dims);
    HistoryWorldIdInput in;
    ASSERT_TRUE(BuildHistoryWorldIdInput(&w, 5, in));
    EXPECT_EQ(HistoryWorldIdInput::Kind::Preset, in.kind);
    char id[96];
    FormatHistoryWorldId(in, id, sizeof(id));
    EXPECT_STREQ("preset:islands:42:Standard", id);
}

TEST(HistoryDriverModule, WorldIdModifiedWorldUsesEditCounter)
{
    const auto w = MakeWorld("", 42, Draoi::HexWorld::WorldSizeDimensions(Draoi::HexWorld::WorldSize::Small));
    HistoryWorldIdInput in;
    ASSERT_TRUE(BuildHistoryWorldIdInput(&w, 3, in));
    char id[96];
    FormatHistoryWorldId(in, id, sizeof(id));
    EXPECT_STREQ("edited:3", id);
    ASSERT_TRUE(BuildHistoryWorldIdInput(&w, 4, in));
    FormatHistoryWorldId(in, id, sizeof(id));
    EXPECT_STREQ("edited:4", id);   // the id changes when the source changes
}

TEST(HistoryDriverModule, WorldIdSizeNamesFollowDimensionsAndDifferPerSeed)
{
    using Draoi::HexWorld::WorldSize;
    using Draoi::HexWorld::WorldSizeDimensions;
    char a[96], b[96], c[96];
    HistoryWorldIdInput in;
    auto w = MakeWorld("p", 1, WorldSizeDimensions(WorldSize::Small));
    ASSERT_TRUE(BuildHistoryWorldIdInput(&w, 0, in)); FormatHistoryWorldId(in, a, sizeof(a));
    w = MakeWorld("p", 1, WorldSizeDimensions(WorldSize::Large));
    ASSERT_TRUE(BuildHistoryWorldIdInput(&w, 0, in)); FormatHistoryWorldId(in, b, sizeof(b));
    w = MakeWorld("p", 2, WorldSizeDimensions(WorldSize::Large));
    ASSERT_TRUE(BuildHistoryWorldIdInput(&w, 0, in)); FormatHistoryWorldId(in, c, sizeof(c));
    EXPECT_STREQ("preset:p:1:Small", a);
    EXPECT_STREQ("preset:p:1:Large", b);
    EXPECT_STREQ("preset:p:2:Large", c);
}

// ---- module lifecycle through the test-hosts seam -----------------------------------------------------------------------

TEST(HistoryDriverModule, StartWithWorldStepRegistersListenerAndStopUnregisters)
{
    WsTest::Harness h(WsTest::Config("weather", 7, true));
    DriverProbe m(StringCRC("HistoryDriverModule"));
    HistoryDriverModule::TestHosts hosts;
    hosts.worldStep = &h.module;
    m.UseTestHosts(hosts);
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, m.CallStart());
    EXPECT_EQ(HistoryDriverCore::Mode::WorldStep, m.GetMode());
    EXPECT_EQ(1u, h.module.ListenerCount());
    m.CallStop();
    EXPECT_EQ(0u, h.module.ListenerCount());
}

TEST(HistoryDriverModule, StartWithoutWorldStepIsClockMode)
{
    DriverProbe m(StringCRC("HistoryDriverModule"));
    m.UseTestHosts(HistoryDriverModule::TestHosts{});
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, m.CallStart());
    EXPECT_EQ(HistoryDriverCore::Mode::Clock, m.GetMode());
    m.CallStop();
}

TEST(HistoryDriverModule, WorldStepModeSamplesByStepDayNotApplyKeyAndIgnoresTicks)
{
    WsTest::Harness h(WsTest::Config("weather", 7, true));
    RecorderRig r;
    Dia::MessageBus::Bus bus;
    bus.Initialize();
    bus.RegisterType<SimulationTick, 8>();
    bus.RegisterType<WorldGenerationComplete, 4>();
    DriverProbe m(StringCRC("HistoryDriverModule"));
    HistoryDriverModule::TestHosts hosts;
    hosts.worldStep = &h.module; hosts.bus = &bus; hosts.recorder = r.rec.get();
    m.UseTestHosts(hosts);
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, m.CallStart());
    m.CallUpdate();

    SimulationTick tick; tick.day = 7; tick.band = TimeBand::Week;
    ASSERT_TRUE(bus.Broadcast(tick));
    bus.Update();
    m.CallUpdate();
    EXPECT_EQ(0u, r.rec->SampleCount());   // ticks are ignored in world-step mode

    Dia::DeferredStep::StepChainApplied applied;
    applied.applyKey = 49; applied.stepKey = 14; applied.stageCount = 1;
    m.OnStepChainApplied(applied);
    ASSERT_EQ(1u, r.rec->SampleCount());
    EXPECT_EQ(14u, r.rec->Header(0).mTick);
    EXPECT_STREQ("Y1 W3", r.rec->Header(0).mLabel.AsCStr());
    m.CallStop();
}

TEST(HistoryDriverModule, ClockModeFlushesAtNextFrameStartAndFiltersByConfiguredBand)
{
    RecorderRig r;
    Dia::MessageBus::Bus bus;
    bus.Initialize();
    bus.RegisterType<SimulationTick, 8>();
    bus.RegisterType<WorldGenerationComplete, 4>();
    DriverProbe m(StringCRC("HistoryDriverModule"));
    HistoryDriverModule::TestHosts hosts;
    hosts.bus = &bus; hosts.recorder = r.rec.get();
    m.UseTestHosts(hosts);
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, m.CallStart());
    EXPECT_EQ(HistoryDriverCore::Mode::Clock, m.GetMode());

    auto tick = [&](uint64_t day, TimeBand band) { SimulationTick t; t.day = day; t.band = band; ASSERT_TRUE(bus.Broadcast(t)); bus.Update(); };
    tick(3, TimeBand::Day);
    m.CallUpdate();
    EXPECT_EQ(0u, r.rec->SampleCount());   // a day is finer than the default Week
    tick(7, TimeBand::Week);
    EXPECT_EQ(0u, r.rec->SampleCount());   // not yet: flushed at the start of the next update
    m.CallUpdate();
    ASSERT_EQ(1u, r.rec->SampleCount());
    EXPECT_EQ(7u, r.rec->Header(0).mTick);
    m.CallUpdate();
    EXPECT_EQ(1u, r.rec->SampleCount());   // exactly once
    m.CallStop();
}

TEST(HistoryDriverModule, WorldGenerationCompleteStartsANewRunAndClearsPending)
{
    RecorderRig r;
    Dia::MessageBus::Bus bus;
    bus.Initialize();
    bus.RegisterType<SimulationTick, 8>();
    bus.RegisterType<WorldGenerationComplete, 4>();
    DriverProbe m(StringCRC("HistoryDriverModule"));
    HistoryDriverModule::TestHosts hosts;
    hosts.bus = &bus; hosts.recorder = r.rec.get();
    m.UseTestHosts(hosts);
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, m.CallStart());
    m.GetSink().SetResetSeed(5);

    SimulationTick t; t.day = 7; t.band = TimeBand::Week;
    ASSERT_TRUE(bus.Broadcast(t)); bus.Update(); m.CallUpdate();
    ASSERT_EQ(1u, r.rec->SampleCount());
    ASSERT_TRUE(bus.Broadcast(t)); bus.Update();   // a pending request, then the world is regenerated
    WorldGenerationComplete done; done.worldRevision = 2;
    ASSERT_TRUE(bus.Broadcast(done)); bus.Update();
    EXPECT_EQ(0u, r.rec->SampleCount());
    m.CallUpdate();
    EXPECT_EQ(0u, r.rec->SampleCount());   // the pending request died with the reset
    m.CallStop();
}

TEST(HistoryDriverModule, RecorderGetsWorldIdProviderOnceItExists)
{
    RecorderRig r;
    const auto w = MakeWorld("islands", 9, Draoi::HexWorld::WorldSizeDimensions(Draoi::HexWorld::WorldSize::Small));
    DriverProbe m(StringCRC("HistoryDriverModule"));
    HistoryDriverModule::TestHosts hosts;
    hosts.recorder = r.rec.get();
    hosts.world = [&w]() { return &w; };
    m.UseTestHosts(hosts);
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, m.CallStart());
    m.CallUpdate();
    EXPECT_STREQ("preset:islands:9:Small", r.rec->WorldId());
    m.NotifyWorldEdited();
    EXPECT_STREQ("preset:islands:9:Small", r.rec->WorldId());   // a preset world stays a preset until edited via the world itself
    m.CallStop();
    EXPECT_STREQ("", r.rec->WorldId());                          // provider removed on stop
}

TEST(HistoryDriverModule, WorldIdIsEmptyWithNoWorld)
{
    RecorderRig r;
    DriverProbe m(StringCRC("HistoryDriverModule"));
    HistoryDriverModule::TestHosts hosts;
    hosts.recorder = r.rec.get();
    hosts.world = []() -> const Draoi::HexWorld::WorldStructure* { return nullptr; };
    m.UseTestHosts(hosts);
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, m.CallStart());
    m.CallUpdate();
    EXPECT_STREQ("", r.rec->WorldId());
    EXPECT_STREQ("", m.CurrentWorldId());
    m.CallStop();
}
