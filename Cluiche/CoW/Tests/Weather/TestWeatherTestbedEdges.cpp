// WeatherTestbed Stage & World plan row 26: edge pass over WeatherTestbedModule. Cases the per-row tests do not pin:
// a load racing a load, a hint naming a bundle that cannot load, a mode switch with nothing running, a card with no bundle,
// and a Failing weather module at start.
// Spec: docs/specs/applications/cow/systems/weathertestbed/stage-and-world.md (ACs 3, 9, 13, 14, 21, 24).
#include "pch.h"
#include <gtest/gtest.h>

#include <Testbeds/WeatherTestbed/WeatherTestbedModule.h>
#include <Testbeds/WeatherTestbed/IWeatherTestbedCommandSink.h>
#include <Testbeds/WeatherTestbed/Testing/FakeBundleLoader.h>
#include <Shared/Debug/Testing/FakeSimCommandHost.h>
#include <DiaCellLayers/Testing/LogCapture.h>
#include <World/Weather/WeatherModule.h>   // before anything that pulls windows.h
#include <DiaObservation/Metric/MetricRegistry.h>

#include <string>
#include <vector>

using namespace CoW;
using Dia::Core::StringCRC;
using Dia::Observation::Health::HealthStatus;

namespace
{
    class ModuleProbe : public WeatherTestbedModule
    {
    public:
        explicit ModuleProbe(const StringCRC& id) : WeatherTestbedModule(id) {}
        void CallStart() { DoStart(); }
        void CallStop() { DoStop(); }
        void CallUpdate()
        {
            Dia::SimTime::SimTimeContext ctx{ Dia::Core::TimeAbsolute::Zero(), Dia::Core::TimeRelative::Zero(), 0, 1.0f, false };
            DoUpdate(ctx);
        }
    };

    // A loader whose session hint names a fixed bundle.
    class HintedLoader : public Testing::FakeBundleLoader
    {
    public:
        std::string ResolveInitialBundle(const std::string& configured) override
        {
            return hint.empty() ? configured : hint;
        }
        std::string hint;
    };

    class FakeWorldStep : public IWeatherTestbedWorldStep
    {
    public:
        bool SetDeferred(bool deferred, const char**) override { mDeferred = deferred; return true; }
        bool IsDeferred() const override { return mDeferred; }
        bool IsIdle() const override { return true; }
    private:
        bool mDeferred = false;
    };

    class FakeSink : public IWeatherTestbedCommandSink
    {
    public:
        bool Post(const WeatherTestbedCardCommand& command, std::string*) override { posted.push_back(command); return true; }
        std::vector<WeatherTestbedCardCommand> posted;
    };

    WeatherTestbedBundleStatus Bundle(const char* id, uint32_t rev, uint64_t hash)
    {
        WeatherTestbedBundleStatus s;
        s.bundleId = id; s.size = "Small"; s.terrainHash = hash; s.revision = rev;
        return s;
    }

    struct Rig
    {
        HintedLoader loader;
        Debug::Testing::FakeSimCommandHost host;
        FakeWorldStep step;
        FakeSink sink;
        ModuleProbe module{ StringCRC("WeatherTestbedEdgesTest") };
        Rig()
        {
            loader.AddBundle(Bundle("coast_range", 3, 0xAAAA));
            loader.AddBundle(Bundle("dry_interior", 5, 0xBBBB));
            module.SetBundleLoader(&loader);
            module.SetCommandHost(&host);
            module.SetWorldStep(&step);
            module.SetCommandSink(&sink);
            module.SetWeatherReadyProbe([](uint32_t) { return true; });
            module.SetClockMs([]() { return 0.0; });
            Dia::Observation::Metric::MetricRegistry::Instance().Unregister(StringCRC("weather_testbed.world_ready_ms"));
        }
        ~Rig() { module.CallStop(); }
    };
}

// ---- Load while another load is in flight (AC 9) ----

TEST(WeatherTestbedEdges, ARefusedSecondLoadDoesNotDisturbTheLoadInFlight)
{
    Rig r;
    r.loader.pollsToComplete = 2;
    ASSERT_TRUE(r.module.LoadBundle("coast_range"));
    EXPECT_FALSE(r.module.LoadBundle("dry_interior"));
    EXPECT_FALSE(r.module.LoadBundle("coast_range"));   // even the same id is refused while in flight
    for (int i = 0; i < 6 && r.module.GetBundleState() != WeatherTestbedBundleState::kReady; ++i) { r.module.CallUpdate(); }
    ASSERT_EQ(r.module.GetBundleState(), WeatherTestbedBundleState::kReady);
    EXPECT_EQ(r.module.GetBundleStatus(), Bundle("coast_range", 3, 0xAAAA)) << "the in-flight load must complete as requested";
    EXPECT_EQ(r.module.GetRequestedBundleId(), "coast_range");
    EXPECT_EQ(r.loader.requestCount, 1u);
}

// ---- Unknown bundle id at module level (AC 9) ----

TEST(WeatherTestbedEdges, UnknownIdKeepsThePreviousBundleReportedAndLoadsAgainAfterwards)
{
    Rig r;
    ASSERT_TRUE(r.module.LoadBundle("coast_range"));
    r.module.CallUpdate();
    ASSERT_EQ(r.module.GetBundleState(), WeatherTestbedBundleState::kReady);

    EXPECT_FALSE(r.module.LoadBundle("ghost"));
    EXPECT_EQ(r.module.GetBundleStatus(), Bundle("coast_range", 3, 0xAAAA));   // the reported bundle is unchanged
    EXPECT_EQ(r.module.GetRequestedBundleId(), "coast_range");
    EXPECT_NE(r.module.GetLastBundleError().find("ghost"), std::string::npos);

    // The refusal is not sticky: a valid id loads.
    EXPECT_TRUE(r.module.LoadBundle("dry_interior"));
    r.module.CallUpdate();
    EXPECT_EQ(r.module.GetBundleState(), WeatherTestbedBundleState::kReady);
    EXPECT_EQ(r.module.GetBundleStatus().bundleId, "dry_interior");
    EXPECT_TRUE(r.module.GetLastBundleError().empty());
}

// ---- Session hint present, bundle unknown (AC 21) ----

TEST(WeatherTestbedEdges, HintNamingAnUnknownBundleFallsBackToTheConfiguredBundleAndWarns)
{
    Rig r;
    r.loader.hint = "ghost";
    Dia::CellLayers::Testing::LogCapture log("WeatherTestbed");
    r.module.CallStart();   // the loader refuses "ghost" at request time
    EXPECT_EQ(r.module.GetRequestedBundleId(), "coast_range");
    EXPECT_EQ(r.module.GetBundleState(), WeatherTestbedBundleState::kRequested);
    EXPECT_GE(log.Count(Dia::Observation::Log::LogLevel::kWarning, "ghost"), 1u);
    r.module.CallUpdate();
    EXPECT_EQ(r.module.GetBundleState(), WeatherTestbedBundleState::kReady);
    EXPECT_EQ(r.module.GetBundleStatus().bundleId, "coast_range");
}

TEST(WeatherTestbedEdges, HintBundleThatFailsWhileLoadingFallsBackToTheConfiguredBundle)
{
    Rig r;
    r.loader.hint = "dry_interior";
    r.loader.failNext = true;   // the hinted load is accepted, then fails at poll time (the real adapter's shape)
    Dia::CellLayers::Testing::LogCapture log("WeatherTestbed");
    r.module.CallStart();
    EXPECT_EQ(r.module.GetRequestedBundleId(), "dry_interior");
    r.module.CallUpdate();   // poll fails, fallback requested
    EXPECT_EQ(r.module.GetRequestedBundleId(), "coast_range");
    EXPECT_EQ(r.module.GetBundleState(), WeatherTestbedBundleState::kRequested);
    EXPECT_GE(log.Count(Dia::Observation::Log::LogLevel::kWarning, "falling back"), 1u);
    r.module.CallUpdate();
    EXPECT_EQ(r.module.GetBundleState(), WeatherTestbedBundleState::kReady);
    EXPECT_EQ(r.module.GetBundleStatus().bundleId, "coast_range");
}

TEST(WeatherTestbedEdges, HintAndConfiguredBothUnloadableFailsOnceWithoutLooping)
{
    Rig r;
    r.loader.hint = "ghost";
    r.module.SetBundleLoader(&r.loader);
    // Configure a bundle the loader does not know either.
    class Cfg : public ModuleProbe { public: using ModuleProbe::ModuleProbe; void Configure(const char* j) { OnConfigure(j); } };
    Cfg m{ StringCRC("WeatherTestbedEdgesBothBad") };
    m.SetBundleLoader(&r.loader);
    m.SetCommandHost(&r.host);
    m.SetWorldStep(&r.step);
    m.SetCommandSink(&r.sink);
    m.Configure("{\"world_bundle\":\"also_ghost\"}");
    m.CallStart();
    for (int i = 0; i < 4; ++i) { m.CallUpdate(); }
    EXPECT_EQ(m.GetBundleState(), WeatherTestbedBundleState::kFailed);
    EXPECT_EQ(r.loader.requestCount, 2u) << "hint once, configured once, then stop";
    EXPECT_TRUE(m.GetBundleStatus().bundleId.empty());
    m.CallStop();
}

TEST(WeatherTestbedEdges, ConfiguredBundleFailureWithNoHintHasNoFallbackAndFailsVisibly)
{
    Rig r;
    r.loader.failNext = true;
    r.module.CallStart();
    r.module.CallUpdate();
    EXPECT_EQ(r.module.GetBundleState(), WeatherTestbedBundleState::kFailed);
    EXPECT_EQ(r.loader.requestCount, 1u);
}

// ---- Mode switch while paused (AC 14) ----

TEST(WeatherTestbedEdges, ModeSwitchNeedsNeitherTheClockNorTheSinkNorAReadyBundle)
{
    Rig r;   // never started, never updated: nothing is running, so nothing advances
    EXPECT_TRUE(r.module.SetStepMode(WeatherTestbedStepMode::kDeferred));
    EXPECT_EQ(r.module.GetStepMode(), WeatherTestbedStepMode::kDeferred);
    EXPECT_STREQ(r.module.StepLabel(), "advance 7 days");
    EXPECT_TRUE(r.module.SetStepMode(WeatherTestbedStepMode::kSync));
    EXPECT_STREQ(r.module.StepLabel(), "step one week");
    EXPECT_TRUE(r.sink.posted.empty()) << "a mode switch must post no GameSpeed or step command";
    EXPECT_EQ(r.loader.requestCount, 0u);
    EXPECT_EQ(r.module.GetBundleState(), WeatherTestbedBundleState::kIdle);
}

// ---- Card stats with no bundle (AC 24) ----

TEST(WeatherTestbedEdges, CardStatsBeforeAnyBundleAreEmptyAndStepOneWeekIsRefused)
{
    Rig r;
    r.module.SetWeatherHealthSource([]() { return WeatherTestbedHealthInput(); });
    const WeatherTestbedCardStats s = r.module.BuildCardStats();
    EXPECT_TRUE(s.bundleId.empty());
    EXPECT_TRUE(s.size.empty());
    EXPECT_TRUE(s.terrainHash.empty());
    EXPECT_EQ(s.revision, 0u);
    EXPECT_EQ(s.stepMode, WeatherTestbedStepMode::kSync);
    EXPECT_EQ(s.baselineNote, WeatherTestbedCardModel::kBaselineNote);
    std::string reason;
    EXPECT_FALSE(r.module.StepOneWeek(&reason));
    EXPECT_FALSE(reason.empty());
    EXPECT_TRUE(r.sink.posted.empty());
}

TEST(WeatherTestbedEdges, CardStatsWhileTheFirstLoadIsStillRequestedStayEmpty)
{
    Rig r;
    r.module.SetWeatherHealthSource([]() { return WeatherTestbedHealthInput(); });
    r.loader.pollsToComplete = 3;
    ASSERT_TRUE(r.module.LoadBundle("coast_range"));
    const WeatherTestbedCardStats s = r.module.BuildCardStats();
    EXPECT_TRUE(s.bundleId.empty()) << "a bundle is reported only once Ready";
}

// ---- WeatherModule Failing at start (AC 3) ----

TEST(WeatherTestbedEdges, FailingWeatherHealthAtStartSurfacesAndDoesNotBlockTheBundleLoad)
{
    Rig r;
    r.module.SetWeatherHealthSource([]() {
        WeatherTestbedHealthInput h; h.status = HealthStatus::kFailing; h.cause = "sidecar_unreadable"; return h; });
    r.module.CallStart();
    WeatherTestbedCardStats s = r.module.BuildCardStats();
    EXPECT_EQ(s.healthStatus, HealthStatus::kFailing) << "visible before any bundle is ready";
    EXPECT_EQ(s.healthCause, "sidecar_unreadable");
    EXPECT_TRUE(s.bundleId.empty());
    r.module.CallUpdate();
    s = r.module.BuildCardStats();
    EXPECT_EQ(r.module.GetBundleState(), WeatherTestbedBundleState::kReady);
    EXPECT_EQ(s.bundleId, "coast_range");
    EXPECT_EQ(s.healthStatus, HealthStatus::kFailing) << "readiness never masks a Failing weather module";
    EXPECT_EQ(s.healthCause, "sidecar_unreadable");
}
