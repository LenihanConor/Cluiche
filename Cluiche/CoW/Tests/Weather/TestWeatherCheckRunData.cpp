// Weather checks read terrain, parameters and setup through IWorldSimTrace::RunData, not by casting the runner's trace
// (SimRunner weather-trace hook). Real checks run end to end through SimRunner with the F4 weather stub world.
#include <gtest/gtest.h>

#include <Shared/Weather/WeatherTestbed/Testing/WeatherScriptedTrace.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedChecksT1.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedChecksT3.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedTrace.h>

#include <DraoiHexWorldSimRunner/Adapters/Weather/WeatherAdapter.h>
#include <DraoiHexWorldSimRunner/RecordingTrace.h>
#include <DraoiHexWorldSimRunner/SimRunner.h>
#include <DraoiHexWorldSimRunner/Testing/InMemoryWorldView.h>
#include <DraoiHexWorldSimRunner/Testing/WeatherStubWorldSource.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestExecutors.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestTerrains.h>

#include <memory>
#include <string>

using namespace CoW::WeatherTestbed;
namespace SR = Draoi::HexWorld::SimRunner;
namespace SRW = Draoi::HexWorld::SimRunner::Weather;
namespace HWW = Draoi::HexWorld::Weather;
namespace WT = Draoi::HexWorld::Weather::Testing;
namespace WST = CoW::WeatherTestbed::Testing;

namespace
{
constexpr uint32_t kW = 16, kH = 12;

HWW::WeatherTerrain MakeTerrain()
{
    WT::HexTerrainOptions o;
    o.latitudeRamp = true;
    o.waterColumns = 2;
    return WT::MakeHexTerrain(kW, kH, o);
}

// Records what a weather check can read from the IWeatherTrace it is handed.
struct Seen
{
    int      calls = 0;
    uint32_t width = 0, height = 0;
    float    precipRate = -1.0f;
    uint32_t stormReleaseWeek = 0, stormSpawnCell = 0, holdWeeks = 0;
    bool     comparisonSeen = false;
    uint32_t comparisonWidth = 0;
    float    comparisonPrecipRate = -1.0f;
};

class ProbeWeatherCheck final : public WeatherCheck
{
public:
    ProbeWeatherCheck(Seen& seen, bool comparison) : mSeen(seen), mComparison(comparison) {}
    Dia::Core::StringCRC Id() const override { return Dia::Core::StringCRC("chk.weather_probe"); }
    uint8_t Test() const override { return 1; }
    SR::CheckKind Kind() const override { return SR::CheckKind::Hard; }
    SR::CheckRequirements Requirements() const override
    {
        SR::CheckRequirements r;
        r.minWeeks = 1;
        r.needsComparison = mComparison;
        return r;
    }

protected:
    SR::CheckResult EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace* comparison, const SR::CheckInputs&) const override
    {
        ++mSeen.calls;
        mSeen.width = primary.Terrain().width;
        mSeen.height = primary.Terrain().height;
        mSeen.precipRate = primary.Parameters().precipRate;
        mSeen.stormReleaseWeek = primary.Setup().stormReleaseWeek;
        mSeen.stormSpawnCell = primary.Setup().stormSpawnCell;
        mSeen.holdWeeks = primary.Setup().holdWeeks;
        if (comparison != nullptr)
        {
            mSeen.comparisonSeen = true;
            mSeen.comparisonWidth = comparison->Terrain().width;
            mSeen.comparisonPrecipRate = comparison->Parameters().precipRate;
        }
        SR::CheckResult r;
        r.id = Id();
        r.test = 1;
        r.kind = SR::CheckKind::Hard;
        r.state = SR::CheckState::Pass;
        return r;
    }

private:
    Seen& mSeen;
    bool  mComparison;
};

struct Rig
{
    WT::FixedRangeExecutor           capped{4};
    SRW::Testing::WeatherStubWorldSource source;
    SRW::WeatherAdapter              adapter{WT::MakeTestParams(), WT::TestRegistry(), capped};
    SR::CheckRegistry                registry;
    SR::BaselineStore                baseline;
    SR::RunPlan                      plan;
    SR::RunReport                    report;

    Rig() { source.AddWorld("w.coast", MakeTerrain()); }

    SR::RunSpec Spec(const char* id, uint32_t weeks, const char* feedCheck, const char* comparisonOf = nullptr)
    {
        SR::RunSpec r;
        r.id.SetText(id);
        r.world = Dia::Core::StringCRC("w.coast");
        r.weeks = weeks;
        r.spinUpWeeks = 2;
        if (feedCheck != nullptr)
        {
            SR::RunFeed f;
            f.check = Dia::Core::StringCRC(feedCheck);
            if (comparisonOf != nullptr)
            {
                f.hasComparison = true;
                f.comparisonOf.SetText(comparisonOf);
            }
            r.feeds.Add(f);
        }
        return r;
    }
    SR::RunOutcome Execute()
    {
        SR::RunOptions options;
        options.source = &source;
        options.adapter = &adapter;
        return SR::SimRunner::Run(plan, registry, baseline, options, report);
    }
    const SR::CheckResult& Result(const char* name) const
    {
        for (uint32_t i = 0; i < report.checks.Size(); ++i)
            if (std::string(report.checks[i].name.AsCStr()) == name) return report.checks[i].result;
        static SR::CheckResult none;
        ADD_FAILURE() << "no result for " << name;
        return none;
    }
};
}  // namespace

TEST(WeatherCheckRunData, CheckReadsTerrainParametersAndSetupFromTheRunnersTrace)
{
    Rig rig;
    Seen seen;
    ProbeWeatherCheck probe(seen, false);
    rig.registry.Add(probe);
    SR::RunSpec a = rig.Spec("a", 3, "chk.weather_probe");
    a.setup.Add(SRW::MakeSetParameter("precipitation.precip_rate", 0.9));
    a.setup.Add(SRW::MakeStormForcing(6 * kW, 0.2, 3));
    rig.plan.AddRun(a);
    const SR::RunOutcome outcome = rig.Execute();
    ASSERT_TRUE(outcome.executed) << outcome.error.AsCStr();
    ASSERT_EQ(seen.calls, 1);
    EXPECT_EQ(seen.width, kW);
    EXPECT_EQ(seen.height, kH);
    EXPECT_FLOAT_EQ(seen.precipRate, 0.9f);
    EXPECT_EQ(seen.stormSpawnCell, 6 * kW);
    EXPECT_EQ(seen.holdWeeks, 3u);
    EXPECT_EQ(seen.stormReleaseWeek, 3u);   // spin-up 2 + hold 3 = committed week 5 = trace week 3 (the trace excludes spin-up)
}

TEST(WeatherCheckRunData, ComparisonRunIsReadThroughItsOwnRunData)
{
    Rig rig;
    Seen seen;
    ProbeWeatherCheck probe(seen, true);
    rig.registry.Add(probe);
    SR::RunSpec a = rig.Spec("a", 3, "chk.weather_probe", "b");
    a.setup.Add(SRW::MakeSetParameter("precipitation.precip_rate", 0.9));
    SR::RunSpec b = rig.Spec("b", 3, nullptr);
    b.setup.Add(SRW::MakeSetParameter("precipitation.precip_rate", 0.3));
    rig.plan.AddRun(a);
    rig.plan.AddRun(b);
    const SR::RunOutcome outcome = rig.Execute();
    ASSERT_TRUE(outcome.executed) << outcome.error.AsCStr();
    ASSERT_EQ(seen.calls, 1);
    EXPECT_TRUE(seen.comparisonSeen);
    EXPECT_FLOAT_EQ(seen.precipRate, 0.9f);
    EXPECT_FLOAT_EQ(seen.comparisonPrecipRate, 0.3f);
    EXPECT_EQ(seen.comparisonWidth, kW);
}

TEST(WeatherCheckRunData, RealT1CheckGivesARealVerdictThroughTheRunner)
{
    Rig rig;
    T1Thresholds t;
    t.lastWeek = 4;
    MoistureMonotonicCheck check(t);
    rig.registry.Add(check);
    rig.plan.AddRun(rig.Spec("a", 4, "weather_testbed.t1.moisture_monotonic"));
    const SR::RunOutcome outcome = rig.Execute();
    ASSERT_TRUE(outcome.executed) << outcome.error.AsCStr();
    const SR::CheckResult& r = rig.Result("weather_testbed.t1.moisture_monotonic");
    EXPECT_TRUE(r.state == SR::CheckState::Pass || r.state == SR::CheckState::Fail || r.state == SR::CheckState::MagnitudeMiss)
        << "state " << int(r.state) << ": " << r.detail.AsCStr();
    EXPECT_EQ(std::string(r.detail.AsCStr()).find("run data"), std::string::npos) << r.detail.AsCStr();
}

TEST(WeatherCheckRunData, RealT3CheckSeesTheStormReleaseFromTheRunsSetup)
{
    Rig rig;
    T3Thresholds t;
    t.moveWeeks = 2;
    T3CentreMoves check(t);
    rig.registry.Add(check);
    SR::RunSpec a = rig.Spec("a", 8, "weather_testbed.t3.centre_moves");
    a.setup.Add(SRW::MakeStormForcing(6 * kW, 0.2, 2));
    rig.plan.AddRun(a);
    const SR::RunOutcome outcome = rig.Execute();
    ASSERT_TRUE(outcome.executed) << outcome.error.AsCStr();
    const SR::CheckResult& r = rig.Result("weather_testbed.t3.centre_moves");
    EXPECT_EQ(std::string(r.detail.AsCStr()).find("stormReleaseWeek is 0"), std::string::npos) << r.detail.AsCStr();
    EXPECT_EQ(std::string(r.detail.AsCStr()).find("run data"), std::string::npos) << r.detail.AsCStr();
}

TEST(WeatherCheckRunData, TraceWithNoRunDataIsPendingWithAReasonNotACrash)
{
    SR::Testing::InMemoryWorldView view(kW * kH);
    SR::RecordingTrace trace(WeatherSimKind(), view);
    Seen seen;
    ProbeWeatherCheck probe(seen, false);
    SR::WorldInfo info;
    const SR::CheckInputs inputs{trace, nullptr, info};
    const SR::CheckResult r = probe.Evaluate(inputs);
    EXPECT_EQ(r.state, SR::CheckState::Pending);
    EXPECT_NE(std::string(r.detail.AsCStr()).find("run data"), std::string::npos) << r.detail.AsCStr();
    EXPECT_EQ(seen.calls, 0);
}

TEST(WeatherCheckRunData, ComparisonTraceWithNoRunDataIsPendingToo)
{
    WST::WeatherScriptedTrace primary(MakeTerrain(), 2);
    SR::Testing::InMemoryWorldView view(kW * kH);
    SR::RecordingTrace bare(WeatherSimKind(), view);
    Seen seen;
    ProbeWeatherCheck probe(seen, true);
    SR::WorldInfo info;
    const SR::CheckInputs inputs{primary, &bare, info};
    const SR::CheckResult r = probe.Evaluate(inputs);
    EXPECT_EQ(r.state, SR::CheckState::Pending);
    EXPECT_NE(std::string(r.detail.AsCStr()).find("run data"), std::string::npos) << r.detail.AsCStr();
    EXPECT_EQ(seen.calls, 0);
}

TEST(WeatherCheckRunData, ScriptedWeatherTraceStillFeedsChecksItsOwnData)
{
    WST::WeatherScriptedTrace primary(MakeTerrain(), 2);
    primary.MutableParameters().precipRate = 0.77f;
    primary.MutableSetup().stormReleaseWeek = 5;
    primary.MutableSetup().stormSpawnCell = 9;
    primary.MutableSetup().holdWeeks = 4;
    Seen seen;
    ProbeWeatherCheck probe(seen, false);
    SR::WorldInfo info;
    const SR::CheckInputs inputs{primary, nullptr, info};
    const SR::CheckResult r = probe.Evaluate(inputs);
    EXPECT_EQ(r.state, SR::CheckState::Pass);
    EXPECT_EQ(seen.calls, 1);
    EXPECT_EQ(seen.width, kW);
    EXPECT_FLOAT_EQ(seen.precipRate, 0.77f);
    EXPECT_EQ(seen.stormReleaseWeek, 5u);
    EXPECT_EQ(seen.stormSpawnCell, 9u);
    EXPECT_EQ(seen.holdWeeks, 4u);
}
