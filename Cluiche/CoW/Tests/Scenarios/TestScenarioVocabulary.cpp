// Scenarios & Walkthrough plan rows 21, 22 and 24 (AC 7, 16 shipped): the vocabulary loader, the two-way sync between the
// vocabulary and what is registered (the weather checks, the shared view's layers and wind overlay), and the fourteen shipped
// scenario files loading with no findings against the real vocabulary, registry and world ids.
// Spec: docs/specs/applications/cow/systems/weathertestbed/scenarios-and-walkthrough.md (vocabulary.json, content).
#include <gtest/gtest.h>

#include <Shared/Scenarios/ScenarioLoader.h>
#include <Shared/Scenarios/ScenarioVocabulary.h>
#include <Shared/Scenarios/Testing/FakeCatalogue.h>
#include <Shared/Scenarios/Testing/FakeVocabulary.h>
#include <Testbeds/WeatherTestbed/WeatherTestbedWeatherChecks.h>
#include <World/Weather/Debug/WeatherWindOverlay.h>

#include <DraoiHexWorldSimRunner/CheckRegistry.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>

using namespace CoW::Scenarios;
using namespace CoW::Scenarios::Testing;

namespace
{
    const size_t kShippedScenarioCount = 14;

    // The repo root, found from this file (the tests' working directory is not the repo root).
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
    std::string Path(const char* relative) { return (RepoRoot() / relative).string(); }
    std::string ScenarioFolderPath() { return Path("Cluiche/Assets/CoW/Stages/WeatherTestbed/scenarios"); }
    std::string VocabularyPath() { return Path("Cluiche/Assets/CoW/Stages/WeatherTestbed/scenarios/vocabulary.json"); }
    std::string ViewConfigPath() { return Path("Cluiche/Assets/CoW/Global/Weather/weather_view.json"); }

    Json::Value Parse(const char* text)
    {
        Json::Value v;
        Json::CharReaderBuilder builder;
        std::string errors;
        std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
        EXPECT_TRUE(reader->parse(text, text + std::strlen(text), &v, &errors)) << errors;
        return v;
    }

    ScenarioVocabulary ShippedVocabulary()
    {
        ScenarioVocabulary v;
        std::string error;
        EXPECT_TRUE(v.LoadFromFile(VocabularyPath().c_str(), error)) << error;
        return v;
    }
}

TEST(ScenarioVocabulary, LoadsChecksOverlaysAndModes)
{
    ScenarioVocabulary v;
    std::string error;
    ASSERT_TRUE(v.LoadFromJson(Parse(R"({"format":"cow.scenario_vocabulary","version":1,"modes":["live"],
        "overlays":[{"id":"rain","kind":"layer","target":"weather.precipitation"},{"id":"wind","kind":"overlay","target":"weather.wind"}],
        "checks":["a.b"]})"), error)) << error;
    EXPECT_TRUE(v.HasCheck("a.b"));
    EXPECT_FALSE(v.HasCheck("a.c"));
    EXPECT_TRUE(v.HasMode("live"));
    EXPECT_TRUE(v.HasOverlay("rain"));
    EXPECT_FALSE(v.HasOverlay("weather.precipitation"));   // ids are the short ids, not the view ids

    ViewTarget t;
    ASSERT_TRUE(v.Resolve("rain", t));
    EXPECT_EQ(t.kind, ViewTargetKind::Layer);
    EXPECT_EQ(t.viewId, "weather.precipitation");
    ASSERT_TRUE(v.Resolve("wind", t));
    EXPECT_EQ(t.kind, ViewTargetKind::Overlay);
    ASSERT_EQ(v.OverlayViewIds().size(), 1u);
    EXPECT_EQ(v.OverlayViewIds()[0], "weather.wind");
    EXPECT_FALSE(v.Resolve("nope", t));
}

TEST(ScenarioVocabulary, RefusesBadFilesAndStaysEmpty)
{
    const char* bad[] = {
        R"([])",
        R"({"format":"other","version":1,"modes":[],"overlays":[],"checks":[]})",
        R"({"format":"cow.scenario_vocabulary","version":2,"modes":[],"overlays":[],"checks":[]})",
        R"({"format":"cow.scenario_vocabulary","version":1,"modes":[],"overlays":[],"checks":["a","a"]})",
        R"({"format":"cow.scenario_vocabulary","version":1,"modes":[],"overlays":[{"id":"x","kind":"sprite","target":"t"}],"checks":[]})",
        R"({"format":"cow.scenario_vocabulary","version":1,"modes":[],"overlays":[{"id":"x","kind":"layer"}],"checks":[]})",
        R"({"format":"cow.scenario_vocabulary","version":1,"modes":[],"overlays":[
            {"id":"x","kind":"layer","target":"a"},{"id":"x","kind":"layer","target":"b"}],"checks":[]})",
        R"({"format":"cow.scenario_vocabulary","version":1,"overlays":[],"checks":[]})",
    };
    for (const char* text : bad)
    {
        ScenarioVocabulary v;
        std::string error;
        EXPECT_FALSE(v.LoadFromJson(Parse(text), error)) << text;
        EXPECT_FALSE(error.empty()) << text;
        EXPECT_TRUE(v.Checks().empty());
        EXPECT_TRUE(v.Targets().empty());
    }
    ScenarioVocabulary v;
    std::string error;
    EXPECT_FALSE(v.LoadFromFile("Cluiche/does/not/exist.json", error));
}

TEST(ScenarioVocabulary, ShippedChecksMatchTheRegisteredWeatherChecksBothWays)
{
    const ScenarioVocabulary v = ShippedVocabulary();
    std::set<std::string> registered;
    for (const Draoi::HexWorld::SimRunner::ICheck* check : CoW::WeatherTestbed::WeatherTestbedWeatherChecks::AllChecks())
    {
        Dia::Core::Containers::String128 name;
        ASSERT_TRUE(CoW::WeatherTestbed::WeatherTestbedWeatherChecks::NameOf(check->Id(), name));
        registered.insert(name.AsCStr());
    }
    EXPECT_FALSE(registered.empty());
    for (const std::string& id : registered) { EXPECT_TRUE(v.HasCheck(id)) << "registered but not in the vocabulary: " << id; }
    for (const std::string& id : v.Checks()) { EXPECT_EQ(registered.count(id), 1u) << "in the vocabulary but not registered: " << id; }
}

#ifdef DIA_DEBUG   // WeatherWindOverlay exists only in DIA_DEBUG builds
TEST(ScenarioVocabulary, ShippedViewTargetsExistInTheSharedView)
{
    const ScenarioVocabulary v = ShippedVocabulary();

    std::ifstream in(ViewConfigPath(), std::ios::binary);
    ASSERT_TRUE(in.good());
    Json::Value view;
    std::string errors;
    Json::CharReaderBuilder viewBuilder;
    ASSERT_TRUE(Json::parseFromStream(viewBuilder, in, &view, &errors)) << errors;
    std::set<std::string> layers;
    for (const Json::Value& f : view["fields"]) { layers.insert(f["id"].asString()); }
    ASSERT_FALSE(layers.empty());

    const std::string windOverlay = CoW::WeatherDebug::WeatherWindOverlay::OverlayIdText();
    for (const auto& kv : v.Targets())
    {
        if (kv.second.kind == ViewTargetKind::Layer)
        {
            EXPECT_EQ(layers.count(kv.second.viewId), 1u) << kv.first << " -> " << kv.second.viewId << " is not a layer of the weather view";
        }
        else
        {
            EXPECT_EQ(kv.second.viewId, windOverlay) << kv.first << " is not the wind overlay of the weather view";
        }
    }
}

#endif // DIA_DEBUG

TEST(ScenarioVocabulary, TheFourteenShippedScenariosLoadWithNoFindings)
{
    const ScenarioVocabulary vocabulary = ShippedVocabulary();
    FakeCatalogue catalogue;
    FakeWorldIds worlds;
    worlds.worlds = { "coast_range", "dry_interior" };
    Draoi::HexWorld::SimRunner::CheckRegistry registry;
    CoW::WeatherTestbed::WeatherTestbedWeatherChecks::RegisterAll(registry);

    ValidateContext ctx;
    ctx.catalogue = &catalogue;
    ctx.vocabulary = &vocabulary;
    ctx.worlds = &worlds;
    DirectoryFolderSource folder(ScenarioFolderPath());
    LoadResult result;
    LoadScenarioFolder(folder, ctx, &registry, result);

    for (const FileFinding& f : result.findings)
    {
        ADD_FAILURE() << f.file << ": [" << f.finding.rule << "] " << f.finding.jsonPath << " " << f.finding.message;
    }
    EXPECT_TRUE(result.rejected.empty());
    EXPECT_EQ(result.valid.size(), kShippedScenarioCount);
}

TEST(ScenarioVocabulary, ShippedContentRules)
{
    const ScenarioVocabulary vocabulary = ShippedVocabulary();
    FakeCatalogue catalogue;
    FakeWorldIds worlds;
    worlds.worlds = { "coast_range", "dry_interior" };
    ValidateContext ctx;
    ctx.catalogue = &catalogue;
    ctx.vocabulary = &vocabulary;
    ctx.worlds = &worlds;
    DirectoryFolderSource folder(ScenarioFolderPath());
    LoadResult result;
    LoadScenarioFolder(folder, ctx, nullptr, result);
    ASSERT_EQ(result.valid.size(), kShippedScenarioCount);

    std::set<std::string> ids;
    for (const Scenario& s : result.valid)
    {
        ids.insert(s.id);
        EXPECT_FALSE(s.watch.empty()) << s.id;
        EXPECT_GE(s.walkthrough.size(), 1u) << s.id;
        EXPECT_LE(s.walkthrough.size(), 4u) << s.id;
        EXPECT_FALSE(s.checks.empty()) << s.id;
        // The watch text points at overlays and the GoogleTest, not at the removed check lines or the removed run command.
        EXPECT_EQ(s.watch.find("check line"), std::string::npos) << s.id;
        EXPECT_EQ(s.watch.find("cow.weathertestbed.run"), std::string::npos) << s.id;
        // Cell choice is by preset or the <chosen> placeholder, never an inline selector.
        for (const std::string& line : s.setup)
        {
            EXPECT_EQ(line.find("selector="), std::string::npos) << s.id << ": " << line;
            EXPECT_EQ(line.find("region="), std::string::npos) << s.id << ": " << line;
        }
    }
    EXPECT_EQ(ids.count("weather_testbed_t2_rain_shadow"), 1u);
    EXPECT_EQ(ids.count("weather_testbed_p_drought"), 1u);

    const auto find = [&result](const char* id) -> const Scenario*
    {
        for (const Scenario& s : result.valid) { if (s.id == id) { return &s; } }
        return nullptr;
    };
    const Scenario* t2 = find("weather_testbed_t2_rain_shadow");
    ASSERT_NE(t2, nullptr);
    bool repeatable = false;
    for (const std::string& c : t2->checks) { repeatable = repeatable || c == "weather_testbed.t2.shadow_repeatable"; }
    EXPECT_TRUE(repeatable);

    const Scenario* t3 = find("weather_testbed_t3_storm_movement");
    ASSERT_NE(t3, nullptr);
    ASSERT_EQ(t3->setup.size(), 1u);
    EXPECT_NE(t3->setup[0].find("<chosen>"), std::string::npos);
    EXPECT_EQ(t3->checks.size(), 5u);
}
