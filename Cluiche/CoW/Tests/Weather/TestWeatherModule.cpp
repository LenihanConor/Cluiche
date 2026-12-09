// A4 WeatherModule Task 1: AC 3 (stage id `weather` registered in DoStart, unregistered in DoStop) and the
// WeatherUpdated message round trip. The module is driven headless through its test seam.
#include <TestPaths.h>
#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <type_traits>

#include <Modules/Weather/WeatherModule.h>   // first: pulls WorldGenerationModule.h before windows.h
#include <Modules/Weather/WeatherMessages.h>
#include "../WorldStep/WorldStepTestRig.h"
#include <DiaMessageBus/Bus.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>
#include <DraoiHexWorldWeather/Testing/InfluenceTestHelpers.h>
#include <DiaParallelExecutor/SerialExecutor.h>
#include <DiaObservation/Metric/Gauge.h>
#include <DiaObservation/Metric/MetricRegistry.h>
#include <Modules/WorldGen/WorldGenerationMessages.h>
#include "WeatherTestWorld.h"
#include "WeatherParamTestKit.h"

namespace
{
using Dia::Core::StringCRC;

class WeatherProbe : public CoW::WeatherModule
{
public:
    explicit WeatherProbe(const StringCRC& id) : CoW::WeatherModule(id) {}
    Dia::ApplicationFlow::StartResult CallStart() { return DoStart(); }
    Dia::ApplicationFlow::StopResult CallStop() { return DoStop(); }
    void CallConfigure(const char* json) { OnConfigure(json); }
    void CallUpdate() { Dia::SimTime::SimTimeContext ctx{ Dia::Core::TimeAbsolute::Zero(), Dia::Core::TimeRelative::Zero(), 0, 1.0f, false }; DoUpdate(ctx); }
};
}

TEST(WeatherModule, RegistersStageIdWeatherInDoStartAndUnregistersInDoStop)
{
    WsTest::Harness h(WsTest::Config("weather", 7, true));
    WsTest::FakeStepStage probeStage{ StringCRC("weather"), *new WsTest::CallLog() };   // leaked log is test-local
    WeatherProbe module(StringCRC("WeatherModule"));
    CoW::WeatherModule::TestHosts hosts;
    hosts.worldStep = &h.module;
    module.UseTestHosts(hosts);

    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, module.CallStart());
    // A duplicate registration is refused, which proves the module owns the id.
    EXPECT_FALSE(h.module.RegisterStage(StringCRC("weather"), probeStage));

    module.CallStop();
    EXPECT_TRUE(h.module.RegisterStage(StringCRC("weather"), probeStage));
    h.module.UnregisterStage(StringCRC("weather"));
}

TEST(WeatherModule, StartWithoutWorldStepHostIsLoadingNotCrash)
{
    WeatherProbe module(StringCRC("WeatherModule"));
    CoW::WeatherModule::TestHosts hosts;   // worldStep null
    module.UseTestHosts(hosts);
    EXPECT_EQ(Dia::ApplicationFlow::StartResult::kLoading, module.CallStart());
}

TEST(WeatherModule, ModuleCanStartAgainAfterStop)
{
    WsTest::Harness h(WsTest::Config("weather", 7, true));
    WeatherProbe module(StringCRC("WeatherModule"));
    CoW::WeatherModule::TestHosts hosts;
    hosts.worldStep = &h.module;
    module.UseTestHosts(hosts);
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, module.CallStart());
    module.CallStop();
    EXPECT_EQ(Dia::ApplicationFlow::StartResult::kReady, module.CallStart());
    module.CallStop();
}

TEST(WeatherMessages, WeatherUpdatedIsTriviallyCopyableWithTypeId)
{
    static_assert(std::is_trivially_copyable<CoW::WeatherUpdated>::value, "bus messages must be trivially copyable");
    EXPECT_EQ(StringCRC("CoW.WeatherUpdated"), CoW::WeatherUpdated::kTypeId);
}

TEST(WeatherMessages, WeatherUpdatedRoundTripsThroughTheBus)
{
    Dia::MessageBus::Bus bus;
    bus.Initialize();
    bus.RegisterType<CoW::WeatherUpdated, 4>();
    CoW::WeatherUpdated received;
    bool got = false;
    auto sub = bus.Subscribe<CoW::WeatherUpdated>(StringCRC("WeatherTest"), [&](const CoW::WeatherUpdated& m) {
        received = m;
        got = true;
    });
    ASSERT_TRUE(sub.IsValid());

    CoW::WeatherUpdated sent;
    sent.week = 41;
    sent.season = Draoi::HexWorld::Weather::Season::Autumn;
    ASSERT_TRUE(bus.Broadcast(sent));
    bus.Update();

    ASSERT_TRUE(got);
    EXPECT_EQ(41u, received.week);
    EXPECT_EQ(Draoi::HexWorld::Weather::Season::Autumn, received.season);
}

// ---- Task 2: world events through the bus, generation hold (AC 10), no WeatherUpdated during spin-up (AC 7) ----------

namespace
{
class OneWorldSource : public CoW::Weather::IWeatherWorldSource
{
public:
    bool GetWorld(CoW::WorldStep::WorldView& view, Draoi::HexWorld::Weather::WeatherTerrain& terrain) override
    {
        Draoi::HexWorld::Weather::Testing::HexTerrainOptions o;
        o.waterColumns = 1;
        WeatherTestWorld::CopyTerrain(Draoi::HexWorld::Weather::Testing::MakeHexTerrain(6, 5, o), terrain);
        view.present = true;
        view.width = 6;
        view.height = 5;
        return true;
    }
};

struct CountingHold : public CoW::WorldStep::IGenerationHold
{
    void Hold() override { ++holds; }
    void Release() override { ++releases; }
    uint32_t holds = 0, releases = 0;
};

struct ModuleRig
{
    ModuleRig()
        : harness(WsTest::Config("weather", 7, true))
        , module(StringCRC("WeatherModule"))
    {
        bus.Initialize();
        bus.RegisterType<CoW::WorldGenerationComplete, 4>();
        bus.RegisterType<CoW::WorldGenerationFailed, 4>();
        bus.RegisterType<CoW::WeatherUpdated, 4>();
        updates = bus.Subscribe<CoW::WeatherUpdated>(StringCRC("WeatherModuleTestWatcher"),
                                                     [this](const CoW::WeatherUpdated&) { ++weatherUpdated; });
        CoW::WeatherModule::TestHosts hosts;
        hosts.worldStep = &harness.module;
        hosts.bus = &bus;
        hosts.worldSource = &source;
        hosts.generationHold = &hold;
        module.UseTestHosts(hosts);
        module.GetStage().SetRegistry(&Draoi::HexWorld::Weather::Testing::TestRegistry());
        module.GetStage().SetParameters(Draoi::HexWorld::Weather::Testing::MakeTestParams());
        module.GetStage().SetSpinupWeeks(4);
        module.GetStage().SetLaunchMode(CoW::Weather::WeatherStage::LaunchMode::kSynchronous);
    }
    void Announce(uint32_t revision)
    {
        CoW::WorldGenerationComplete msg;
        msg.worldRevision = revision;
        ASSERT_TRUE(bus.Broadcast(msg));
        bus.Update();
        module.GetStage().Update();
    }
    WsTest::Harness harness;
    WeatherProbe module;
    Dia::MessageBus::Bus bus;
    OneWorldSource source;
    CountingHold hold;
    Dia::MessageBus::BusSubscriptionHandle updates;
    unsigned weatherUpdated = 0;
};
}

TEST(WeatherModule, HoldsGenerationThroughStartAndReleasesOnceSubscribed)
{
    ModuleRig rig;
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    EXPECT_EQ(1u, rig.hold.holds);
    EXPECT_EQ(1u, rig.hold.releases);   // released by NotifySubscribed at the end of DoStart
    rig.module.CallStop();
    EXPECT_EQ(1u, rig.hold.releases);   // Stop does not release a second time
}

TEST(WeatherModule, WorldGenerationCompleteOnTheBusSpinsUpTheStage)
{
    ModuleRig rig;
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    EXPECT_FALSE(rig.module.GetStage().IsReadyForRevision(5));
    rig.Announce(5);
    EXPECT_TRUE(rig.module.GetStage().IsReadyForRevision(5));
    EXPECT_EQ(30u, rig.module.GetStage().GetSnapshot().cellCount);
    EXPECT_EQ(0u, rig.weatherUpdated);   // spin-up never publishes WeatherUpdated
    rig.bus.Update();
    EXPECT_EQ(0u, rig.weatherUpdated);
    rig.module.CallStop();
}

TEST(WeatherModule, WorldGenerationFailedOnTheBusMakesTheStageFailing)
{
    ModuleRig rig;
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    ASSERT_TRUE(rig.module.GetStage().IsReady());
    CoW::WorldGenerationFailed failed;
    ASSERT_TRUE(rig.bus.Broadcast(failed));
    rig.bus.Update();
    EXPECT_FALSE(rig.module.GetStage().IsReady());
    EXPECT_EQ(Dia::Observation::Health::HealthStatus::kFailing, rig.module.GetStage().GetHealth().status);
    rig.module.CallStop();
}

TEST(WeatherModule, NoEventsAreHandledAfterStop)
{
    ModuleRig rig;
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    rig.module.CallStop();
    rig.Announce(5);
    EXPECT_FALSE(rig.module.GetStage().IsReadyForRevision(5));
}

// ---- Task 5: config (AC 2), production sidecar from config, lifecycle (AC 29, 30), health vocabulary ---------------

namespace
{
using Dia::ApplicationFlow::StartResult;
using Dia::Observation::Health::HealthStatus;
using Dia::Observation::Log::LogLevel;

struct ConfigCase { const char* json; bool ok; uint32_t weeks; };

// Captures WTH log lines for the scope of a test.
struct LogCapture
{
    LogCapture()
    {
        auto& l = Dia::Observation::Log::Logger::Instance();
        l.RegisterThreadBuffer();
        l.RegisterSink(&log);
    }
    ~LogCapture()
    {
        auto& l = Dia::Observation::Log::Logger::Instance();
        l.FlushSync();
        l.UnregisterSink(&log);
        l.UnregisterThreadBuffer();
    }
    unsigned Count(LogLevel level, const char* needle)
    {
        Dia::Observation::Log::Logger::Instance().FlushSync();
        return log.Count(level, needle);
    }
    WeatherParamKit::WthLog log;
};

std::filesystem::path WriteTemp(const char* name, const std::string& text)
{
    const std::filesystem::path path = Dia::Testing::TempDir() / name;
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
    return path;
}

std::string JsonEscape(const std::string& s)
{
    std::string r;
    for (char c : s) { if (c == '\\') { r += "\\\\"; } else { r += c; } }
    return r;
}
}

TEST(WeatherModuleConfig, SpinupWeeksAcceptsTheWholeRangeAndDefaultsTo52)
{
    const ConfigCase cases[] = {
        { "", true, 52 }, { "{}", true, 52 }, { "{\"spinup_weeks\":0}", true, 0 }, { "{\"spinup_weeks\":1}", true, 1 },
        { "{\"spinup_weeks\":52}", true, 52 }, { "{\"spinup_weeks\":520}", true, 520 },
        { "{\"spinup_weeks\":13.0}", true, 13 },
    };
    for (const ConfigCase& c : cases)
    {
        WeatherProbe module(StringCRC("WeatherModule"));
        module.CallConfigure(c.json);
        EXPECT_TRUE(module.ConfigOk()) << c.json;
        EXPECT_EQ(c.weeks, module.ConfiguredSpinupWeeks()) << c.json;
    }
}

TEST(WeatherModuleConfig, SpinupWeeksOutOfRangeOrNonIntegerIsAConfigErrorNamingTheKey)
{
    const char* bad[] = { "{\"spinup_weeks\":-1}", "{\"spinup_weeks\":521}", "{\"spinup_weeks\":1000000}",
                          "{\"spinup_weeks\":52.5}", "{\"spinup_weeks\":\"52\"}", "{\"spinup_weeks\":null}",
                          "{\"spinup_weeks\":true}", "{\"spinup_weeks\":[52]}" };
    for (const char* json : bad)
    {
        LogCapture logs;
        WeatherProbe module(StringCRC("WeatherModule"));
        module.CallConfigure(json);
        EXPECT_FALSE(module.ConfigOk()) << json;
        EXPECT_EQ("spinup_weeks", module.ConfigErrorKey()) << json;
        EXPECT_FALSE(module.ConfigErrorReason().empty()) << json;
        EXPECT_GE(logs.Count(LogLevel::kError, "spinup_weeks"), 1u) << json;
    }
}

TEST(WeatherModuleConfig, ConfigErrorStopsTheModuleStartingAndRegistersNothing)
{
    WsTest::Harness h(WsTest::Config("weather", 7, true));
    WeatherProbe module(StringCRC("WeatherModule"));
    CoW::WeatherModule::TestHosts hosts;
    hosts.worldStep = &h.module;
    module.UseTestHosts(hosts);
    module.CallConfigure("{\"spinup_weeks\":9999}");
    EXPECT_EQ(StartResult::kFailed, module.CallStart());
    WsTest::FakeStepStage probeStage{ StringCRC("weather"), *new WsTest::CallLog() };
    EXPECT_TRUE(h.module.RegisterStage(StringCRC("weather"), probeStage));   // the id is still free
    h.module.UnregisterStage(StringCRC("weather"));
}

TEST(WeatherModuleConfig, MalformedOrWrongTypedKeysAreConfigErrors)
{
    struct Bad { const char* json; const char* key; };
    const Bad cases[] = {
        { "[1,2]", "config" }, { "{\"sidecar\":5}", "sidecar" }, { "{\"sidecar\":\"\"}", "sidecar" },
        { "{\"packs\":\"a\"}", "packs" }, { "{\"packs\":[5]}", "packs" }, { "{\"packs\":[\"\"]}", "packs" },
    };
    for (const Bad& c : cases)
    {
        WeatherProbe module(StringCRC("WeatherModule"));
        module.CallConfigure(c.json);
        EXPECT_FALSE(module.ConfigOk()) << c.json;
        EXPECT_EQ(c.key, module.ConfigErrorKey()) << c.json;
    }
}

TEST(WeatherModuleConfig, ClimateBlockIsParsedIntoTheClimateConfig)
{
    // Climate cycles are built (F8): the block is parsed, no longer ignored. The deeper cases live in TestClimateCyclesSpinup.cpp.
    WeatherProbe module(StringCRC("WeatherModule"));
    module.CallConfigure("{\"climate\":{\"file\":\"x.json\",\"start\":\"warm\"},\"spinup_weeks\":10}");
    EXPECT_TRUE(module.ConfigOk());
    EXPECT_TRUE(module.GetClimateConfig().present);
    EXPECT_STREQ("x.json", module.GetClimateConfig().file.AsCStr());
    EXPECT_TRUE(module.GetClimateConfig().hasStart);
    EXPECT_EQ(10u, module.ConfiguredSpinupWeeks());
}

TEST(WeatherModuleConfig, ConfiguredSpinupWeeksDrivesTheSpinUpLength)
{
    for (uint32_t weeks : { 0u, 2u, 7u })
    {
        ModuleRig rig;
        rig.module.CallConfigure((std::string("{\"spinup_weeks\":") + std::to_string(weeks) + "}").c_str());
        uint32_t seen = 0;
        rig.module.GetStage().SetSpinUpWeekObserver([&](uint32_t) { ++seen; });
        ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
        rig.Announce(3);
        EXPECT_TRUE(rig.module.GetStage().IsReadyForRevision(3)) << weeks;
        EXPECT_EQ(weeks, seen);
        rig.module.CallStop();
    }
}

TEST(WeatherModuleConfig, SidecarPathFromConfigBuildsTheProductionSourceAndLoadsParameters)
{
    const std::filesystem::path sidecar = WriteTemp("cow_weather_cfg_sidecar.json", WeatherParamKit::SidecarText());
    ModuleRig rig;
    rig.module.CallConfigure(("{\"sidecar\":\"" + JsonEscape(sidecar.string()) + "\"}").c_str());
    ASSERT_TRUE(rig.module.ConfigOk());
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    EXPECT_TRUE(rig.module.GetStage().Parameters().IsLoaded());
    EXPECT_EQ(HealthStatus::kOK, rig.module.GetStage().GetHealth().status);
    rig.module.CallStop();
    std::filesystem::remove(sidecar);
}

TEST(WeatherModuleConfig, UnreadableConfiguredSidecarIsFailingAndNeverReady)
{
    ModuleRig rig;
    rig.module.CallConfigure("{\"sidecar\":\"Z:/definitely/not/here/weather.json\"}");
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());   // the module starts; the stage is Failing
    EXPECT_EQ(HealthStatus::kFailing, rig.module.GetStage().GetHealth().status);
    rig.Announce(1);
    EXPECT_FALSE(rig.module.GetStage().IsReady());
    rig.module.CallStop();
}

TEST(WeatherModuleConfig, InlinePackAndPackFileFromConfigAreApplied)
{
    const std::filesystem::path sidecar = WriteTemp("cow_weather_cfg_sidecar2.json", WeatherParamKit::SidecarText());
    const std::filesystem::path pack = WriteTemp(
        "cow_weather_cfg_pack.json", "{\"format\":\"draoi.weather_params\",\"version\":1,\"solar.cloud_albedo\":0.55}");
    ModuleRig rig;
    // Later packs win: the inline 0.45 is overridden by the file's 0.55.
    rig.module.CallConfigure(("{\"sidecar\":\"" + JsonEscape(sidecar.string())
                              + "\",\"packs\":[{\"format\":\"draoi.weather_params\",\"version\":1,\"solar.cloud_albedo\":0.45}, \""
                              + JsonEscape(pack.string()) + "\"]}").c_str());
    ASSERT_TRUE(rig.module.ConfigOk());
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    ASSERT_TRUE(rig.module.GetStage().Parameters().IsLoaded());
    EXPECT_EQ(HealthStatus::kOK, rig.module.GetStage().GetHealth().status);
    Draoi::HexWorld::Weather::WeatherParameters p;
    rig.module.GetStage().Parameters().Snapshot(p);
    EXPECT_FLOAT_EQ(0.55f, p.cloudAlbedo);
    rig.module.CallStop();
    std::filesystem::remove(sidecar);
    std::filesystem::remove(pack);
}

TEST(WeatherModuleConfig, UnreadablePackFileFailsTheStage)
{
    const std::filesystem::path sidecar = WriteTemp("cow_weather_cfg_sidecar3.json", WeatherParamKit::SidecarText());
    ModuleRig rig;
    rig.module.CallConfigure(("{\"sidecar\":\"" + JsonEscape(sidecar.string()) + "\",\"packs\":[\"Z:/nope/pack.json\"]}").c_str());
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    EXPECT_EQ(HealthStatus::kFailing, rig.module.GetStage().GetHealth().status);
    EXPECT_EQ(StringCRC("packs"), rig.module.GetStage().GetHealth().reason);
    rig.module.CallStop();
    std::filesystem::remove(sidecar);
}

// ---- Lifecycle: AC 29 (enter, exit, enter) ------------------------------------------------------------------------

TEST(WeatherModuleLifecycle, NothingFromTheFirstVisitSurvivesExitAndReenter)
{
    ModuleRig rig;
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    ASSERT_TRUE(rig.module.GetStage().IsReadyForRevision(5));
    ASSERT_TRUE(rig.module.QueueClearWindOverrides());
    ASSERT_TRUE(rig.module.QueueReload());
    EXPECT_EQ(2u, rig.module.GetStage().QueueCount());
    const uint32_t visit1 = rig.module.GetStage().VisitGeneration();

    rig.module.CallStop();
    // Exit: unregistered (the id is free again), sims gone, queue empty.
    WsTest::FakeStepStage probeStage{ StringCRC("weather"), *new WsTest::CallLog() };
    EXPECT_TRUE(rig.harness.module.RegisterStage(StringCRC("weather"), probeStage));
    rig.harness.module.UnregisterStage(StringCRC("weather"));
    EXPECT_FALSE(rig.module.GetStage().IsReady());
    EXPECT_EQ(0u, rig.module.GetStage().QueueCount());
    EXPECT_EQ(0u, rig.module.GetStage().GetSnapshot().cellCount);

    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    EXPECT_GT(rig.module.GetStage().VisitGeneration(), visit1);
    EXPECT_FALSE(rig.module.GetStage().IsReady());
    EXPECT_FALSE(rig.module.GetStage().IsReadyForRevision(5));
    EXPECT_EQ(0u, rig.module.GetStage().QueueCount());
    EXPECT_EQ(0u, rig.module.GetStage().GetSnapshot().cellCount);
    EXPECT_FALSE(rig.harness.module.RegisterStage(StringCRC("weather"), probeStage));   // registered again by the new visit
    rig.module.CallStop();
}

TEST(WeatherModuleLifecycle, ASpinUpJobFinishingAfterExitIsDiscardedByTheNextVisit)
{
    ModuleRig rig;
    rig.module.GetStage().SetLaunchMode(CoW::Weather::WeatherStage::LaunchMode::kManual);
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    ASSERT_EQ(1u, rig.module.GetStage().QueuedJobCount());   // the job has not run yet
    rig.module.CallStop();

    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.module.GetStage().RunNextJob();   // the first visit's job finishes now, in the second visit
    rig.module.GetStage().Update();
    rig.module.GetStage().Update();
    EXPECT_FALSE(rig.module.GetStage().IsReadyForRevision(5));
    EXPECT_FALSE(rig.module.GetStage().IsReady());
    EXPECT_EQ(0u, rig.module.GetStage().GetSnapshot().cellCount);
    EXPECT_EQ(0u, rig.weatherUpdated);

    // A world announced in the new visit spins up normally.
    rig.module.GetStage().SetLaunchMode(CoW::Weather::WeatherStage::LaunchMode::kSynchronous);
    rig.Announce(6);
    EXPECT_TRUE(rig.module.GetStage().IsReadyForRevision(6));
    rig.module.CallStop();
}

TEST(WeatherModuleLifecycle, RepeatedEnterExitCyclesStayClean)
{
    ModuleRig rig;
    for (uint32_t visit = 0; visit < 4; ++visit)
    {
        ASSERT_EQ(StartResult::kReady, rig.module.CallStart()) << visit;
        rig.Announce(visit + 1);
        EXPECT_TRUE(rig.module.GetStage().IsReadyForRevision(visit + 1)) << visit;
        rig.module.CallStop();
        EXPECT_FALSE(rig.module.GetStage().IsReady()) << visit;
    }
    EXPECT_EQ(rig.hold.holds, rig.hold.releases);
}

// ---- AC 30: DoStop during a running spin-up cancels and joins -----------------------------------------------------

TEST(WeatherModuleLifecycle, DoStopDuringARunningSpinUpCancelsAndJoinsWithoutCrash)
{
    ModuleRig rig;
    rig.module.CallConfigure("{\"spinup_weeks\":520}");
    rig.module.GetStage().SetLaunchMode(CoW::Weather::WeatherStage::LaunchMode::kThread);
    std::atomic<uint32_t> weeksRun{ 0 };
    std::atomic<bool> started{ false };
    rig.module.GetStage().SetSpinUpWeekObserver([&](uint32_t) {
        ++weeksRun;
        started = true;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));   // keeps the job running long enough to stop it
    });
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    CoW::WorldGenerationComplete msg;
    msg.worldRevision = 5;
    ASSERT_TRUE(rig.bus.Broadcast(msg));
    rig.bus.Update();
    for (int i = 0; i < 2000 && !started.load(); ++i) { std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
    ASSERT_TRUE(started.load());

    rig.module.CallStop();   // cancels and joins
    const uint32_t atStop = weeksRun.load();
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    EXPECT_EQ(atStop, weeksRun.load());   // the job is gone: nothing runs after Stop returns
    EXPECT_LT(atStop, 520u);
    EXPECT_FALSE(rig.module.GetStage().IsReady());
    EXPECT_EQ(0u, rig.weatherUpdated);
}

// ---- Observability: spin-up and world logs ------------------------------------------------------------------------

TEST(WeatherModuleObservability, WorldAnnounceAndSpinUpStartAndFinishAreLoggedOnWth)
{
    LogCapture logs;
    ModuleRig rig;
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    EXPECT_EQ(1u, logs.Count(LogLevel::kInfo, "world 5 announced"));
    EXPECT_EQ(1u, logs.Count(LogLevel::kInfo, "spin-up start for world 5"));
    EXPECT_EQ(1u, logs.Count(LogLevel::kInfo, "spin-up finished for world 5"));
    rig.module.CallStop();
}

// ---- Health vocabulary: Degraded / Failing, never the other word --------------------------------------------------

TEST(WeatherModuleHealth, NoWeatherSourceOrTestUsesTheForbiddenHealthWord)
{
    const std::string needle = std::string("Un") + "healthy";
    std::error_code ec;
    std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
    std::filesystem::path root;
    while (!dir.empty())
    {
        if (std::filesystem::is_directory(dir / "Cluiche/CoW/Shared/Weather", ec)) { root = dir; break; }
        const std::filesystem::path parent = dir.parent_path();
        if (parent == dir) { break; }
        dir = parent;
    }
    ASSERT_FALSE(root.empty());
    const std::filesystem::path dirs[] = { root / "Cluiche/CoW/Shared/Weather", root / "Cluiche/CoW/Modules/Weather",
                                           root / "Cluiche/CoW/Tests/Weather", root / "Draoi/HexWorld/DraoiHexWorldWeather" };
    unsigned scanned = 0;
    for (const auto& d : dirs)
    {
        for (const auto& entry : std::filesystem::recursive_directory_iterator(d, ec))
        {
            if (!entry.is_regular_file()) { continue; }
            std::ifstream in(entry.path(), std::ios::binary);
            std::stringstream ss;
            ss << in.rdbuf();
            ++scanned;
            EXPECT_EQ(std::string::npos, ss.str().find(needle)) << entry.path().string();
        }
    }
    EXPECT_GT(scanned, 10u);
}

// ---- Task 5b: dev-build sidecar watch queues a reload (applied at Capture) ---------------------------------------------

namespace
{
void Touch(const std::filesystem::path& path, int hoursAhead)
{
    std::filesystem::last_write_time(path, std::filesystem::file_time_type::clock::now() + std::chrono::hours(hoursAhead));
}
}

TEST(WeatherModuleDevReload, FileChangeQueuesExactlyOneReloadAppliedAtCaptureAndStopUnwatches)
{
    ModuleRig rig;
    const std::filesystem::path path = WriteTemp("weather_dev_reload_sidecar.json", WeatherParamKit::SidecarText());
    rig.module.CallConfigure(("{\"sidecar\":\"" + JsonEscape(path.string()) + "\",\"dev_reload\":true}").c_str());
    ASSERT_TRUE(rig.module.ConfigOk());
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    EXPECT_EQ(1u, rig.module.SidecarWatchCount());
    rig.Announce(1);
    CoW::Weather::WeatherStage& stage = rig.module.GetStage();
    ASSERT_TRUE(stage.IsReadyForRevision(1));

    rig.module.CallUpdate();   // no change yet
    EXPECT_EQ(0u, stage.QueueCount());

    Json::Value doc = WeatherParamKit::ParseJson(WeatherParamKit::SidecarText());
    doc["entries"][1]["default"] = 0.5;
    WriteTemp("weather_dev_reload_sidecar.json", WeatherParamKit::DumpJson(doc));
    Touch(path, 1);
    const uint64_t hashBefore = stage.ParametersHash();
    rig.module.CallUpdate();
    EXPECT_EQ(1u, stage.QueueCount());
    rig.module.CallUpdate();   // same mtime: no second event
    EXPECT_EQ(1u, stage.QueueCount());
    EXPECT_EQ(hashBefore, stage.ParametersHash());   // applied at Capture only

    Dia::ParallelExecutor::SerialExecutor exec;
    stage.Capture(static_cast<Dia::DeferredStep::StepKey>(0));
    stage.Run(exec);
    stage.Commit();
    EXPECT_NE(hashBefore, stage.ParametersHash());
    EXPECT_EQ(0u, stage.QueueCount());

    rig.module.CallStop();
    EXPECT_EQ(0u, rig.module.SidecarWatchCount());
    Touch(path, 2);
    rig.module.CallUpdate();
    EXPECT_EQ(0u, stage.QueueCount());
    std::filesystem::remove(path);
}

TEST(WeatherModuleDevReload, KindsFilesAreWatchedAndATouchQueuesExactlyOneKindsReload)
{
    ModuleRig rig;
    const std::filesystem::path path = WriteTemp("weather_dev_reload_sidecar3.json", WeatherParamKit::SidecarText());
    const std::filesystem::path kinds = WriteTemp("weather_dev_reload_kinds.json", "{}");
    const std::filesystem::path kindsSide = WriteTemp("weather_dev_reload_kinds_schema.json", "{}");
    rig.module.SetInfluenceKindPaths(kinds.string(), kindsSide.string());
    rig.module.CallConfigure(("{\"sidecar\":\"" + JsonEscape(path.string()) + "\",\"dev_reload\":true}").c_str());
    ASSERT_TRUE(rig.module.ConfigOk());
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    EXPECT_EQ(3u, rig.module.SidecarWatchCount());   // the params sidecar plus the two kinds files
    CoW::Weather::WeatherStage& stage = rig.module.GetStage();

    rig.module.CallUpdate();
    EXPECT_EQ(0u, stage.QueueCount());
    Touch(kinds, 1);
    rig.module.CallUpdate();
    EXPECT_EQ(1u, stage.QueueCount());
    rig.module.CallUpdate();   // same mtime: no second event
    EXPECT_EQ(1u, stage.QueueCount());
    Touch(kindsSide, 1);
    rig.module.CallUpdate();
    EXPECT_EQ(2u, stage.QueueCount());

    rig.module.CallStop();
    EXPECT_EQ(0u, rig.module.SidecarWatchCount());
    std::filesystem::remove(path);
    std::filesystem::remove(kinds);
    std::filesystem::remove(kindsSide);
}

TEST(WeatherModuleDevReload, NoKindsPathsMeansNoKindsWatchInTestHosts)
{
    ModuleRig rig;
    const std::filesystem::path path = WriteTemp("weather_dev_reload_sidecar4.json", WeatherParamKit::SidecarText());
    rig.module.CallConfigure(("{\"sidecar\":\"" + JsonEscape(path.string()) + "\",\"dev_reload\":true}").c_str());
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    EXPECT_EQ(1u, rig.module.SidecarWatchCount());   // the params sidecar only
    rig.module.CallStop();
    std::filesystem::remove(path);
}

TEST(WeatherModuleDevReload, DisabledByDefaultInTestHostsAndConfigMustBeABool)
{
    ModuleRig rig;
    const std::filesystem::path path = WriteTemp("weather_dev_reload_sidecar2.json", WeatherParamKit::SidecarText());
    rig.module.CallConfigure(("{\"sidecar\":\"" + JsonEscape(path.string()) + "\"}").c_str());
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    EXPECT_EQ(0u, rig.module.SidecarWatchCount());
    rig.module.CallStop();
    std::filesystem::remove(path);

    WeatherProbe bad(StringCRC("WeatherModule"));
    bad.CallConfigure("{\"dev_reload\":\"yes\"}");
    EXPECT_FALSE(bad.ConfigOk());
    EXPECT_EQ("dev_reload", bad.ConfigErrorKey());
}

// Feature 9 row 7b: the module forwards the stage's influence book as a preview source (weather-influence AC 51a).
TEST(WeatherModule, InfluencePreviewSourceIsStableAndEmptyBeforeAnyWorld)
{
    WeatherProbe module(StringCRC("WeatherModule"));
    const Draoi::HexWorld::Weather::IInfluencePreviewSource& first = module.GetInfluencePreviewSource();
    const Draoi::HexWorld::Weather::IInfluencePreviewSource& second = module.GetInfluencePreviewSource();
    EXPECT_EQ(&first, &second);
    EXPECT_EQ(first.GetCount(), 0u);
}

// ---- Feature 9 row 13: the module owns SmoothedWeather and InfluencePreview, bound at commit --------------------------

namespace
{
class KindText : public CoW::Weather::IWeatherSidecarSource
{
public:
    explicit KindText(const char* t) : text(t) {}
    bool Read(std::string& out, std::string&) override { out = text; return true; }
    const char* text;
};

const char* kSmoothKinds =
    "{\"format\":\"draoi.weather_influence_kinds\",\"version\":1,\"kinds\":["
    "{\"id\":\"storm\",\"name\":\"Storm\",\"mode\":\"impulse\",\"pressure\":-0.3,\"moisture\":0.2}]}";
const char* kSmoothKindsSidecar =
    "{\"format\":\"dia.value_schema\",\"version\":1,\"for\":\"draoi.weather_influence_kinds\",\"entries\":["
    "{\"key\":\"kinds[].pressure\",\"min\":-0.5,\"max\":0.5,\"default\":0.0},"
    "{\"key\":\"kinds[].temperature\",\"min\":-0.5,\"max\":0.5,\"default\":0.0},"
    "{\"key\":\"kinds[].moisture\",\"min\":-0.5,\"max\":0.5,\"default\":0.0},"
    "{\"key\":\"kinds[].water\",\"min\":-1.0,\"max\":1.0,\"default\":0.0}]}";

struct SmoothRig : ModuleRig
{
    void LoadKinds()
    {
        KindText data(kSmoothKinds), side(kSmoothKindsSidecar);
        EXPECT_TRUE(module.GetStage().LoadInfluenceKinds(data, side, "influence_kinds.json"));
    }
    void Step(uint32_t week)
    {
        module.GetStage().Capture(static_cast<Dia::DeferredStep::StepKey>(week * 7));
        module.GetStage().Run(exec);
        module.GetStage().Commit();
    }
    std::vector<float> CommittedTemperature()
    {
        std::vector<float> v;
        const auto snap = module.GetStage().GetSnapshot();
        for (uint32_t i = 0; i < snap.cellCount; ++i) { v.push_back(snap.fields->temperature[i]); }
        return v;
    }
    std::vector<float> SmoothedTemperature(float t)
    {
        std::vector<float> v;
        const uint32_t count = module.GetSmoothed().IsBound() ? 30u : 0u;
        for (uint32_t i = 0; i < count; ++i) { v.push_back(module.GetSmoothed().Sample(i, t).temperature); }
        return v;
    }
    Dia::ParallelExecutor::SerialExecutor exec;
};
}

TEST(WeatherModuleSmoothing, IsUnboundBeforeTheFirstWorldAndAfterStop)
{
    SmoothRig rig;
    EXPECT_FALSE(rig.module.GetSmoothed().IsBound());
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    rig.module.CallUpdate();
    EXPECT_FALSE(rig.module.GetSmoothed().IsBound());
    rig.Announce(5);
    rig.module.CallUpdate();
    EXPECT_TRUE(rig.module.GetSmoothed().IsBound());
    rig.module.CallStop();
    EXPECT_FALSE(rig.module.GetSmoothed().IsBound());
}

TEST(WeatherModuleSmoothing, CommitBindsPreviousAndCommittedWithTheCommitDay)
{
    SmoothRig rig;
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    rig.module.CallUpdate();
    const std::vector<float> spun = rig.CommittedTemperature();
    rig.Step(1);   // commit 1: previous is the spun-up state, committed the first step
    const std::vector<float> first = rig.CommittedTemperature();
    EXPECT_EQ(7u, rig.module.GetSmoothed().GetCommitDay());
    EXPECT_EQ(spun, rig.SmoothedTemperature(0.0f));
    EXPECT_EQ(first, rig.SmoothedTemperature(1.0f));
    rig.Step(2);   // commit 2: previous is commit 1's state
    EXPECT_EQ(14u, rig.module.GetSmoothed().GetCommitDay());
    EXPECT_EQ(first, rig.SmoothedTemperature(0.0f));
    EXPECT_EQ(rig.CommittedTemperature(), rig.SmoothedTemperature(1.0f));
    rig.module.CallStop();
}

TEST(WeatherModuleSmoothing, BothViewsStayUnchangedUntilTheNextCommit)
{
    SmoothRig rig;
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    rig.Step(1);
    rig.Step(2);
    const std::vector<float> before0 = rig.SmoothedTemperature(0.0f);
    const std::vector<float> before1 = rig.SmoothedTemperature(1.0f);
    // The next step captures and runs (the working copy changes) but does not commit.
    rig.module.GetStage().Capture(static_cast<Dia::DeferredStep::StepKey>(21));
    rig.module.GetStage().Run(rig.exec);
    rig.module.CallUpdate();
    EXPECT_EQ(before0, rig.SmoothedTemperature(0.0f));
    EXPECT_EQ(before1, rig.SmoothedTemperature(1.0f));
    rig.module.GetStage().Commit();
    EXPECT_EQ(before1, rig.SmoothedTemperature(0.0f));   // the rotation moved committed to previous
    rig.module.CallStop();
}

TEST(WeatherModuleSmoothing, FadeLengthComesFromTheLatchedParameters)
{
    SmoothRig rig;
    Draoi::HexWorld::Weather::WeatherParameters p = Draoi::HexWorld::Weather::Testing::MakeTestParams();
    p.influencePreviewFadeDays = 2.5f;
    rig.module.GetStage().SetParameters(p);
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    rig.Step(1);
    EXPECT_FLOAT_EQ(2.5f, rig.module.GetPreview().GetFadeInDays());
    rig.module.CallStop();
}

TEST(WeatherModuleSmoothing, PreviewIsClearedOnASaveLoad)
{
    SmoothRig rig;
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    rig.LoadKinds();
    rig.Announce(5);
    rig.Step(1);
    ASSERT_TRUE(rig.module.AddInfluence(Draoi::HexWorld::Weather::Testing::MakeCircleDesc("storm", 10, 2, 0.5f, 4)).Ok());
    rig.module.UpdatePreview(7, 0.5f);
    ASSERT_EQ(1u, rig.module.GetPreview().GetActiveCount());
    rig.module.GetStage().ClearInfluencesForLoad();   // what the save participant's Deserialize calls first
    rig.module.CallUpdate();
    EXPECT_EQ(0u, rig.module.GetPreview().GetActiveCount());
    EXPECT_TRUE(rig.module.GetSmoothed().IsBound());
    rig.module.CallStop();
}

TEST(WeatherModuleSmoothing, PreviewAndBindingAreClearedOnAWorldChange)
{
    SmoothRig rig;
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    rig.LoadKinds();
    rig.Announce(5);
    rig.Step(1);
    ASSERT_TRUE(rig.module.AddInfluence(Draoi::HexWorld::Weather::Testing::MakeCircleDesc("storm", 10, 2, 0.5f, 4)).Ok());
    rig.module.UpdatePreview(7, 0.5f);
    ASSERT_EQ(1u, rig.module.GetPreview().GetActiveCount());
    rig.Announce(6);   // a new world: the old binding and previews are dropped at once
    EXPECT_EQ(0u, rig.module.GetPreview().GetActiveCount());
    EXPECT_FALSE(rig.module.GetSmoothed().IsBound());
    rig.module.CallUpdate();   // the new world's sim exists: bound again
    EXPECT_TRUE(rig.module.GetSmoothed().IsBound());
    CoW::WorldGenerationFailed failed;
    ASSERT_TRUE(rig.bus.Broadcast(failed));
    rig.bus.Update();
    EXPECT_FALSE(rig.module.GetSmoothed().IsBound());
    rig.module.CallStop();
}

// ---- Feature 9 row 16: preview gauge, late-commit warning, preview-dropped Info and the stats accessor -----------------

namespace
{
double PreviewGauge()
{
    Dia::Observation::Metric::Gauge* g = Dia::Observation::Metric::MetricRegistry::Instance().FindGauge(StringCRC("cow.weather.preview_active"));
    return g != nullptr ? g->Value() : -1.0;
}
}

TEST(WeatherModuleSmoothing, PreviewActiveGaugeIsWrittenOncePerAppliedStep)
{
    SmoothRig rig;
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    rig.LoadKinds();
    rig.Announce(5);
    rig.Step(1);
    EXPECT_EQ(0.0, PreviewGauge());
    const auto added = rig.module.AddInfluence(Draoi::HexWorld::Weather::Testing::MakeCircleDesc("storm", 10, 2, 0.5f, 4));
    ASSERT_TRUE(added.Ok());
    rig.module.UpdatePreview(7, 0.5f);
    EXPECT_EQ(0.0, PreviewGauge());   // frames do not write it; only an applied step does
    rig.Step(2);
    EXPECT_EQ(1.0, PreviewGauge());
    ASSERT_TRUE(rig.module.RemoveInfluence(added.id));
    rig.module.UpdatePreview(14, 0.0f);
    rig.Step(3);
    EXPECT_EQ(0.0, PreviewGauge());
    rig.module.CallStop();
}

TEST(WeatherModuleSmoothing, LateCommitWarnsOncePerCommitWhenTIsClampedByMoreThanADay)
{
    LogCapture capture;
    SmoothRig rig;
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    rig.Step(1);   // commit day 7
    rig.module.UpdatePreview(14, 0.0f);   // t = 1 exactly: not late
    rig.module.UpdatePreview(15, 0.0f);   // exactly a day over: not more than a day
    EXPECT_EQ(0u, capture.Count(LogLevel::kWarning, "smoothing t clamped"));
    rig.module.UpdatePreview(16, 0.5f);
    rig.module.UpdatePreview(17, 0.0f);
    EXPECT_EQ(1u, capture.Count(LogLevel::kWarning, "smoothing t clamped"));
    rig.Step(2);   // a new commit re-arms it
    rig.module.UpdatePreview(30, 0.0f);
    EXPECT_EQ(2u, capture.Count(LogLevel::kWarning, "smoothing t clamped"));
    rig.module.CallStop();
}

TEST(WeatherModuleSmoothing, PendingInfluenceDroppedBeforeLandingLogsOneInfoOnWth)
{
    LogCapture capture;
    SmoothRig rig;
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    rig.LoadKinds();
    rig.Announce(5);
    rig.Step(1);
    const auto added = rig.module.AddInfluence(Draoi::HexWorld::Weather::Testing::MakeCircleDesc("storm", 10, 2, 0.5f, 4));
    ASSERT_TRUE(added.Ok());
    rig.module.UpdatePreview(8, 0.0f);
    ASSERT_EQ(1u, rig.module.GetPreview().GetActiveCount());
    EXPECT_EQ(0u, capture.Count(LogLevel::kInfo, "preview dropped"));
    ASSERT_TRUE(rig.module.RemoveInfluence(added.id));   // gone while still pending
    rig.module.UpdatePreview(9, 0.0f);
    rig.module.UpdatePreview(10, 0.0f);
    EXPECT_EQ(1u, capture.Count(LogLevel::kInfo, "preview dropped"));
    EXPECT_EQ(0u, rig.module.GetPreview().GetActiveCount());
    rig.module.CallStop();
}

TEST(WeatherModuleSmoothing, SmoothingStatsReportCommitDayTAndPreviewCount)
{
    SmoothRig rig;
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    rig.LoadKinds();
    EXPECT_EQ(0u, rig.module.GetSmoothingStats().previewCount);
    rig.Announce(5);
    rig.Step(1);
    ASSERT_TRUE(rig.module.AddInfluence(Draoi::HexWorld::Weather::Testing::MakeCircleDesc("storm", 10, 2, 0.5f, 4)).Ok());
    rig.module.UpdatePreview(10, 0.5f);   // 3.5 days after commit day 7
    const auto stats = rig.module.GetSmoothingStats();
    EXPECT_EQ(7u, stats.commitDay);
    EXPECT_FLOAT_EQ(0.5f, stats.t);
    EXPECT_EQ(1u, stats.previewCount);
    rig.module.CallStop();
    const auto stopped = rig.module.GetSmoothingStats();
    EXPECT_EQ(0u, stopped.commitDay);
    EXPECT_EQ(0u, stopped.previewCount);
}

// ---- A4 amendment 5: committed-week summaries on the world blackboard (WorldStepModule owns the board) -----------------

namespace
{
using CoW::WeatherBoardKeys::kClimatePhase;
using CoW::WeatherBoardKeys::kDrought;
using CoW::WeatherBoardKeys::kDroughtRegions;
using CoW::WeatherBoardKeys::kSeason;

std::string ReadAssetText(const char* rel)
{
    std::error_code ec;
    std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
    while (!dir.empty())
    {
        const std::filesystem::path candidate = dir / rel;
        if (std::filesystem::is_regular_file(candidate, ec))
        {
            std::ifstream in(candidate, std::ios::binary);
            std::stringstream ss;
            ss << in.rdbuf();
            return ss.str();
        }
        const std::filesystem::path parent = dir.parent_path();
        if (parent == dir) { break; }
        dir = parent;
    }
    ADD_FAILURE() << "not found: " << rel;
    return std::string();
}

// Counts changes per key: the "with a reader" half of the committed-values check.
class CountingReader : public Dia::Blackboard::IBlackboardObserver
{
public:
    StringCRC GetId() const override { return StringCRC("WeatherBoardReader"); }
    void OnSlotRegistered(StringCRC) override { ++registered; }
    void OnSlotUnregistered(StringCRC) override { ++unregistered; }
    void OnSlotChanged(StringCRC) override { ++changed; }
    uint32_t registered = 0, unregistered = 0, changed = 0;
};

struct BoardRig : SmoothRig
{
    BoardRig() : dataText(ReadAssetText("Cluiche/Assets/CoW/Global/Weather/climate_cycles.json")),
                 sidecarText(ReadAssetText("Cluiche/Assets/CoW/Global/Weather/climate_cycles.schema.json")),
                 climateData(dataText.c_str()), climateSidecar(sidecarText.c_str()) {}
    void StartWithClimate()
    {
        ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, module.CallStart());
        ASSERT_EQ(Draoi::HexWorld::Weather::ClimateCycleLoadStatus::Loaded,
                  module.GetStage().LoadClimateCycles(climateData, climateSidecar, "climate_cycles.json"));
    }
    Dia::Blackboard::Blackboard& Board() { return harness.module.GetWorldBoard(); }
    bool AnyKey() { return Board().Has(kSeason) || Board().Has(kClimatePhase) || Board().Has(kDrought) || Board().Has(kDroughtRegions); }
    // Hand formula of the first cycle's phase: ((day + phaseDays) mod period) / period.
    float ExpectedPhase(uint64_t day)
    {
        const uint32_t period = module.GetStage().GetClimate().GetPeriodDays(0);
        const uint32_t offset = module.GetStage().GetClimate().GetPhaseState(0).phaseDays;
        return static_cast<float>(static_cast<double>((day + offset) % period) / static_cast<double>(period));
    }
    std::string dataText;
    std::string sidecarText;
    KindText climateData;
    KindText climateSidecar;
};
}

TEST(WeatherModuleBoard, SeasonClimatePhaseAndDroughtFlagsAreWrittenAtEachAppliedStep)
{
    BoardRig rig;
    rig.StartWithClimate();
    rig.Announce(5);
    EXPECT_FALSE(rig.AnyKey());   // spin-up publishes nothing
    rig.Step(1);                  // day 7, season 0
    ASSERT_TRUE(rig.Board().Has(kSeason));
    EXPECT_EQ(0, rig.Board().Get<int32_t>(kSeason));
    EXPECT_FLOAT_EQ(rig.ExpectedPhase(7), rig.Board().Get<float>(kClimatePhase));
    EXPECT_FALSE(rig.Board().Get<bool>(kDrought));
    EXPECT_EQ(0, rig.Board().Get<int32_t>(kDroughtRegions));
    rig.Step(14);                 // day 98: 98 / 91 = season 1
    EXPECT_EQ(1, rig.Board().Get<int32_t>(kSeason));
    EXPECT_FLOAT_EQ(rig.ExpectedPhase(98), rig.Board().Get<float>(kClimatePhase));
    EXPECT_NE(rig.ExpectedPhase(7), rig.ExpectedPhase(98));
    rig.Step(27);                 // day 189: season 2
    EXPECT_EQ(2, rig.Board().Get<int32_t>(kSeason));
    rig.Step(40);                 // day 280: season 3
    EXPECT_EQ(3, rig.Board().Get<int32_t>(kSeason));
    rig.Step(53);                 // day 371: season 4 wraps to 0
    EXPECT_EQ(0, rig.Board().Get<int32_t>(kSeason));
    rig.module.CallStop();
}

TEST(WeatherModuleBoard, WithNoClimateCyclesThePhaseIsZero)
{
    BoardRig rig;
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    rig.Step(14);
    EXPECT_FLOAT_EQ(0.0f, rig.Board().Get<float>(kClimatePhase));
    EXPECT_EQ(1, rig.Board().Get<int32_t>(kSeason));
    rig.module.CallStop();
}

TEST(WeatherModuleBoard, ValuesAreTheCommittedWeeksNotTheSmoothedOnesWithAndWithoutAReader)
{
    BoardRig rig;
    rig.StartWithClimate();
    rig.Announce(5);
    rig.Step(1);
    CountingReader reader;
    rig.Board().AddObserver(reader);
    rig.Step(14);   // previous = week 1, committed = week 14: the smoothed view at t 0.5 is a different state
    ASSERT_NE(rig.SmoothedTemperature(0.0f), rig.SmoothedTemperature(1.0f));
    EXPECT_NE(rig.CommittedTemperature(), rig.SmoothedTemperature(0.5f));
    rig.module.UpdatePreview(98 + 3, 0.5f);   // t = 0.5 inside the committed week
    EXPECT_EQ(1, rig.Board().Get<int32_t>(kSeason));   // week 14's season, not a blend with week 1's
    EXPECT_FLOAT_EQ(rig.ExpectedPhase(98), rig.Board().Get<float>(kClimatePhase));
    EXPECT_EQ(4u, reader.changed);   // the reader saw exactly one Set per key for that one applied step
    EXPECT_EQ(0u, reader.registered);   // the keys already existed from week 1
    rig.Board().RemoveObserver(reader);
    rig.module.CallStop();
}

TEST(WeatherModuleBoard, ADiscardedStepWritesNothing)
{
    BoardRig rig;
    rig.StartWithClimate();
    rig.Announce(5);
    rig.module.GetStage().Capture(static_cast<Dia::DeferredStep::StepKey>(98));
    rig.module.GetStage().Run(rig.exec);
    rig.Announce(6);   // a new world arrives before the commit: the step is discarded
    rig.module.GetStage().Commit();
    EXPECT_FALSE(rig.AnyKey());
    EXPECT_EQ(0u, rig.weatherUpdated);
    rig.module.CallStop();
}

TEST(WeatherModuleBoard, AWorldChangeAFailureAndStopClearTheKeysAndTheNextStepRewritesThem)
{
    BoardRig rig;
    rig.StartWithClimate();
    rig.Announce(5);
    rig.Step(14);
    ASSERT_TRUE(rig.Board().Has(kSeason));
    CountingReader reader;
    rig.Board().AddObserver(reader);
    rig.Announce(6);   // world change: the old world's summaries are stale
    EXPECT_FALSE(rig.AnyKey());
    EXPECT_EQ(4u, reader.unregistered);
    rig.Step(27);      // the new world's first applied step rewrites them
    EXPECT_EQ(2, rig.Board().Get<int32_t>(kSeason));
    CoW::WorldGenerationFailed failed;
    ASSERT_TRUE(rig.bus.Broadcast(failed));
    rig.bus.Update();
    EXPECT_FALSE(rig.AnyKey());
    rig.Announce(7);
    rig.Step(1);
    ASSERT_TRUE(rig.Board().Has(kSeason));
    rig.Board().RemoveObserver(reader);
    rig.module.CallStop();
    EXPECT_FALSE(rig.AnyKey());
}
