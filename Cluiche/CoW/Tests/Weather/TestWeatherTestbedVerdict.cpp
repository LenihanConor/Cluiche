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

#include <string>

using namespace CoW::WeatherTestbed;
namespace SR = Draoi::HexWorld::SimRunner;
namespace SRW = Draoi::HexWorld::SimRunner::Weather;
namespace WT = Draoi::HexWorld::Weather::Testing;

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
    SR::Testing::ExpectSlowVerdict(outcome);
}
