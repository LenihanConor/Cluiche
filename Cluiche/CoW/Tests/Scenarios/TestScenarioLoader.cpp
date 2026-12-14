// Scenarios & Walkthrough plan row 10 (AC 5, 6) and the library's degraded flag (row 19): a folder with one bad file loads the
// others and reports the bad one with its file; Warnings load with findings; an unregistered check rejects a file; BOM.
// Spec: docs/specs/applications/cow/systems/weathertestbed/scenarios-and-walkthrough.md (Loader).
#include <gtest/gtest.h>

#include <Shared/Scenarios/ScenarioLoader.h>
#include <Shared/Scenarios/Testing/FakeCatalogue.h>
#include <Shared/Scenarios/Testing/FakeFolderSource.h>
#include <Shared/Scenarios/Testing/FakeVocabulary.h>
#include <Testbeds/WeatherTestbed/WeatherTestbedWeatherChecks.h>

#include <DraoiHexWorldSimRunner/CheckRegistry.h>

using namespace CoW::Scenarios;
using namespace CoW::Scenarios::Testing;

namespace
{
    const char* kCheck = "weather_testbed.t2.shadow_present";

    std::string ScenarioJson(const char* id, const char* check = nullptr, const char* watch = "Watch this.")
    {
        Json::Value s(Json::objectValue);
        s["format"] = "cow.scenario";
        s["version"] = 1;
        s["id"] = id;
        s["world"] = "coast_range";
        s["watch"] = watch;
        s["setup"].append("cow.weather.load_preset name=rain_shadow");
        s["checks"].append(check != nullptr ? check : kCheck);
        return Json::FastWriter().write(s);
    }

    struct Rig
    {
        FakeFolderSource folder;
        FakeCatalogue catalogue;
        FakeVocabulary vocabulary;
        FakeWorldIds worlds;
        Draoi::HexWorld::SimRunner::CheckRegistry registry;
        ValidateContext ctx;

        Rig()
        {
            CoW::WeatherTestbed::WeatherTestbedWeatherChecks::RegisterAll(registry);
            vocabulary.checks = { kCheck, "weather_testbed.t2.windward_gt_leeward" };
            worlds.worlds = { "coast_range" };
            ctx.catalogue = &catalogue;
            ctx.vocabulary = &vocabulary;
            ctx.worlds = &worlds;
        }
        LoadResult Load()
        {
            LoadResult r;
            LoadScenarioFolder(folder, ctx, &registry, r);
            return r;
        }
    };
}

TEST(ScenarioLoader, AnEmptyFolderLoadsNothing)
{
    Rig rig;
    const LoadResult r = rig.Load();
    EXPECT_TRUE(r.valid.empty());
    EXPECT_TRUE(r.rejected.empty());
    EXPECT_TRUE(r.findings.empty());
}

TEST(ScenarioLoader, LoadsEveryValidFileInNameOrder)
{
    Rig rig;
    rig.folder.Add("b_second.scenario.json", ScenarioJson("b_second"));
    rig.folder.Add("a_first.scenario.json", ScenarioJson("a_first"));
    const LoadResult r = rig.Load();
    ASSERT_EQ(r.valid.size(), 2u);
    EXPECT_EQ(r.valid[0].id, "a_first");
    EXPECT_EQ(r.valid[1].id, "b_second");
    EXPECT_EQ(r.valid[0].world, "coast_range");
    EXPECT_EQ(r.valid[0].setup.size(), 1u);
}

TEST(ScenarioLoader, OneBadFileIsRejectedAndTheOthersStillLoad)
{
    Rig rig;
    rig.folder.Add("good.scenario.json", ScenarioJson("good"));
    rig.folder.Add("broken.scenario.json", "{ this is not json");
    rig.folder.Add("wrong_id.scenario.json", ScenarioJson("some_other_id"));
    const LoadResult r = rig.Load();
    ASSERT_EQ(r.valid.size(), 1u);
    EXPECT_EQ(r.valid[0].id, "good");
    ASSERT_EQ(r.rejected.size(), 2u);
    bool brokeParse = false, brokeId = false;
    for (const FileFinding& f : r.findings)
    {
        brokeParse = brokeParse || (f.file == "broken.scenario.json" && f.finding.rule == "json_parse");
        brokeId = brokeId || (f.file == "wrong_id.scenario.json" && f.finding.rule == "id_filename");
    }
    EXPECT_TRUE(brokeParse);
    EXPECT_TRUE(brokeId);
}

TEST(ScenarioLoader, AnUnreadableFileIsRejected)
{
    Rig rig;
    rig.folder.AddUnreadable("locked.scenario.json");
    rig.folder.Add("good.scenario.json", ScenarioJson("good"));
    const LoadResult r = rig.Load();
    EXPECT_EQ(r.valid.size(), 1u);
    ASSERT_EQ(r.rejected.size(), 1u);
    EXPECT_EQ(r.rejected[0], "locked.scenario.json");
}

TEST(ScenarioLoader, WarningsLoadAndKeepTheirFindings)
{
    Rig rig;
    rig.folder.Add("quiet.scenario.json", ScenarioJson("quiet", nullptr, ""));   // empty watch is a Warning
    const LoadResult r = rig.Load();
    ASSERT_EQ(r.valid.size(), 1u);
    EXPECT_TRUE(r.rejected.empty());
    ASSERT_EQ(r.findings.size(), 1u);
    EXPECT_EQ(r.findings[0].finding.rule, "watch_empty");
    EXPECT_EQ(r.findings[0].finding.severity, Severity::Warning);
}

TEST(ScenarioLoader, ACheckThatIsNotRegisteredRejectsTheFile)
{
    Rig rig;
    rig.vocabulary.checks.insert("weather_testbed.t9.not_registered");   // in the vocabulary, but no check object
    rig.folder.Add("ghost.scenario.json", ScenarioJson("ghost", "weather_testbed.t9.not_registered"));
    const LoadResult r = rig.Load();
    EXPECT_TRUE(r.valid.empty());
    ASSERT_EQ(r.rejected.size(), 1u);
    bool found = false;
    for (const FileFinding& f : r.findings) { found = found || f.finding.rule == "check_unregistered"; }
    EXPECT_TRUE(found);
}

TEST(ScenarioLoader, ATwinIdInTheSameFolderIsRejected)
{
    Rig rig;
    // Two files cannot share a stem, so the duplicate comes from the file stem differing from a sibling id: the second file
    // declares the first file's id and is rejected for both the stem and the duplicate.
    rig.folder.Add("one.scenario.json", ScenarioJson("one"));
    rig.folder.Add("two.scenario.json", ScenarioJson("one"));
    const LoadResult r = rig.Load();
    EXPECT_EQ(r.valid.size(), 1u);
    ASSERT_EQ(r.rejected.size(), 1u);
    EXPECT_EQ(r.rejected[0], "two.scenario.json");
}

TEST(ScenarioLoader, AByteOrderMarkIsTolerated)
{
    Rig rig;
    rig.folder.Add("bom.scenario.json", std::string("\xEF\xBB\xBF") + ScenarioJson("bom"));
    const LoadResult r = rig.Load();
    EXPECT_EQ(r.valid.size(), 1u);
    EXPECT_TRUE(r.rejected.empty());
}

TEST(ScenarioLoader, WithoutARegistryCheckIdsAreNotCheckedAgainstIt)
{
    Rig rig;
    rig.vocabulary.checks.insert("anything.at.all");
    rig.folder.Add("free.scenario.json", ScenarioJson("free", "anything.at.all"));
    LoadResult r;
    LoadScenarioFolder(rig.folder, rig.ctx, nullptr, r);
    EXPECT_EQ(r.valid.size(), 1u);
}

TEST(ScenarioLibrary, LoadFindAndReloadTrackTheFolderAndTheDegradedFlag)
{
    Rig rig;
    rig.folder.Add("good.scenario.json", ScenarioJson("good"));
    ScenarioLibrary::Sources sources;
    sources.folder = &rig.folder;
    sources.context = rig.ctx;
    sources.registry = &rig.registry;
    ScenarioLibrary library(sources);

    EXPECT_FALSE(library.IsDegraded());
    EXPECT_EQ(library.Find("good"), nullptr);          // nothing loaded until Load()
    library.Load();
    ASSERT_NE(library.Find("good"), nullptr);
    EXPECT_EQ(library.Find("good")->world, "coast_range");
    EXPECT_EQ(library.Find("missing"), nullptr);
    EXPECT_FALSE(library.IsDegraded());

    rig.folder.Add("broken.scenario.json", "nope");
    library.Load();                                    // reload picks the bad file up
    EXPECT_TRUE(library.IsDegraded());
    EXPECT_NE(library.Find("good"), nullptr);          // the good one survives
}
