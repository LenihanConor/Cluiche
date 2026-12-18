// WeatherTestbed Stage & World plan row 19 (AC 2): exit and re-enter is a clean second visit. Starts and stops
// WeatherTestbedModule twice over fakes and checks that nothing leaks: command names, the world_ready_ms gauge, the debug
// wiring, the owned seam adapters and the bundle state.
// Spec: docs/specs/applications/cow/systems/weathertestbed/stage-and-world.md (launch, teardown).
#include "pch.h"
#include <gtest/gtest.h>

#include <Testbeds/WeatherTestbed/WeatherTestbedModule.h>
#include <Testbeds/WeatherTestbed/Testing/FakeBundleLoader.h>
#include <Shared/Debug/Testing/FakeSimCommandHost.h>
#include <World/Weather/WeatherModule.h>   // before anything that pulls windows.h
#include <DiaObservation/Metric/MetricRegistry.h>

using namespace CoW;
using Dia::Core::StringCRC;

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

    uint32_t Count(const StringCRC* names, uint32_t n, const char* name)
    {
        uint32_t c = 0;
        for (uint32_t i = 0; i < n; ++i) { if (names[i] == StringCRC(name)) { ++c; } }
        return c;
    }

    struct Rig
    {
        Testing::FakeBundleLoader loader;
        Debug::Testing::FakeSimCommandHost host;
        ModuleProbe module{ StringCRC("WeatherTestbedReentryTest") };
        Rig()
        {
            WeatherTestbedBundleStatus s;
            s.bundleId = "coast_range"; s.size = "Small"; s.terrainHash = 0xAAAA; s.revision = 3;
            loader.AddBundle(s);
            module.SetBundleLoader(&loader);
            module.SetCommandHost(&host);
            module.SetWeatherReadyProbe([](uint32_t) { return true; });
            module.SetClockMs([]() { return 0.0; });
            Dia::Observation::Metric::MetricRegistry::Instance().Unregister(StringCRC("weather_testbed.world_ready_ms"));
        }
        ~Rig() { module.CallStop(); }
    };
}

TEST(WeatherTestbedReentry, CommandNamesAreGoneAfterStopAndRegisteredOnceMoreOnTheSecondVisit)
{
    Rig r;
    const char* names[] = { "cow.weathertestbed.world", "cow.weathertestbed.status" };
    r.module.CallStart();
    for (const char* n : names) { EXPECT_EQ(Count(r.host.regNames, r.host.regCount, n), 1u) << n; }
    r.module.CallStop();
    for (const char* n : names) { EXPECT_EQ(Count(r.host.unregNames, r.host.unregCount, n), 1u) << n; }
    r.module.CallStart();
    for (const char* n : names) { EXPECT_EQ(Count(r.host.regNames, r.host.regCount, n), 2u) << n; }
    r.module.CallStop();
    for (const char* n : names) { EXPECT_EQ(Count(r.host.unregNames, r.host.unregCount, n), 2u) << n; }
    EXPECT_EQ(r.host.regCount, r.host.unregCount);
    EXPECT_FALSE(r.module.Commands().IsRegistered());
}

TEST(WeatherTestbedReentry, WorldReadyGaugeIsGoneAfterStopAndRegisteredFreshOnTheSecondVisit)
{
    Rig r;
    auto& metrics = Dia::Observation::Metric::MetricRegistry::Instance();
    const StringCRC name("weather_testbed.world_ready_ms");
    for (int visit = 0; visit < 2; ++visit)
    {
        r.module.CallStart();
        r.module.CallUpdate();
        ASSERT_EQ(r.module.GetBundleState(), WeatherTestbedBundleState::kReady) << "visit " << visit;
        EXPECT_NE(metrics.FindGauge(name), nullptr) << "visit " << visit;
        r.module.CallStop();
        EXPECT_EQ(metrics.FindGauge(name), nullptr) << "visit " << visit;
    }
}

TEST(WeatherTestbedReentry, DebugUnwireIsIdempotentAndWireWorksAgain)
{
    Rig r;
    r.module.CallStart();
    r.module.CallStop();
    r.module.UnwireWeatherDebug();   // a second unwire after stop changes nothing
    r.module.UnwireWeatherDebug();
    EXPECT_FALSE(r.module.DebugWiring().IsRecorderWired());
    r.module.CallStart();
    r.module.CallStop();
    EXPECT_FALSE(r.module.DebugWiring().IsRecorderWired());
}

TEST(WeatherTestbedReentry, OwnedSeamsAreReleasedOnStopAndRecreatedOnStart)
{
    // No seams set: DoStart owns the real loader, world step and command sink.
    ModuleProbe module{ StringCRC("WeatherTestbedReentryOwned") };
    Debug::Testing::FakeSimCommandHost host;
    module.SetCommandHost(&host);
    module.SetWeatherReadyProbe([](uint32_t) { return true; });
    module.CallStart();
    EXPECT_NE(module.CommandSink(), nullptr);
    module.CallStop();
    EXPECT_EQ(module.CommandSink(), nullptr) << "the owned command sink must not outlive the visit";
    module.CallStart();
    EXPECT_NE(module.CommandSink(), nullptr);
    module.CallStop();
    EXPECT_EQ(module.CommandSink(), nullptr);
}

TEST(WeatherTestbedReentry, SecondVisitStartsFromACleanBundleState)
{
    Rig r;
    r.module.CallStart();
    // Leave the first visit with the load still in flight.
    r.loader.pollsToComplete = 100;
    r.module.CallStop();
    r.loader.pollsToComplete = 0;
    r.module.CallStart();
    EXPECT_EQ(r.loader.requestCount, 2u) << "the second visit's request never reached the loader";
    EXPECT_EQ(r.module.GetBundleState(), WeatherTestbedBundleState::kRequested)
        << "a load left in flight by the first visit must not block the second visit's request";
    EXPECT_EQ(r.module.GetBundleStatus().bundleId, "");
    r.module.CallUpdate();
    EXPECT_EQ(r.module.GetBundleState(), WeatherTestbedBundleState::kReady);
}

TEST(WeatherTestbedReentry, SecondVisitDoesNotShowTheFirstVisitsWorld)
{
    Rig r;
    r.module.CallStart();
    r.module.CallUpdate();
    ASSERT_EQ(r.module.GetBundleState(), WeatherTestbedBundleState::kReady);
    r.module.CallStop();
    EXPECT_EQ(r.module.GetBundleState(), WeatherTestbedBundleState::kIdle);
    EXPECT_TRUE(r.module.GetBundleStatus().bundleId.empty());
    EXPECT_LT(r.module.GetWorldReadyMs(), 0.0);
}
