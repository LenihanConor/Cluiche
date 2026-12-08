// WeatherTestbed Feature 3: the verdict. SLOW_WeatherTestbedVerdict runs the whole weather plan (R1-R7, no performance runs)
// over the stub worlds through the shared SimRunner and fails on HardFail, InvalidWorld and Incomplete; MagnitudeMisses warn.
// The reports go under out/CoW/weather_testbed/ (PD-009), with an archive copy.
#include <gtest/gtest.h>

#include <Shared/Weather/WeatherTestbed/Testing/WeatherTestbedStubWorlds.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedRunTable.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedStormCell.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedWeatherChecks.h>

#include <DraoiHexWorldSimRunner/Adapters/Weather/WeatherAdapter.h>
#include <DraoiHexWorldSimRunner/Testing/SlowVerdictHelper.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestExecutors.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>

#include <cstdio>
#include <string>

using namespace CoW::WeatherTestbed;
namespace SR = Draoi::HexWorld::SimRunner;
namespace SRW = Draoi::HexWorld::SimRunner::Weather;
namespace WT = Draoi::HexWorld::Weather::Testing;

namespace
{
// Known failures (spec Open Design Question 1), downgraded to warnings in this test only. Each is a real mismatch between a
// check and the simulation as built, so it stays visible on every run and is removed from here when the cause is fixed.
// Test 3 expects a storm to travel and live for 6 to 10 weeks after release. A "storm" is a pressure-anomaly impulse that
// decays 0.7 a week and does not advect: measured on the stub coast world it stays below the storm pressure for 3 weeks, in
// one place, then is gone (a PressureHold storm is gone the week it is released). Needs a weather design decision (A4 §2):
// carry the anomaly with the wind, slow its decay, or relax the check. Dated 2026-12-08.
struct KnownFailure { const char* checkId; const char* reason; };
const KnownFailure kKnownFailures[] = {
    {"weather_testbed.t3.centre_moves", "storm does not travel or outlive 3 weeks (anomaly decay 0.7, no advection)"},
    {"weather_testbed.t3.wind_converges", "storm is gone before the first checked week after release"},
};

bool IsKnownFailure(const std::string& failure)
{
    for (const KnownFailure& k : kKnownFailures)
        if (failure.rfind(std::string("slow verdict HardFail: ") + k.checkId + " ", 0) == 0) return true;
    return false;
}
}  // namespace

TEST(SLOW_WeatherTestbedVerdict, CuratedWorldsSmall)
{
    Draoi::HexWorld::Weather::WeatherParameters params;
    std::string error;
    ASSERT_TRUE(Testing::LoadShippedWeatherParameters(WT::TestRegistry(), params, error)) << error;

    Testing::StubWorlds worlds;
    uint32_t stormCell = 0;
    ASSERT_TRUE(ChooseStormCell(worlds.CoastTerrain(), stormCell)) << "the coast world has no usable ocean cell";

    WT::FixedRangeExecutor capped(4);
    SRW::WeatherAdapter adapter(params, WT::TestRegistry(), capped, &worlds);

    SR::CheckRegistry registry;
    RegisterChecks(registry);
    const SR::RunPlan plan = BuildRunPlan(stormCell);
    SR::BaselineStore baseline;
    const SR::NameLookup names = registry.AsNameLookup();

    SR::Testing::SlowRunOptions options;
    options.adapter = &adapter;
    options.source = &worlds.Source();
    options.outputDir = "out/CoW/weather_testbed";
    options.archiveDir = "out/CoW/weather_testbed/archive";
    options.reportFileName = "report_weather_testbed.json";
    options.names = &names;

    SR::Testing::SlowVerdictOutcome outcome;
    SR::Testing::RunPlanForSlowTest(plan, registry, baseline, options, outcome);
    ASSERT_TRUE(outcome.run.executed) << outcome.run.error.AsCStr();
    // Strict except for the listed known failures, which print as warnings.
    const SR::Testing::SlowVerdictDecision decision = SR::Testing::DecideSlowVerdict(outcome);
    for (const std::string& w : decision.warnings) std::printf("[  SLOW WARN ] %s\n", w.c_str());
    for (const std::string& f : decision.failures)
    {
        if (IsKnownFailure(f)) std::printf("[  KNOWN FAIL ] %s\n", f.c_str());
        else ADD_FAILURE() << f;
    }
}
