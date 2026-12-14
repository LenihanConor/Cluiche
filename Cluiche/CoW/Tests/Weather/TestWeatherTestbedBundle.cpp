// WeatherTestbed Feature 1, plan row 31 (ACs 4 and 9, module half): the bundle-load state machine on WeatherTestbedModule,
// driven through FakeBundleLoader and an injected weather-ready probe.
// Spec: docs/specs/applications/cow/systems/weathertestbed/stage-and-world.md (bundle load, status).
#include <gtest/gtest.h>

#include <Testbeds/WeatherTestbed/WeatherTestbedModule.h>
#include <Testbeds/WeatherTestbed/Testing/FakeBundleLoader.h>
#include <DiaCellLayers/Testing/LogCapture.h>
#include <World/Weather/WeatherModule.h>   // before the debug domain: pulls WorldGenerationModule.h ahead of windows.h
#include <World/Weather/Debug/WeatherDebugDomain.h>

using namespace CoW;
using Dia::Core::StringCRC;

namespace
{
    class ModuleProbe : public WeatherTestbedModule
    {
    public:
        explicit ModuleProbe(const StringCRC& id) : WeatherTestbedModule(id) {}
        void CallUpdate()
        {
            Dia::SimTime::SimTimeContext ctx{ Dia::Core::TimeAbsolute::Zero(), Dia::Core::TimeRelative::Zero(), 0, 1.0f, false };
            DoUpdate(ctx);
        }
    };

    WeatherTestbedBundleStatus Bundle(const char* id, uint32_t rev, uint64_t hash)
    {
        WeatherTestbedBundleStatus s;
        s.bundleId = id; s.size = "Small"; s.terrainHash = hash; s.revision = rev;
        return s;
    }

    struct Rig
    {
        Testing::FakeBundleLoader loader;
        ModuleProbe module{ StringCRC("WeatherTestbedModuleTest") };
        uint32_t weatherReadyRevision = 0;   // the weather is ready for revisions <= this
        double nowMs = 0.0;

        Rig()
        {
            loader.AddBundle(Bundle("coast_range", 3, 0xAAAA));
            loader.AddBundle(Bundle("dry_interior", 5, 0xBBBB));
            module.SetBundleLoader(&loader);
            module.SetWeatherReadyProbe([this](uint32_t rev) { return rev <= weatherReadyRevision; });
            module.SetClockMs([this]() { return nowMs; });
        }
    };
}

TEST(WeatherTestbedBundle, StartsIdleWithNoBundle)
{
    Rig r;
    EXPECT_EQ(r.module.GetBundleState(), WeatherTestbedBundleState::kIdle);
    EXPECT_TRUE(r.module.GetBundleStatus().bundleId.empty());
}

TEST(WeatherTestbedBundle, LoadMovesToRequestedAndAsksTheLoader)
{
    Rig r;
    EXPECT_TRUE(r.module.LoadBundle("coast_range"));
    EXPECT_EQ(r.module.GetBundleState(), WeatherTestbedBundleState::kRequested);
    EXPECT_EQ(r.loader.lastRequested, "coast_range");
}

TEST(WeatherTestbedBundle, ReadyNeedsLoaderAndWeatherReady)
{
    Rig r;
    r.loader.pollsToComplete = 1;
    ASSERT_TRUE(r.module.LoadBundle("coast_range"));
    r.module.CallUpdate();   // loader still pending
    EXPECT_EQ(r.module.GetBundleState(), WeatherTestbedBundleState::kRequested);
    r.module.CallUpdate();   // loaded, weather not ready for revision 3
    EXPECT_EQ(r.module.GetBundleState(), WeatherTestbedBundleState::kRequested);
    EXPECT_TRUE(r.module.GetBundleStatus().bundleId.empty());   // not committed until ready
    r.weatherReadyRevision = 2;
    r.module.CallUpdate();
    EXPECT_EQ(r.module.GetBundleState(), WeatherTestbedBundleState::kRequested);
    r.weatherReadyRevision = 3;
    r.module.CallUpdate();
    EXPECT_EQ(r.module.GetBundleState(), WeatherTestbedBundleState::kReady);
    EXPECT_EQ(r.module.GetBundleStatus(), Bundle("coast_range", 3, 0xAAAA));
}

TEST(WeatherTestbedBundle, WorldReadyMsIsRequestToReady)
{
    Rig r;
    r.nowMs = 1000.0;
    ASSERT_TRUE(r.module.LoadBundle("coast_range"));
    r.nowMs = 1250.0;
    r.module.CallUpdate();   // loaded, weather not ready
    EXPECT_LT(r.module.GetWorldReadyMs(), 0.0);   // unset until ready
    r.weatherReadyRevision = 3;
    r.nowMs = 1750.0;
    r.module.CallUpdate();
    EXPECT_DOUBLE_EQ(r.module.GetWorldReadyMs(), 750.0);
}

TEST(WeatherTestbedBundle, FailedLoadKeepsPreviousBundleAndLogs)
{
    Rig r;
    r.weatherReadyRevision = 10;
    ASSERT_TRUE(r.module.LoadBundle("coast_range"));
    r.module.CallUpdate();
    ASSERT_EQ(r.module.GetBundleState(), WeatherTestbedBundleState::kReady);

    Dia::CellLayers::Testing::LogCapture log("WeatherTestbed");
    r.loader.failNext = true;
    ASSERT_TRUE(r.module.LoadBundle("dry_interior"));
    r.module.CallUpdate();
    EXPECT_EQ(r.module.GetBundleState(), WeatherTestbedBundleState::kFailed);
    EXPECT_EQ(r.module.GetBundleStatus(), Bundle("coast_range", 3, 0xAAAA));   // previous bundle kept
    EXPECT_NE(r.module.GetLastBundleError().find("unreadable"), std::string::npos);
    EXPECT_GE(log.Count(Dia::Observation::Log::LogLevel::kWarning, "dry_interior"), 1u);
}

TEST(WeatherTestbedBundle, RefusedRequestFailsAndKeepsPrevious)
{
    Rig r;
    r.weatherReadyRevision = 10;
    ASSERT_TRUE(r.module.LoadBundle("coast_range"));
    r.module.CallUpdate();
    EXPECT_FALSE(r.module.LoadBundle("nope"));
    EXPECT_EQ(r.module.GetBundleState(), WeatherTestbedBundleState::kFailed);
    EXPECT_EQ(r.module.GetBundleStatus().bundleId, "coast_range");
    EXPECT_NE(r.module.GetLastBundleError().find("nope"), std::string::npos);
}

TEST(WeatherTestbedBundle, LoadWhileInFlightIsRefused)
{
    Rig r;
    r.loader.pollsToComplete = 5;
    ASSERT_TRUE(r.module.LoadBundle("coast_range"));
    EXPECT_FALSE(r.module.LoadBundle("dry_interior"));
    EXPECT_EQ(r.loader.requestCount, 1u);   // the second never reached the loader
    EXPECT_EQ(r.module.GetBundleState(), WeatherTestbedBundleState::kRequested);
    EXPECT_NE(r.module.GetLastBundleError().find("in flight"), std::string::npos);
}

TEST(WeatherTestbedBundle, CanLoadAgainAfterReadyOrFailed)
{
    Rig r;
    r.weatherReadyRevision = 10;
    ASSERT_TRUE(r.module.LoadBundle("coast_range"));
    r.module.CallUpdate();
    ASSERT_TRUE(r.module.LoadBundle("dry_interior"));
    r.module.CallUpdate();
    EXPECT_EQ(r.module.GetBundleStatus().bundleId, "dry_interior");
    EXPECT_FALSE(r.module.LoadBundle("nope"));
    EXPECT_TRUE(r.module.LoadBundle("coast_range"));   // Failed is not in flight
}

TEST(WeatherTestbedBundle, NoLoaderRefusesAndLogs)
{
    ModuleProbe m{ StringCRC("WeatherTestbedNoLoader") };
    EXPECT_FALSE(m.LoadBundle("coast_range"));
    EXPECT_EQ(m.GetBundleState(), WeatherTestbedBundleState::kFailed);
}

// ---- Plan row 34 (ACs 2 and 21): launch handling for `world_bundle`. ----
namespace
{
    class LaunchProbe : public WeatherTestbedModule
    {
    public:
        explicit LaunchProbe(const StringCRC& id) : WeatherTestbedModule(id) {}
        void Configure(const char* json) { OnConfigure(json); }
        void StageLaunch(const char* json) { OnStageLaunch(json); }
        void Start() { DoStart(); }
    };

    struct LaunchRig
    {
        Testing::FakeBundleLoader loader;
        LaunchProbe module{ StringCRC("WeatherTestbedLaunchTest") };
        LaunchRig()
        {
            loader.AddBundle(Bundle("coast_range", 3, 0xAAAA));
            loader.AddBundle(Bundle("dry_interior", 5, 0xBBBB));
            module.SetBundleLoader(&loader);
        }
    };
}

TEST(WeatherTestbedLaunch, NoConfigRequestsCoastRange)
{
    LaunchRig r;
    r.module.Configure("");
    r.module.Start();
    EXPECT_EQ(r.module.GetRequestedBundleId(), "coast_range");
    EXPECT_EQ(r.module.GetBundleState(), WeatherTestbedBundleState::kRequested);
}

TEST(WeatherTestbedLaunch, ConfigWorldBundleIsRequestedAtStart)
{
    LaunchRig r;
    r.module.Configure("{\"world_bundle\":\"dry_interior\"}");
    EXPECT_EQ(r.module.GetConfiguredBundleId(), "dry_interior");
    r.module.Start();
    EXPECT_EQ(r.module.GetRequestedBundleId(), "dry_interior");
}

TEST(WeatherTestbedLaunch, AtDefaultResolvesToTheGameDefault)
{
    LaunchRig r;
    r.module.Configure("{\"world_bundle\":\"@default\"}");
    EXPECT_EQ(r.module.GetConfiguredBundleId(), "coast_range");
}

TEST(WeatherTestbedLaunch, PresetOverrideWinsOverConfig)
{
    LaunchRig r;
    r.module.Configure("{\"world_bundle\":\"coast_range\"}");
    r.module.StageLaunch("{\"world_bundle\":\"dry_interior\"}");
    r.module.Start();
    EXPECT_EQ(r.module.GetRequestedBundleId(), "dry_interior");
}

TEST(WeatherTestbedLaunch, EmptyOverrideKeepsConfig)
{
    LaunchRig r;
    r.module.Configure("{\"world_bundle\":\"dry_interior\"}");
    r.module.StageLaunch("");
    EXPECT_EQ(r.module.GetConfiguredBundleId(), "dry_interior");
}

TEST(WeatherTestbedLaunch, NonStringValueFallsBackToDefault)
{
    LaunchRig r;
    r.module.Configure("{\"world_bundle\":7}");
    EXPECT_EQ(r.module.GetConfiguredBundleId(), "coast_range");
}

TEST(WeatherTestbedLaunch, UnknownBundleFailsVisibly)
{
    LaunchRig r;
    r.module.Configure("{\"world_bundle\":\"nope\"}");
    r.module.Start();
    EXPECT_EQ(r.module.GetBundleState(), WeatherTestbedBundleState::kFailed);
}

// With no loader set, Start wires the real adapter (row 32); with no HexWorldAssetBundleModule active the load is refused:
// Failed with the reason, nothing loaded, Start still succeeds.
TEST(WeatherTestbedLaunch, NoLoaderLeavesStartHarmless)
{
    LaunchProbe m{ StringCRC("WeatherTestbedLaunchNoLoader") };
    m.Configure("{\"world_bundle\":\"dry_interior\"}");
    m.Start();
    EXPECT_EQ(m.GetBundleState(), WeatherTestbedBundleState::kFailed);
    EXPECT_NE(m.GetLastBundleError().find("not available"), std::string::npos);
    EXPECT_TRUE(m.GetBundleStatus().bundleId.empty());
}

#ifdef DIA_DEBUG   // WeatherDebugDomain exists only in DIA_DEBUG builds
TEST(WeatherTestbedLaunch, CardStatsCarryTheLaunchBundleReadOnly)
{
    CoW::WeatherDebug::WeatherDebugStats stats;
    EXPECT_TRUE(stats.worldBundle.empty());
    stats.worldBundle = "dry_interior";
    CoW::WeatherDebug::WeatherDebugDomain domain;
    domain.SetStats(stats);
    Json::Value out;
    domain.GetJSONState(out);
    EXPECT_EQ(out["stats"]["worldBundle"].asString(), "dry_interior");
}
#endif // DIA_DEBUG

// ---- scenario=<id> launch parameter ----

TEST(WeatherTestbedLaunch, ScenarioFromConfigIsRecorded)
{
    LaunchRig r;
    r.module.Configure("{\"scenario\":\"weather_testbed_p_drought\"}");
    EXPECT_EQ(r.module.GetLaunchScenarioId(), "weather_testbed_p_drought");
}

TEST(WeatherTestbedLaunch, ScenarioPresetOverrideWinsOverConfig)
{
    LaunchRig r;
    r.module.Configure("{\"scenario\":\"a\"}");
    r.module.StageLaunch("{\"scenario\":\"b\"}");
    EXPECT_EQ(r.module.GetLaunchScenarioId(), "b");
}

TEST(WeatherTestbedLaunch, NoScenarioKeyLeavesNone)
{
    LaunchRig r;
    r.module.Configure("{\"world_bundle\":\"dry_interior\"}");
    r.module.StageLaunch("{\"world_bundle\":\"coast_range\"}");
    EXPECT_TRUE(r.module.GetLaunchScenarioId().empty());
}

TEST(WeatherTestbedLaunch, NonStringScenarioIsIgnored)
{
    LaunchRig r;
    r.module.Configure("{\"scenario\":7}");
    EXPECT_TRUE(r.module.GetLaunchScenarioId().empty());
}
