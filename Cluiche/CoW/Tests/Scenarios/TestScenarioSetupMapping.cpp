// Scenarios & Walkthrough plan row 25 (AC 19): a scenario's setup lines map to the typed SimRunner weather setup steps a plan
// run carries, and the shipped scenarios agree with the plan runs they mirror (T2 to R5a, T6 to R6, T8 to R3, T3 to R4's storm
// influence; the presets load the same preset names). The mapping is also the headless conversion: a line with no typed
// step is reported unsupported.
// Spec: docs/specs/applications/cow/systems/weathertestbed/scenarios-and-walkthrough.md (HeadlessCommandSink, AC 19).
#include <gtest/gtest.h>

#include <Shared/Scenarios/HeadlessSetup.h>
#include <Shared/Scenarios/ScenarioLoader.h>
#include <Shared/Scenarios/ScenarioVocabulary.h>
#include <Shared/Scenarios/Testing/FakeCatalogue.h>
#include <Shared/Scenarios/Testing/FakeVocabulary.h>
#include <Testbeds/WeatherTestbed/WeatherTestbedRunTable.h>

#include <DraoiHexWorldSimRunner/Adapters/Weather/WeatherSetup.h>

#include <filesystem>

using namespace CoW::Scenarios;
using namespace CoW::Scenarios::Testing;
namespace SR = Draoi::HexWorld::SimRunner;
namespace SRW = Draoi::HexWorld::SimRunner::Weather;

namespace
{
    std::filesystem::path RepoRoot()
    {
        std::error_code ec;
        std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
        while (!dir.empty())
        {
            if (std::filesystem::exists(dir / "Cluiche/Assets/CoW/Stages/WeatherTestbed/scenarios", ec)) { return dir; }
            if (dir == dir.parent_path()) { break; }
            dir = dir.parent_path();
        }
        return {};
    }

    const SR::SetupCommand& OnlySetup(const SR::RunSpec& run)
    {
        EXPECT_EQ(run.setup.Size(), 1u) << run.id.AsCStr();
        return run.setup[0];
    }

    bool SameStep(const SR::SetupCommand& a, const SR::SetupCommand& b)
    {
        if (!(a.name == b.name) || a.week != b.week || a.args.Size() != b.args.Size()) { return false; }
        for (unsigned int i = 0; i < a.args.Size(); ++i)
        {
            if (!(a.args[i].key == b.args[i].key) || a.args[i].isText != b.args[i].isText) { return false; }
            if (a.args[i].isText ? std::strcmp(a.args[i].text.AsCStr(), b.args[i].text.AsCStr()) != 0 : a.args[i].number != b.args[i].number) { return false; }
        }
        return true;
    }

    double NumberArg(const SR::SetupCommand& c, const char* key)
    {
        for (unsigned int i = 0; i < c.args.Size(); ++i)
        {
            if (c.args[i].key == Dia::Core::StringCRC(key)) { return c.args[i].number; }
        }
        ADD_FAILURE() << "no arg " << key;
        return 0.0;
    }

    Scenario Shipped(const char* id)
    {
        ScenarioVocabulary vocabulary;
        std::string error;
        EXPECT_TRUE(vocabulary.LoadFromFile((RepoRoot() / "Cluiche/Assets/CoW/Stages/WeatherTestbed/scenarios/vocabulary.json").string().c_str(), error)) << error;
        FakeCatalogue catalogue;
        FakeWorldIds worlds;
        worlds.worlds = { "coast_range", "dry_interior" };
        ValidateContext ctx;
        ctx.catalogue = &catalogue;
        ctx.vocabulary = &vocabulary;
        ctx.worlds = &worlds;
        DirectoryFolderSource folder((RepoRoot() / "Cluiche/Assets/CoW/Stages/WeatherTestbed/scenarios").string());
        LoadResult result;
        LoadScenarioFolder(folder, ctx, nullptr, result);
        for (const Scenario& s : result.valid) { if (s.id == id) { return s; } }
        ADD_FAILURE() << "scenario not found: " << id;
        return Scenario();
    }
}

TEST(HeadlessSetup, MapsLoadPresetToApplyPreset)
{
    FakeCatalogue catalogue;
    SR::SetupCommand step;
    std::string error;
    ASSERT_TRUE(MapSetupLine("cow.weather.load_preset name=drought", &catalogue, step, error)) << error;
    EXPECT_TRUE(SameStep(step, SRW::MakeApplyPreset("drought")));
}

TEST(HeadlessSetup, MapsParamsSetToSetParameter)
{
    FakeCatalogue catalogue;
    SR::SetupCommand step;
    std::string error;
    ASSERT_TRUE(MapSetupLine("cow.weather.params action=set key=boundary.edge_inflow value=0", &catalogue, step, error)) << error;
    EXPECT_TRUE(SameStep(step, SRW::MakeSetParameter("boundary.edge_inflow", 0.0)));
}

TEST(HeadlessSetup, MapsForceStormToAStormForcing)
{
    FakeCatalogue catalogue;
    SR::SetupCommand step;
    std::string error;
    ASSERT_TRUE(MapSetupLine("cow.weather.force action=storm cell=412 intensity=0.5 weeks=3", &catalogue, step, error)) << error;
    EXPECT_TRUE(SameStep(step, SRW::MakeStormForcing(412, 0.5, 3)));
}

TEST(HeadlessSetup, PositionalValuesBindThroughTheCatalogue)
{
    FakeCatalogue catalogue;
    SR::SetupCommand step;
    std::string error;
    ASSERT_TRUE(MapSetupLine("cow.weather.load_preset rain_shadow", &catalogue, step, error)) << error;
    EXPECT_TRUE(SameStep(step, SRW::MakeApplyPreset("rain_shadow")));
}

TEST(HeadlessSetup, ALineWithNoTypedStepIsReportedUnsupportedNamingTheCommand)
{
    FakeCatalogue catalogue;
    SR::SetupCommand step;
    std::string error;
    EXPECT_FALSE(MapSetupLine("cow.weather.wind action=clear", &catalogue, step, error));
    EXPECT_NE(error.find("cow.weather.wind"), std::string::npos) << error;
    error.clear();
    EXPECT_FALSE(MapSetupLine("cow.weather.params action=reload", &catalogue, step, error));
    EXPECT_NE(error.find("reload"), std::string::npos) << error;
    error.clear();
    EXPECT_FALSE(MapSetupLine("cow.gamespeed.set_speed tier=0", &catalogue, step, error));
    EXPECT_NE(error.find("cow.gamespeed.set_speed"), std::string::npos) << error;
}

TEST(HeadlessSetup, AMalformedOrIncompleteLineIsRefusedWithAReason)
{
    FakeCatalogue catalogue;
    SR::SetupCommand step;
    std::string error;
    EXPECT_FALSE(MapSetupLine("cow.weather.load_preset name=\"unterminated", &catalogue, step, error));
    EXPECT_FALSE(error.empty());
    error.clear();
    EXPECT_FALSE(MapSetupLine("cow.weather.params action=set value=1", &catalogue, step, error));   // no key
    EXPECT_NE(error.find("key"), std::string::npos) << error;
    error.clear();
    EXPECT_FALSE(MapSetupLine("cow.weather.force action=storm intensity=0.5", &catalogue, step, error));   // no cell
    EXPECT_NE(error.find("cell"), std::string::npos) << error;
    error.clear();
    EXPECT_FALSE(MapSetupLine("cow.weather.force action=storm cell=<chosen>", &catalogue, step, error));   // unresolved placeholder
    EXPECT_FALSE(error.empty());
}

// ---- AC 19: the shipped scenarios agree with the plan runs --------------------------------------------------------------

TEST(HeadlessSetupAgreement, ShippedScenariosMatchTheRunPlanSetup)
{
    const SR::RunPlan plan = CoW::WeatherTestbed::BuildRunPlan(412);
    FakeCatalogue catalogue;
    struct Pair { const char* scenario; const char* run; };
    const Pair pairs[] = {
        { "weather_testbed_t2_rain_shadow", "R5a" },
        { "weather_testbed_t6_droughts", "R6" },
        { "weather_testbed_t8_boundary", "R3" },
    };
    for (const Pair& p : pairs)
    {
        const Scenario s = Shipped(p.scenario);
        const int runIndex = plan.FindRun(p.run);
        ASSERT_GE(runIndex, 0) << p.run;
        ASSERT_EQ(s.setup.size(), 1u) << p.scenario;
        SR::SetupCommand step;
        std::string error;
        ASSERT_TRUE(MapSetupLine(s.setup[0], &catalogue, step, error)) << p.scenario << ": " << error;
        EXPECT_TRUE(SameStep(step, OnlySetup(plan.runs[runIndex]))) << p.scenario << " does not match run " << p.run;
    }
}

TEST(HeadlessSetupAgreement, TheStormScenarioSeedsTheSameStormInfluenceAsRunR4)
{
    const SR::RunPlan plan = CoW::WeatherTestbed::BuildRunPlan(412);
    const int r4 = plan.FindRun("R4");
    ASSERT_GE(r4, 0);
    const SR::SetupCommand& planStep = OnlySetup(plan.runs[r4]);

    const Scenario s = Shipped("weather_testbed_t3_storm_movement");
    ASSERT_EQ(s.setup.size(), 1u);
    std::string line = s.setup[0];
    const size_t at = line.find(kChosenPlaceholder);
    ASSERT_NE(at, std::string::npos);
    line.replace(at, std::strlen(kChosenPlaceholder), "412");   // the runner resolves the chosen cell the same way R4 does

    FakeCatalogue catalogue;
    SR::SetupCommand step;
    std::string error;
    ASSERT_TRUE(MapSetupLine(line, &catalogue, step, error)) << error;
    // Both seed the same storm through the real path: a one-week storm influence of the same strength and radius.
    EXPECT_TRUE(SameStep(step, planStep));
    EXPECT_TRUE(step.name == SRW::MakeStormInfluence(0, 1.0, 0).name);
    EXPECT_EQ(NumberArg(step, "cell"), 412.0);
    EXPECT_EQ(NumberArg(step, "strength"), CoW::WeatherTestbed::kStormStrength);
    EXPECT_EQ(NumberArg(step, "radius"), static_cast<double>(CoW::WeatherTestbed::kStormRadius));
}

TEST(HeadlessSetup, StormInfluenceLinesMapAndOtherInfluenceFormsAreUnsupported)
{
    FakeCatalogue catalogue;
    SR::SetupCommand step;
    std::string error;
    ASSERT_TRUE(MapSetupLine("cow.weather.influence action=add kind=storm strength=0.5 weeks=1 centre=7 radius=2", &catalogue, step, error)) << error;
    EXPECT_TRUE(SameStep(step, SRW::MakeStormInfluence(7, 0.5, 2)));

    error.clear();
    EXPECT_FALSE(MapSetupLine("cow.weather.influence action=add kind=warmer strength=0.5 weeks=1 centre=7 radius=2", &catalogue, step, error));
    EXPECT_NE(error.find("storm"), std::string::npos) << error;
    error.clear();
    EXPECT_FALSE(MapSetupLine("cow.weather.influence action=add kind=storm strength=0.5 weeks=4 centre=7 radius=2", &catalogue, step, error));
    EXPECT_NE(error.find("weeks"), std::string::npos) << error;
    error.clear();
    EXPECT_FALSE(MapSetupLine("cow.weather.influence action=clear", &catalogue, step, error));
    EXPECT_FALSE(error.empty());
}

TEST(HeadlessSetupAgreement, EveryShippedSetupLineMapsOrIsAnExplicitlyUnsupportedCommand)
{
    FakeCatalogue catalogue;
    const char* ids[] = {
        "weather_testbed_p_coastal_storm", "weather_testbed_p_drought", "weather_testbed_p_rain_shadow",
        "weather_testbed_p_spring_melt", "weather_testbed_p_winter_snow", "weather_testbed_t1_coastal_rain",
        "weather_testbed_t4_seasons", "weather_testbed_t5_spring_flood", "weather_testbed_t7_variability",
        "weather_testbed_t9_determinism",
    };
    for (const char* id : ids)
    {
        const Scenario s = Shipped(id);
        for (const std::string& line : s.setup)
        {
            SR::SetupCommand step;
            std::string error;
            EXPECT_TRUE(MapSetupLine(line, &catalogue, step, error)) << id << ": " << line << ": " << error;
        }
    }
}
