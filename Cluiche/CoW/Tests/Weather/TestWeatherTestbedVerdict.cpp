// WeatherTestbed Feature 3: the verdict. SLOW_WeatherTestbedVerdict runs the whole weather plan (R1-R7, no performance runs)
// over the baked coast_range and dry_interior worlds through the shared SimRunner, judging Default checks against the
// shipped baseline (Stages/WeatherTestbed/baseline.json). It fails on HardFail, InvalidWorld and Incomplete; MagnitudeMisses
// warn. The reports go under out/CoW/weather_testbed/ (PD-009), with an archive copy.
// Record absent baseline entries (deliberate, reviewed like a re-bake; single process, NO --shards):
//   $env:DIA_RECORD_BASELINE = "1"; dia run googletest --layer cow --filter="SLOW_WeatherTestbedVerdict*" --all; Remove-Item Env:DIA_RECORD_BASELINE
#include <Testbeds/WeatherTestbed/Testing/WeatherTestbedRealWorlds.h>   // first: pulls the test import context
#include <gtest/gtest.h>

#include <Testbeds/WeatherTestbed/WeatherTestbedRunTable.h>
#include <Testbeds/WeatherTestbed/WeatherTestbedStormCell.h>
#include <Testbeds/WeatherTestbed/WeatherTestbedWeatherChecks.h>

#include <DraoiHexWorldSimRunner/Adapters/Weather/WeatherAdapter.h>
#include <DraoiHexWorldSimRunner/BaselineStore.h>
#include <DraoiHexWorldSimRunner/Testing/SlowVerdictHelper.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestExecutors.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>

#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>

using namespace CoW::WeatherTestbed;
namespace SR = Draoi::HexWorld::SimRunner;
namespace SRW = Draoi::HexWorld::SimRunner::Weather;
namespace WT = Draoi::HexWorld::Weather::Testing;

namespace
{
constexpr const char* kBaselineAsset = "Stages/WeatherTestbed/baseline.json";

bool RecordRequested()
{
    const char* v = std::getenv("DIA_RECORD_BASELINE");
    return v != nullptr && std::string(v) == "1";
}

bool LoadBaseline(const std::string& path, SR::BaselineStore& store, std::string& error)
{
    std::ifstream in(path, std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    Json::Value root;
    Json::Reader reader;
    if (!reader.parse(text.str(), root)) { error = path + " is not valid JSON"; return false; }
    SR::BaselineError err;
    if (!store.Load(root, err)) { error = path + ": " + err.message.AsCStr(); return false; }
    return true;
}

bool SaveBaseline(const std::string& path, const SR::BaselineStore& store, std::string& error)
{
    Json::Value root;
    if (!store.Serialize(root)) { error = "baseline serialise failed"; return false; }
    Json::StreamWriterBuilder b;
    b["indentation"] = "  ";
    b["precisionType"] = "significant";
    b["precision"] = 17;
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << Json::writeString(b, root) << "\n";
    if (!out) { error = "cannot write " + path; return false; }
    return true;
}
}  // namespace

TEST(SLOW_WeatherTestbedVerdict, CuratedWorldsSmall)
{
    Draoi::HexWorld::Weather::WeatherParameters params;
    std::string error;
    ASSERT_TRUE(Testing::LoadShippedWeatherParameters(WT::TestRegistry(), params, error)) << error;

    Testing::RealWorlds worlds;
    ASSERT_TRUE(worlds.Load(error)) << error;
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
    const SR::NameLookup names = registry.AsNameLookup();

    const std::string baselinePath = Testing::FindShippedAsset(kBaselineAsset);
    ASSERT_FALSE(baselinePath.empty()) << kBaselineAsset << " not found under Cluiche/Assets/CoW";
    SR::BaselineStore baseline;
    ASSERT_TRUE(LoadBaseline(baselinePath, baseline, error)) << error;
    const bool record = RecordRequested();

    SR::Testing::SlowRunOptions options;
    options.adapter = &adapter;
    options.source = &worlds.Source();
    options.outputDir = "out/CoW/weather_testbed";
    options.archiveDir = "out/CoW/weather_testbed/archive";
    options.reportFileName = "report_weather_testbed.json";
    options.names = &names;
    options.recordBaseline = record;   // only through DIA_RECORD_BASELINE=1; absent entries only, never overwrites

    SR::Testing::SlowVerdictOutcome outcome;
    SR::Testing::RunPlanForSlowTest(plan, registry, baseline, options, outcome);
    ASSERT_TRUE(outcome.run.executed) << outcome.run.error.AsCStr();
    SR::Testing::ExpectSlowVerdict(outcome);

    if (record)
    {
        ASSERT_TRUE(SaveBaseline(baselinePath, baseline, error)) << error;
        std::printf("[  BASELINE  ] wrote %u entries to %s\n", baseline.EntryCount(), baselinePath.c_str());
    }
}
