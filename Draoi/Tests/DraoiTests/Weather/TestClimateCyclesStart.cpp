// A4 Climate Cycles, world start phase and config block (climate-cycles.md AC 19, 20, 21).
#include <gtest/gtest.h>

#include <DraoiHexWorldWeather/ClimateCycleFile.h>
#include <DraoiHexWorldWeather/Testing/ClimateTestCycles.h>

#include <sstream>
#include <string>

namespace
{
    using namespace Draoi::HexWorld::Weather;
    using Dia::Core::StringCRC;

    ClimateStartSpec Fractions(const char* id, float f)
    {
        ClimateStartSpec s;
        s.mode = ClimateStartMode::Fraction;
        s.ids.Add(StringCRC(id));
        s.fractions.Add(f);
        return s;
    }

    ClimateStartSpec Seeded()
    {
        ClimateStartSpec s;
        s.mode = ClimateStartMode::Seeded;
        return s;
    }

    uint32_t PhaseOf(const ClimateCycleSet& set, unsigned i) { return set.cycles[i].phaseDays; }

    Json::Value ParseJson(const char* text)
    {
        Json::Value v;
        Json::CharReaderBuilder b;
        std::string errs;
        std::istringstream in(text);
        EXPECT_TRUE(Json::parseFromStream(b, in, &v, &errs)) << errs;
        return v;
    }

    bool Parse(const char* text, ClimateConfig& out, ClimateCycleError& err)
    {
        return ParseClimateConfig(ParseJson(text), out, err);
    }
}

// Cycle 0 oscillation_4y (period 1456), cycle 1 ice_age_40y (period 14560).

TEST(ClimateCyclesStart, WarmKeepsFilePhase)
{
    ClimateCycleSet set = DefaultCycles();
    set.cycles[1].phaseDays = 77;
    ClimateStartSpec warm;
    EXPECT_EQ(ApplyClimateStart(set, warm, 99), 0u);
    EXPECT_EQ(PhaseOf(set, 0), 0u);
    EXPECT_EQ(PhaseOf(set, 1), 77u);
}

TEST(ClimateCyclesStart, FractionRoundsPerId)
{
    ClimateCycleSet set = DefaultCycles();
    ClimateStartSpec spec = Fractions("ice_age_40y", 0.5f);
    spec.ids.Add(StringCRC("oscillation_4y"));
    spec.fractions.Add(0.3333f);
    EXPECT_EQ(ApplyClimateStart(set, spec, 1), 0u);
    EXPECT_EQ(PhaseOf(set, 0), 485u);     // round(0.3333 * 1456) = round(485.28)
    EXPECT_EQ(PhaseOf(set, 1), 7280u);    // 0.5 * 14560
}

TEST(ClimateCyclesStart, FractionZeroAndOne)
{
    ClimateCycleSet set = DefaultCycles();
    set.cycles[0].phaseDays = 10;
    ApplyClimateStart(set, Fractions("oscillation_4y", 0.0f), 1);
    EXPECT_EQ(PhaseOf(set, 0), 0u);
    ApplyClimateStart(set, Fractions("oscillation_4y", 1.0f), 1);
    EXPECT_EQ(PhaseOf(set, 0), 0u);       // round(1 * period) % period
    ApplyClimateStart(set, Fractions("ice_age_40y", 1.0f), 1);
    EXPECT_EQ(PhaseOf(set, 1), 0u);
}

TEST(ClimateCyclesStart, FractionLeavesUnlistedCyclesUnchanged)
{
    ClimateCycleSet set = DefaultCycles();
    set.cycles[0].phaseDays = 12;
    ApplyClimateStart(set, Fractions("ice_age_40y", 0.25f), 1);
    EXPECT_EQ(PhaseOf(set, 0), 12u);
    EXPECT_EQ(PhaseOf(set, 1), 3640u);
}

TEST(ClimateCyclesStart, FractionUnknownIdIgnoredAndCounted)
{
    ClimateCycleSet set = DefaultCycles();
    ClimateStartSpec spec = Fractions("no_such_cycle", 0.5f);
    spec.ids.Add(StringCRC("ice_age_40y"));
    spec.fractions.Add(0.25f);
    spec.ids.Add(StringCRC("also_missing"));
    spec.fractions.Add(0.1f);
    EXPECT_EQ(ApplyClimateStart(set, spec, 1), 2u);
    EXPECT_EQ(PhaseOf(set, 0), 0u);
    EXPECT_EQ(PhaseOf(set, 1), 3640u);
}

TEST(ClimateCyclesStart, SeededGoldenValues)
{
    // Golden values from an independent FNV-1a 64 over (seed as 8 little-endian bytes) + idText, mod period.
    struct Case { uint64_t seed; uint32_t osc; uint32_t ice; };
    const Case cases[] = { { 0, 98, 3148 }, { 42, 1092, 10962 }, { 12345, 1043, 7695 } };
    for (const Case& c : cases)
    {
        ClimateCycleSet set = DefaultCycles();
        EXPECT_EQ(ApplyClimateStart(set, Seeded(), c.seed), 0u);
        EXPECT_EQ(PhaseOf(set, 0), c.osc) << "seed " << c.seed;
        EXPECT_EQ(PhaseOf(set, 1), c.ice) << "seed " << c.seed;
    }
}

TEST(ClimateCyclesStart, SeededIsDeterministicAndOverridesFileValue)
{
    ClimateCycleSet a = DefaultCycles();
    ClimateCycleSet b = DefaultCycles();
    b.cycles[0].phaseDays = 500;
    ApplyClimateStart(a, Seeded(), 42);
    ApplyClimateStart(b, Seeded(), 42);
    EXPECT_EQ(PhaseOf(a, 0), PhaseOf(b, 0));
    EXPECT_EQ(PhaseOf(a, 1), PhaseOf(b, 1));
    ApplyClimateStart(a, Seeded(), 42);   // idempotent
    EXPECT_EQ(PhaseOf(a, 0), 1092u);
}

TEST(ClimateCyclesStart, SeededDiffersAcrossEightSeeds)
{
    ClimateCycleSet first = DefaultCycles();
    ApplyClimateStart(first, Seeded(), 1);
    bool differs = false;
    for (uint64_t seed = 2; seed <= 8; ++seed)
    {
        ClimateCycleSet s = DefaultCycles();
        ApplyClimateStart(s, Seeded(), seed);
        EXPECT_LT(PhaseOf(s, 0), 1456u);
        EXPECT_LT(PhaseOf(s, 1), 14560u);
        if (PhaseOf(s, 0) != PhaseOf(first, 0) || PhaseOf(s, 1) != PhaseOf(first, 1)) { differs = true; }
    }
    EXPECT_TRUE(differs);
}

TEST(ClimateCyclesStart, ChooseStartSpecPrecedence)
{
    ClimateStartSpec preset = Fractions("ice_age_40y", 0.5f);
    ClimateStartSpec config = Seeded();
    EXPECT_EQ(ChooseStartSpec(&preset, &config), &preset);
    EXPECT_EQ(ChooseStartSpec(&preset, nullptr), &preset);
    EXPECT_EQ(ChooseStartSpec(nullptr, &config), &config);
    EXPECT_EQ(ChooseStartSpec(nullptr, nullptr), nullptr);   // nullptr means the default, warm
}

TEST(ClimateCyclesStart, ConfigAbsentOrNullIsNotAnError)
{
    ClimateConfig out;
    ClimateCycleError err;
    EXPECT_TRUE(ParseClimateConfig(Json::Value(), out, err));
    EXPECT_FALSE(out.present);
    EXPECT_TRUE(Parse("null", out, err));
    EXPECT_FALSE(out.present);
}

TEST(ClimateCyclesStart, ConfigWarm)
{
    ClimateConfig out;
    ClimateCycleError err;
    ASSERT_TRUE(Parse(R"({"file":"Global/Weather/climate_cycles.json","start":"warm"})", out, err));
    EXPECT_TRUE(out.present);
    EXPECT_STREQ(out.file.AsCStr(), "Global/Weather/climate_cycles.json");
    EXPECT_TRUE(out.hasStart);
    EXPECT_EQ(out.start.mode, ClimateStartMode::Warm);
}

TEST(ClimateCyclesStart, ConfigSeeded)
{
    ClimateConfig out;
    ClimateCycleError err;
    ASSERT_TRUE(Parse(R"({"file":"a.json","start":"seeded"})", out, err));
    EXPECT_EQ(out.start.mode, ClimateStartMode::Seeded);
}

TEST(ClimateCyclesStart, ConfigFractions)
{
    ClimateConfig out;
    ClimateCycleError err;
    ASSERT_TRUE(Parse(R"({"file":"a.json","start":{"ice_age_40y":0.5,"oscillation_4y":1}})", out, err));
    EXPECT_EQ(out.start.mode, ClimateStartMode::Fraction);
    ASSERT_EQ(out.start.ids.Size(), 2u);
    ASSERT_EQ(out.start.fractions.Size(), 2u);
    ClimateCycleSet set = DefaultCycles();
    EXPECT_EQ(ApplyClimateStart(set, out.start, 1), 0u);
    EXPECT_EQ(PhaseOf(set, 0), 0u);
    EXPECT_EQ(PhaseOf(set, 1), 7280u);
}

TEST(ClimateCyclesStart, ConfigStartOmittedMeansNoStartSpec)
{
    ClimateConfig out;
    ClimateCycleError err;
    ASSERT_TRUE(Parse(R"({"file":"a.json"})", out, err));
    EXPECT_TRUE(out.present);
    EXPECT_FALSE(out.hasStart);
}

TEST(ClimateCyclesStart, ConfigInvalidCasesNameTheKey)
{
    struct Case { const char* json; const char* key; };
    const Case cases[] = {
        { R"({"file":"a.json","bogus":1})", "bogus" },
        { R"({"file":5})", "file" },
        { R"({"start":"warm"})", "file" },
        { R"({"file":"a.json","start":"nonsense"})", "start" },
        { R"({"file":"a.json","start":7})", "start" },
        { R"({"file":"a.json","start":{"ice_age_40y":1.5}})", "ice_age_40y" },
        { R"({"file":"a.json","start":{"ice_age_40y":-0.1}})", "ice_age_40y" },
        { R"({"file":"a.json","start":{"ice_age_40y":"half"}})", "ice_age_40y" },
        { R"("not an object")", "climate" },
    };
    for (const Case& c : cases)
    {
        ClimateConfig out;
        ClimateCycleError err;
        EXPECT_FALSE(Parse(c.json, out, err)) << c.json;
        EXPECT_NE(std::string(err.path.AsCStr()).find(c.key), std::string::npos) << c.json << " path=" << err.path.AsCStr();
        EXPECT_FALSE(out.present) << c.json;
    }
}

// ---- Edge cases (exhaustive pass, plan row 23): the shortest legal period, 7 days ----

TEST(ClimateCyclesStart, SeededStartOnASevenDayPeriodIsBelowThePeriodDeterministicAndVariesAcrossSeeds)
{
    bool seen[7] = { false, false, false, false, false, false, false };
    uint32_t distinct = 0;
    for (uint64_t seed = 0; seed < 64; ++seed)
    {
        ClimateCycleSet a, b;
        a.cycles.Add(Draoi::HexWorld::Weather::Testing::MakeSineCycle("week", 7, 0.1f));
        b.cycles.Add(a.cycles[0u]);
        ApplyClimateStart(a, Seeded(), seed);
        ApplyClimateStart(b, Seeded(), seed);
        ASSERT_LT(PhaseOf(a, 0), 7u) << "seed " << seed;
        EXPECT_EQ(PhaseOf(a, 0), PhaseOf(b, 0)) << "seed " << seed;
        if (!seen[PhaseOf(a, 0)]) { seen[PhaseOf(a, 0)] = true; ++distinct; }
    }
    EXPECT_GE(distinct, 4u) << "64 seeds should reach most of the 7 phase days";
}

TEST(ClimateCyclesStart, FractionZeroAndOneOnASevenDayPeriodBothGivePhaseZero)
{
    for (float f : { 0.0f, 1.0f })
    {
        ClimateCycleSet set;
        set.cycles.Add(Draoi::HexWorld::Weather::Testing::MakeSineCycle("week", 7, 0.1f));
        set.cycles[0u].phaseDays = 5;
        EXPECT_EQ(ApplyClimateStart(set, Fractions("week", f), 1), 0u);
        EXPECT_EQ(PhaseOf(set, 0), 0u) << "fraction " << f;
    }
}
