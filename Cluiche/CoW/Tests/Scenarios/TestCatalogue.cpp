// Scenarios & Walkthrough plan row 5 (AC 1 positional binding, AC 4 groundwork): ICommandCatalogue, BindPositional,
// CheckArguments and ToJsonArgs over a catalogue shaped like DraoiHexWorldWeather's consolidated commands.
#include <gtest/gtest.h>

#include <Shared/Scenarios/Catalogue.h>
#include <Shared/Scenarios/Testing/FakeCatalogue.h>

using namespace CoW::Scenarios;
using CoW::Scenarios::Testing::FakeCatalogue;

namespace
{
    CommandLine Line(const char* text)
    {
        CommandLine line;
        ParseError error;
        EXPECT_TRUE(ParseCommandLine(text, line, error)) << error.message;
        return line;
    }

    bool Has(const std::vector<ArgProblem>& problems, const char* rule)
    {
        for (const ArgProblem& p : problems) { if (p.rule == rule) { return true; } }
        return false;
    }
}

TEST(ScenarioCatalogue, PositionalBindsToTheDeclaredOrder)
{
    FakeCatalogue cat;
    CommandLine line = Line("cow.weather.load_preset rain_shadow");
    EXPECT_TRUE(BindPositional(line, *cat.Find(line.name)).empty());
    ASSERT_EQ(line.args.size(), 1u);
    EXPECT_FALSE(line.args[0].positional);
    EXPECT_EQ(line.args[0].key, "name");
}

TEST(ScenarioCatalogue, PositionalSkipsArgumentsAlreadyNamed)
{
    FakeCatalogue cat;
    CommandLine line = Line("cow.weather.force cell=412 storm");
    EXPECT_TRUE(BindPositional(line, *cat.Find(line.name)).empty());
    EXPECT_EQ(line.args[1].key, "action");   // 'action' is first in the declared order and is free
    EXPECT_EQ(line.args[1].value, "storm");
}

TEST(ScenarioCatalogue, TooManyPositionalIsReported)
{
    FakeCatalogue cat;
    CommandLine line = Line("cow.weather.load_preset a b");
    const std::vector<ArgProblem> problems = BindPositional(line, *cat.Find(line.name));
    ASSERT_EQ(problems.size(), 1u);
    EXPECT_EQ(problems[0].rule, "too_many_positional");
}

TEST(ScenarioCatalogue, ArgumentChecksNameEachProblem)
{
    FakeCatalogue cat;
    const CommandSpec& force = *cat.Find("cow.weather.force");
    EXPECT_TRUE(Has(CheckArguments(Line("cow.weather.force action=storm cell=4 bogus=1"), force), "unknown_argument"));
    EXPECT_TRUE(Has(CheckArguments(Line("cow.weather.force action=storm"), force), "missing_required"));
    EXPECT_TRUE(Has(CheckArguments(Line("cow.weather.force action=storm cell=abc"), force), "wrong_type"));
    EXPECT_TRUE(Has(CheckArguments(Line("cow.weather.force action=storm cell=4 intensity=1.5"), force), "out_of_range"));
    EXPECT_TRUE(Has(CheckArguments(Line("cow.weather.force action=tornado cell=4"), force), "not_in_enum"));
    EXPECT_TRUE(CheckArguments(Line("cow.weather.force action=storm cell=4 intensity=1.0 weeks=3"), force).empty());
}

TEST(ScenarioCatalogue, MissingPerActionArgumentIsNotACatalogueProblem)
{
    FakeCatalogue cat;
    // The catalogue cannot say "required when action is X" (AC 4 known limit). `cow.weather.params action=set` without
    // `key` is the real case: every argument but `action` is optional in the registration, so the handler reports it at
    // run time. (`cow.weather.force` declares `cell` required outright, so that one is caught here.)
    const CommandSpec& params = *cat.Find("cow.weather.params");
    EXPECT_TRUE(CheckArguments(Line("cow.weather.params action=set"), params).empty());
}

TEST(ScenarioCatalogue, TheChosenPlaceholderSkipsTheTypeCheck)
{
    FakeCatalogue cat;
    EXPECT_TRUE(CheckArguments(Line("cow.weather.force action=storm cell=<chosen> intensity=1 weeks=3"),
                               *cat.Find("cow.weather.force")).empty());
}

TEST(ScenarioCatalogue, ToJsonArgsFollowsTheDeclaredTypes)
{
    FakeCatalogue cat;
    CommandLine line = Line("cow.weather.force action=storm cell=412 intensity=1.0 weeks=3");
    Json::Value json;
    std::string error;
    ASSERT_TRUE(ToJsonArgs(line, cat.Find(line.name), json, error)) << error;
    EXPECT_EQ(json["action"].asString(), "storm");
    EXPECT_TRUE(json["cell"].isIntegral());
    EXPECT_EQ(json["cell"].asInt(), 412);
    EXPECT_TRUE(json["intensity"].isDouble());
    EXPECT_DOUBLE_EQ(json["intensity"].asDouble(), 1.0);
    EXPECT_EQ(json["weeks"].asInt(), 3);
}

TEST(ScenarioCatalogue, ToJsonArgsWithoutASpecInfersTypes)
{
    CommandLine line = Line("cmd a=5 b=2.5 c=true d=hello");
    Json::Value json;
    std::string error;
    ASSERT_TRUE(ToJsonArgs(line, nullptr, json, error)) << error;
    EXPECT_TRUE(json["a"].isIntegral());
    EXPECT_TRUE(json["b"].isDouble());
    EXPECT_TRUE(json["c"].isBool());
    EXPECT_TRUE(json["d"].isString());
}

TEST(ScenarioCatalogue, ToJsonArgsRefusesABadTypedValueAndAnUnboundPositional)
{
    FakeCatalogue cat;
    CommandLine bad = Line("cow.weather.force action=storm cell=abc");
    Json::Value json;
    std::string error;
    EXPECT_FALSE(ToJsonArgs(bad, cat.Find(bad.name), json, error));
    EXPECT_NE(error.find("cell"), std::string::npos);

    CommandLine positional = Line("cow.weather.load_preset rain_shadow");
    EXPECT_FALSE(ToJsonArgs(positional, cat.Find(positional.name), json, error));
}

TEST(ScenarioCatalogue, SpecFromValueParamsReadsTypesRangesAndEnums)
{
    using Dia::API::ValueParam;
    static const ValueParam params[] = {
        { "action", "enum", true, "x", nullptr, false, 0.0f, 0.0f, "storm|rain" },
        { "intensity", "float", false, "y", nullptr, true, 0.0f, 1.0f } };
    const CommandSpec spec = SpecFromValueParams("cow.weather.force", params, 2);
    ASSERT_EQ(spec.args.size(), 2u);
    EXPECT_EQ(spec.args[0].type, ArgType::Enum);
    ASSERT_EQ(spec.args[0].enumValues.size(), 2u);
    EXPECT_EQ(spec.args[0].enumValues[1], "rain");
    EXPECT_TRUE(spec.args[0].required);
    EXPECT_TRUE(spec.args[1].hasRange);
    EXPECT_FLOAT_EQ(static_cast<float>(spec.args[1].max), 1.0f);
}
