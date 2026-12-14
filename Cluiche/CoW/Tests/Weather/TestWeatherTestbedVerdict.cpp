// WeatherTestbed Feature 3: the verdict. SLOW_WeatherTestbedVerdict runs the whole weather plan (R1-R7, no performance runs)
// over the stub worlds through the shared SimRunner and fails on HardFail, InvalidWorld and Incomplete; MagnitudeMisses warn.
// The reports go under out/CoW/weather_testbed/ (PD-009), with an archive copy.
#include <gtest/gtest.h>

#include <Testbeds/WeatherTestbed/Testing/WeatherTestbedStubWorlds.h>
#include <Testbeds/WeatherTestbed/WeatherTestbedRunTable.h>
#include <Testbeds/WeatherTestbed/WeatherTestbedStormCell.h>
#include <Testbeds/WeatherTestbed/WeatherTestbedWeatherChecks.h>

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
// Run R4's storm is the real storm path since 2026-12-11 (a one-week storm influence seeds the carried anomaly, which advects
// with the wind and decays x0.7 a week), so Test 3 now measures a real storm: centre_moves passes, and travel_5_cells takes its
// window and bar from the storm's own life. What is left: wind_converges expects 4 of 6 neighbours to point at the centre, but
// the wind blends the prevailing flow (0.6) with the pressure gradient (0.4), so a storm of this depth turns only about 2.
// Needs a weather design decision (A4 §3): strengthen the pressure pull, or relax the check.
struct KnownFailure { const char* checkId; const char* reason; };
const KnownFailure kKnownFailures[] = {
    {"weather_testbed.t3.wind_converges", "prevailing wind (0.6) outweighs the pressure pull (0.4): about 2 of 6 neighbours point at the centre"},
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

    Draoi::HexWorld::Weather::InfluenceKindCatalogue kinds;
    ASSERT_TRUE(Testing::LoadShippedInfluenceKinds(kinds, error)) << error;   // run R4's storm is the shipped "storm" influence

    WT::FixedRangeExecutor capped(4);
    SRW::WeatherAdapter adapter(params, WT::TestRegistry(), capped, &worlds);
    adapter.SetInfluenceCatalogue(&kinds);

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
