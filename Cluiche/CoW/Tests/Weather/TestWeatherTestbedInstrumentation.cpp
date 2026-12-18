// WeatherTestbed Feature 1, plan row 17: instrumentation. The weather module's health reaches the card stats unmasked, and
// the world_ready_ms metric follows the bundle load. Logs and trace zones are plumbing and are not asserted.
// Spec: docs/specs/applications/cow/systems/weathertestbed/stage-and-world.md (observability).
#include <gtest/gtest.h>

#include <Testbeds/WeatherTestbed/WeatherTestbedModule.h>
#include <Testbeds/WeatherTestbed/Testing/FakeBundleLoader.h>
#include <World/Weather/WeatherModule.h>   // before anything that pulls windows.h
#include <DiaObservation/Metric/MetricRegistry.h>

using namespace CoW;
using Dia::Core::StringCRC;
using Dia::Observation::Health::HealthStatus;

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
        void CallStop() { DoStop(); }
    };

    struct Rig
    {
        Testing::FakeBundleLoader loader;
        ModuleProbe module{ StringCRC("WeatherTestbedInstrumentationTest") };
        double nowMs = 0.0;
        Rig()
        {
            WeatherTestbedBundleStatus s;
            s.bundleId = "coast_range"; s.size = "Small"; s.terrainHash = 0xAAAA; s.revision = 3;
            loader.AddBundle(s);
            module.SetBundleLoader(&loader);
            module.SetWeatherReadyProbe([](uint32_t) { return true; });
            module.SetClockMs([this]() { return nowMs; });
        }
        ~Rig() { module.CallStop(); }
    };
}

TEST(WeatherTestbedInstrumentation, FailingWeatherHealthShowsInTheStatsWithItsCause)
{
    Rig r;
    r.module.SetWeatherHealthSource([]() {
        WeatherTestbedHealthInput h; h.status = HealthStatus::kFailing; h.cause = "stage_threw"; return h; });
    const WeatherTestbedCardStats s = r.module.BuildCardStats();
    EXPECT_EQ(s.healthStatus, HealthStatus::kFailing);
    EXPECT_EQ(s.healthCause, "stage_threw");
}

TEST(WeatherTestbedInstrumentation, TableBaselineIsDegradedWithNoFailingCause)
{
    Rig r;
    r.module.SetWeatherHealthSource([]() {
        WeatherTestbedHealthInput h; h.status = HealthStatus::kDegraded; return h; });
    const WeatherTestbedCardStats s = r.module.BuildCardStats();
    EXPECT_EQ(s.healthStatus, HealthStatus::kDegraded);
    EXPECT_TRUE(s.healthCause.empty());
    EXPECT_EQ(s.baselineNote, WeatherTestbedCardModel::kBaselineNote);
}

TEST(WeatherTestbedInstrumentation, StatsCarryTheReadyBundleAndMode)
{
    Rig r;
    r.module.SetWeatherHealthSource([]() { return WeatherTestbedHealthInput(); });
    ASSERT_TRUE(r.module.LoadBundle("coast_range"));
    r.module.CallUpdate();
    const WeatherTestbedCardStats s = r.module.BuildCardStats();
    EXPECT_EQ(s.bundleId, "coast_range");
    EXPECT_EQ(s.revision, 3u);
    EXPECT_EQ(s.stepMode, WeatherTestbedStepMode::kSync);
    EXPECT_EQ(s.healthStatus, HealthStatus::kOK);
}

TEST(WeatherTestbedInstrumentation, WorldReadyMetricIsRegisteredAtReadyCarriesTheMsAndGoesOnStop)
{
    Rig r;
    auto& metrics = Dia::Observation::Metric::MetricRegistry::Instance();
    const StringCRC name("weather_testbed.world_ready_ms");
    metrics.Unregister(name);   // other tests reach Ready without stopping and leave it registered
    r.nowMs = 100.0;
    ASSERT_TRUE(r.module.LoadBundle("coast_range"));
    EXPECT_EQ(metrics.FindGauge(name), nullptr);   // nothing before a bundle is Ready
    r.nowMs = 342.0;
    r.module.CallUpdate();
    ASSERT_EQ(r.module.GetBundleState(), WeatherTestbedBundleState::kReady);
    ASSERT_NE(metrics.FindGauge(name), nullptr);
    EXPECT_DOUBLE_EQ(metrics.FindGauge(name)->Value(), 242.0);
    r.module.CallStop();
    EXPECT_EQ(metrics.FindGauge(name), nullptr);
}
