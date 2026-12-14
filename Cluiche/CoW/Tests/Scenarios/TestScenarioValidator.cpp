// Scenarios & Walkthrough plan rows 6-8 (AC 2, 3, 4, 16): one test per HexWorldEditor rule, degradation without a
// catalogue / vocabulary / world list (exactly one Warning each), never-throws and determinism.
// Spec: docs/specs/applications/cow/systems/weathertestbed/scenarios-and-walkthrough.md (ScenarioValidator).
#include <gtest/gtest.h>

#include <Shared/Scenarios/ScenarioValidator.h>
#include <Shared/Scenarios/Testing/FakeCatalogue.h>
#include <Shared/Scenarios/Testing/FakeVocabulary.h>

using namespace CoW::Scenarios;
using namespace CoW::Scenarios::Testing;

namespace
{
    Json::Value Valid()
    {
        Json::Value s(Json::objectValue);
        s["format"] = "cow.scenario";
        s["version"] = 1;
        s["id"] = "rain_shadow";
        s["world"] = "coast_range";
        s["watch"] = "The range blocks the wind.";
        s["setup"].append("cow.weather.load_preset name=rain_shadow");
        s["checks"].append("t2.shadow_present");
        s["checks"].append("t2.windward_gt_leeward");
        Json::Value step(Json::objectValue);
        step["overlays"].append("wind");
        step["text"] = "Find the wind.";
        step["check"] = "t2.windward_gt_leeward";
        s["walkthrough"].append(step);
        return s;
    }

    struct Rig
    {
        FakeCatalogue catalogue;
        FakeVocabulary vocabulary;
        FakeWorldIds worlds;
        ValidateContext ctx;

        Rig()
        {
            vocabulary.checks = { "t2.shadow_present", "t2.windward_gt_leeward" };
            vocabulary.overlays = { "wind", "precipitation" };
            worlds.worlds = { "coast_range", "dry_interior" };
            ctx.fileStem = "rain_shadow";
            ctx.catalogue = &catalogue;
            ctx.vocabulary = &vocabulary;
            ctx.worlds = &worlds;
        }
    };

    size_t Count(const Findings& f, const char* rule)
    {
        size_t n = 0;
        for (const Finding& x : f) { if (x.rule == rule) { ++n; } }
        return n;
    }

    const Finding* Get(const Findings& f, const char* rule)
    {
        for (const Finding& x : f) { if (x.rule == rule) { return &x; } }
        return nullptr;
    }
}

TEST(ScenarioValidator, AValidScenarioHasNoFindings)
{
    Rig rig;
    EXPECT_TRUE(Validate(Valid(), rig.ctx).empty());
}

TEST(ScenarioValidator, EnvelopeAndIdRules)
{
    Rig rig;
    Json::Value s = Valid();
    s["format"] = "other";
    EXPECT_EQ(Count(Validate(s, rig.ctx), "envelope"), 1u);

    s = Valid(); s["version"] = 2;
    EXPECT_EQ(Count(Validate(s, rig.ctx), "envelope"), 1u);

    s = Valid(); s.removeMember("id");
    EXPECT_EQ(Count(Validate(s, rig.ctx), "id_missing"), 1u);

    EXPECT_EQ(Count(Validate(Json::Value(Json::arrayValue), rig.ctx), "envelope"), 1u);
}

TEST(ScenarioValidator, UnknownKeysAreErrors)
{
    Rig rig;
    Json::Value s = Valid();
    s["surprise"] = 1;
    const Findings f = Validate(s, rig.ctx);
    ASSERT_EQ(Count(f, "unknown_key"), 1u);
    EXPECT_EQ(Get(f, "unknown_key")->jsonPath, "surprise");
    EXPECT_EQ(Get(f, "unknown_key")->severity, Severity::Error);
}

TEST(ScenarioValidator, IdMustEqualTheFileName)
{
    Rig rig;
    rig.ctx.fileStem = "something_else";
    const Findings f = Validate(Valid(), rig.ctx);
    ASSERT_EQ(Count(f, "id_filename"), 1u);
    EXPECT_EQ(Get(f, "id_filename")->jsonPath, "id");
}

TEST(ScenarioValidator, IdMustBeUniqueInTheFolder)
{
    Rig rig;
    rig.ctx.siblingIds = { "rain_shadow" };
    EXPECT_EQ(Count(Validate(Valid(), rig.ctx), "id_duplicate"), 1u);
}

TEST(ScenarioValidator, ModeMustBeInTheVocabulary)
{
    Rig rig;
    Json::Value s = Valid();
    s["mode"] = "controlled";
    EXPECT_EQ(Count(Validate(s, rig.ctx), "mode_unknown"), 1u);
    rig.vocabulary.modes = { "controlled" };
    EXPECT_EQ(Count(Validate(s, rig.ctx), "mode_unknown"), 0u);
}

TEST(ScenarioValidator, WorldMissingIsAnErrorAndNotFoundIsAWarning)
{
    Rig rig;
    Json::Value s = Valid(); s.removeMember("world");
    EXPECT_EQ(Count(Validate(s, rig.ctx), "world_missing"), 1u);

    s = Valid(); s["world"] = "nowhere";
    const Findings f = Validate(s, rig.ctx);
    ASSERT_EQ(Count(f, "world_not_found"), 1u);
    EXPECT_EQ(Get(f, "world_not_found")->severity, Severity::Warning);
    EXPECT_FALSE(HasErrors(f));
}

TEST(ScenarioValidator, EmptyWatchIsAWarning)
{
    Rig rig;
    Json::Value s = Valid(); s["watch"] = "";
    const Findings f = Validate(s, rig.ctx);
    ASSERT_EQ(Count(f, "watch_empty"), 1u);
    EXPECT_EQ(Get(f, "watch_empty")->severity, Severity::Warning);
}

TEST(ScenarioValidator, NoChecksAndDuplicateChecksAreWarnings)
{
    Rig rig;
    Json::Value s = Valid(); s["checks"] = Json::Value(Json::arrayValue);
    s["walkthrough"] = Json::Value(Json::arrayValue);
    EXPECT_EQ(Count(Validate(s, rig.ctx), "checks_none"), 1u);

    s = Valid(); s["checks"].append("t2.shadow_present");
    const Findings f = Validate(s, rig.ctx);
    ASSERT_EQ(Count(f, "check_duplicate"), 1u);
    EXPECT_EQ(Get(f, "check_duplicate")->severity, Severity::Warning);
}

TEST(ScenarioValidator, CheckMustBeInTheVocabulary)
{
    Rig rig;
    Json::Value s = Valid(); s["checks"].append("t9.nope");
    const Findings f = Validate(s, rig.ctx);
    ASSERT_EQ(Count(f, "check_unknown"), 1u);
    EXPECT_EQ(Get(f, "check_unknown")->jsonPath, "checks[2]");
}

TEST(ScenarioValidator, SetupLineParseErrorNamesTheEntry)
{
    Rig rig;
    Json::Value s = Valid(); s["setup"].append("cow.weather.params action=\"unterminated");
    const Findings f = Validate(s, rig.ctx);
    ASSERT_EQ(Count(f, "setup_parse"), 1u);
    EXPECT_EQ(Get(f, "setup_parse")->jsonPath, "setup[1]");
    EXPECT_EQ(Get(f, "setup_parse")->line, 2u);
}

TEST(ScenarioValidator, SetupCommandRules)
{
    Rig rig;
    Json::Value s = Valid();

    s["setup"] = Json::Value(Json::arrayValue); s["setup"].append("cow.nothing.here");
    EXPECT_EQ(Count(Validate(s, rig.ctx), "setup_unknown_command"), 1u);

    s["setup"] = Json::Value(Json::arrayValue); s["setup"].append("cow.weather.force action=storm cell=4 bogus=1");
    EXPECT_EQ(Count(Validate(s, rig.ctx), "setup_unknown_argument"), 1u);

    s["setup"] = Json::Value(Json::arrayValue); s["setup"].append("cow.weather.force action=storm");
    EXPECT_EQ(Count(Validate(s, rig.ctx), "setup_missing_required"), 1u);

    s["setup"] = Json::Value(Json::arrayValue); s["setup"].append("cow.weather.force action=storm cell=abc");
    EXPECT_EQ(Count(Validate(s, rig.ctx), "setup_wrong_type"), 1u);

    s["setup"] = Json::Value(Json::arrayValue); s["setup"].append("cow.weather.force action=storm cell=4 intensity=2");
    EXPECT_EQ(Count(Validate(s, rig.ctx), "setup_out_of_range"), 1u);

    s["setup"] = Json::Value(Json::arrayValue); s["setup"].append("cow.weather.force action=tornado cell=4");
    EXPECT_EQ(Count(Validate(s, rig.ctx), "setup_not_in_enum"), 1u);

    s["setup"] = Json::Value(Json::arrayValue); s["setup"].append("cow.weather.load_preset a b");
    EXPECT_EQ(Count(Validate(s, rig.ctx), "setup_too_many_positional"), 1u);

    s["setup"] = Json::Value(Json::arrayValue); s["setup"].append("cow.weather.load_preset rain_shadow");   // positional binds
    EXPECT_TRUE(Validate(s, rig.ctx).empty());
}

TEST(ScenarioValidator, ACommandMissingFromThisStagesExportIsAWarning)
{
    Rig rig;
    rig.catalogue.Mutable("cow.weather.load_preset")->inStageExport = false;
    const Findings f = Validate(Valid(), rig.ctx);
    ASSERT_EQ(Count(f, "setup_command_not_in_stage"), 1u);
    EXPECT_EQ(Get(f, "setup_command_not_in_stage")->severity, Severity::Warning);
    EXPECT_FALSE(HasErrors(f));
}

TEST(ScenarioValidator, MissingPerActionArgumentIsNotAFinding)
{
    // AC 4: the catalogue cannot express "required when action is X", so `action=set` without `key` is the handler's error.
    Rig rig;
    Json::Value s = Valid();
    s["setup"] = Json::Value(Json::arrayValue);
    s["setup"].append("cow.weather.params action=set");
    EXPECT_TRUE(Validate(s, rig.ctx).empty());
}

TEST(ScenarioValidator, WalkthroughOverlayMustBeInTheVocabulary)
{
    Rig rig;
    Json::Value s = Valid();
    s["walkthrough"][0]["overlays"].append("hologram");
    const Findings f = Validate(s, rig.ctx);
    ASSERT_EQ(Count(f, "overlay_unknown"), 1u);
    EXPECT_EQ(Get(f, "overlay_unknown")->jsonPath, "walkthrough[0].overlays[1]");
}

TEST(ScenarioValidator, WalkthroughCheckMustBeOneOfTheScenariosOwnChecks)
{
    Rig rig;
    Json::Value s = Valid();
    s["walkthrough"][0]["check"] = "t2.other";      // not among the scenario's checks (AC 16)
    const Findings f = Validate(s, rig.ctx);
    ASSERT_EQ(Count(f, "walkthrough_check"), 1u);
    EXPECT_TRUE(HasErrors(f));
}

TEST(ScenarioValidator, WalkthroughStepNeedsTextAndKnownKeys)
{
    Rig rig;
    Json::Value s = Valid();
    s["walkthrough"][0]["text"] = "";
    s["walkthrough"][0]["extra"] = true;
    const Findings f = Validate(s, rig.ctx);
    EXPECT_EQ(Count(f, "walkthrough_text"), 1u);
    EXPECT_EQ(Count(f, "unknown_key"), 1u);
}

TEST(ScenarioValidator, WithoutACatalogueExactlyOneWarningAndTheSetupRulesAreSkipped)
{
    Rig rig;
    rig.ctx.catalogue = nullptr;
    Json::Value s = Valid();
    s["setup"].append("cow.nothing.here");
    const Findings f = Validate(s, rig.ctx);
    EXPECT_EQ(Count(f, "catalogue_missing"), 1u);
    EXPECT_EQ(Count(f, "setup_unknown_command"), 0u);
    EXPECT_FALSE(HasErrors(f));
}

TEST(ScenarioValidator, WithoutAVocabularyExactlyOneWarningAndTheVocabularyRulesAreSkipped)
{
    Rig rig;
    rig.ctx.vocabulary = nullptr;
    Json::Value s = Valid();
    s["checks"].append("t9.nope");
    s["mode"] = "anything";
    s["walkthrough"][0]["overlays"].append("hologram");
    const Findings f = Validate(s, rig.ctx);
    EXPECT_EQ(Count(f, "vocabulary_missing"), 1u);
    EXPECT_EQ(Count(f, "check_unknown"), 0u);
    EXPECT_EQ(Count(f, "overlay_unknown"), 0u);
    EXPECT_EQ(Count(f, "mode_unknown"), 0u);
    EXPECT_FALSE(HasErrors(f));
}

TEST(ScenarioValidator, WithoutAWorldListExactlyOneWarning)
{
    Rig rig;
    rig.ctx.worlds = nullptr;
    Json::Value s = Valid(); s["world"] = "nowhere";
    const Findings f = Validate(s, rig.ctx);
    EXPECT_EQ(Count(f, "worlds_missing"), 1u);
    EXPECT_EQ(Count(f, "world_not_found"), 0u);
}

TEST(ScenarioValidator, SameInputGivesTheSameFindingsInTheSameOrder)
{
    Rig rig;
    Json::Value s = Valid();
    s["checks"].append("t9.nope");
    s["setup"].append("cow.weather.force action=storm");
    s["watch"] = "";
    s["walkthrough"][0]["check"] = "zzz";
    const Findings a = Validate(s, rig.ctx);
    const Findings b = Validate(s, rig.ctx);
    ASSERT_EQ(a.size(), b.size());
    ASSERT_GE(a.size(), 4u);
    for (size_t i = 0; i < a.size(); ++i)
    {
        EXPECT_EQ(a[i].rule, b[i].rule);
        EXPECT_EQ(a[i].jsonPath, b[i].jsonPath);
        EXPECT_EQ(a[i].message, b[i].message);
    }
}

TEST(ScenarioValidator, WrongTypedFieldsDoNotThrow)
{
    Rig rig;
    Json::Value s(Json::objectValue);
    s["format"] = "cow.scenario"; s["version"] = 1; s["id"] = "rain_shadow";
    s["world"] = 7; s["watch"] = 7; s["setup"] = "not an array"; s["checks"] = 5; s["walkthrough"] = "no";
    Findings f;
    EXPECT_NO_THROW(f = Validate(s, rig.ctx));
    EXPECT_TRUE(HasErrors(f));
}
