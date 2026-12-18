// WeatherTestbed Feature 3: the run table over SimRunner (AC 1, AC 25 feed mapping, AC 9/10 setup content).
#include <gtest/gtest.h>

#include <Testbeds/WeatherTestbed/WeatherTestbedRunTable.h>
#include <Testbeds/WeatherTestbed/WeatherTestbedWeatherChecks.h>
#include <Testbeds/WeatherTestbed/Testing/WeatherTestbedStubWorlds.h>

#include <DraoiHexWorldSimRunner/Adapters/Weather/WeatherSetup.h>

#include <map>
#include <set>
#include <string>

using namespace CoW::WeatherTestbed;
namespace SR = Draoi::HexWorld::SimRunner;
namespace SRW = Draoi::HexWorld::SimRunner::Weather;

namespace
{
constexpr uint32_t kStorm = 123;

const SR::RunSpec& RunOf(const SR::RunPlan& plan, const char* id)
{
    const int i = plan.FindRun(id);
    EXPECT_GE(i, 0) << id;
    return plan.runs[static_cast<unsigned int>(i < 0 ? 0 : i)];
}

bool HasSetup(const SR::RunSpec& run, const char* name)
{
    for (unsigned int i = 0; i < run.setup.Size(); ++i)
        if (run.setup[i].name == Dia::Core::StringCRC(name)) return true;
    return false;
}

const SR::RunFeed* FeedOf(const SR::RunPlan& plan, const char* run, const char* check)
{
    const SR::RunSpec& r = RunOf(plan, run);
    for (unsigned int i = 0; i < r.feeds.Size(); ++i)
        if (r.feeds[i].check == Dia::Core::StringCRC(check)) return &r.feeds[i];
    return nullptr;
}
}  // namespace

TEST(WeatherTestbedRunTable, ThirtyOneChecksAreRegistered)
{
    SR::CheckRegistry registry;
    RegisterChecks(registry);
    EXPECT_EQ(registry.Count(), 31u);
}

TEST(WeatherTestbedRunTable, HasTheEightVerdictRunsInOrder)
{
    const SR::RunPlan plan = BuildRunPlan(kStorm);
    const char* const expected[] = {"R1", "R2", "R3", "R4", "R5a", "R5b", "R6", "R7"};
    ASSERT_EQ(plan.runs.Size(), 8u);
    for (unsigned int i = 0; i < 8; ++i) EXPECT_STREQ(plan.runs[i].id.AsCStr(), expected[i]);
}

TEST(WeatherTestbedRunTable, PlanValidatesAgainstTheRegistry)
{
    SR::CheckRegistry registry;
    RegisterChecks(registry);
    const SR::RunPlan plan = BuildRunPlan(kStorm);
    SR::PlanError err;
    EXPECT_TRUE(plan.Validate(registry, err)) << err.message.AsCStr();
}

TEST(WeatherTestbedRunTable, EveryCheckIsFedExactlyOnce)
{
    const SR::RunPlan plan = BuildRunPlan(kStorm);
    std::map<uint32_t, int> fed;
    for (unsigned int r = 0; r < plan.runs.Size(); ++r)
        for (unsigned int f = 0; f < plan.runs[r].feeds.Size(); ++f) ++fed[plan.runs[r].feeds[f].check.Value()];
    for (const SR::ICheck* check : WeatherTestbedWeatherChecks::AllChecks())
        EXPECT_EQ(fed[check->Id().Value()], 1) << check->Id().AsChar();
    EXPECT_EQ(fed.size(), 31u);
}

TEST(WeatherTestbedRunTable, FeedsFollowTheTestNumber)
{
    const SR::RunPlan plan = BuildRunPlan(kStorm);
    const std::map<int, const char*> primary = {{1, "R1"}, {2, "R5a"}, {3, "R4"}, {4, "R1"}, {5, "R1"}, {6, "R6"}, {7, "R7"}, {8, "R1"}, {9, "R1"}};
    for (const SR::ICheck* check : WeatherTestbedWeatherChecks::AllChecks())
    {
        const SR::RunFeed* feed = FeedOf(plan, primary.at(check->Test()), check->Id().AsChar());
        EXPECT_NE(feed, nullptr) << check->Id().AsChar() << " should be fed by " << primary.at(check->Test());
    }
}

TEST(WeatherTestbedRunTable, ComparisonRunsAreTheOnesTheChecksNeed)
{
    const SR::RunPlan plan = BuildRunPlan(kStorm);
    const struct { const char* run; const char* check; const char* comparison; } cases[] = {
        {"R5a", "weather_testbed.t2.shadow_repeatable", "R5b"},
        {"R1", "weather_testbed.t8.toggle_effective", "R3"},
        {"R1", "weather_testbed.t8.edge_on_gt_off", "R3"},
        {"R1", "weather_testbed.t8.interior_tolerance", "R3"},
        {"R1", "weather_testbed.t9.determinism", "R2"}};
    for (const auto& c : cases)
    {
        const SR::RunFeed* feed = FeedOf(plan, c.run, c.check);
        ASSERT_NE(feed, nullptr) << c.check;
        EXPECT_TRUE(feed->hasComparison) << c.check;
        EXPECT_STREQ(feed->comparisonOf.AsCStr(), c.comparison) << c.check;
    }
    // A check that reads one run names no comparison.
    const SR::RunFeed* single = FeedOf(plan, "R5a", "weather_testbed.t2.shadow_present");
    ASSERT_NE(single, nullptr);
    EXPECT_FALSE(single->hasComparison);
}

TEST(WeatherTestbedRunTable, CheckRequirementsFitTheirRuns)
{
    const SR::RunPlan plan = BuildRunPlan(kStorm);
    for (unsigned int r = 0; r < plan.runs.Size(); ++r)
        for (unsigned int f = 0; f < plan.runs[r].feeds.Size(); ++f)
        {
            const SR::ICheck* check = nullptr;
            for (const SR::ICheck* c : WeatherTestbedWeatherChecks::AllChecks())
                if (c->Id() == plan.runs[r].feeds[f].check) check = c;
            ASSERT_NE(check, nullptr);
            EXPECT_GE(plan.runs[r].weeks, check->Requirements().minWeeks) << check->Id().AsChar() << " in " << plan.runs[r].id.AsCStr();
        }
}

TEST(WeatherTestbedRunTable, SpinUpsAndWeeksMatchTheSpec)
{
    const SR::RunPlan plan = BuildRunPlan(kStorm);
    EXPECT_EQ(RunOf(plan, "R1").spinUpWeeks, 52u);   EXPECT_EQ(RunOf(plan, "R1").weeks, 65u);
    EXPECT_EQ(RunOf(plan, "R2").spinUpWeeks, 52u);   EXPECT_EQ(RunOf(plan, "R2").weeks, 65u);
    EXPECT_EQ(RunOf(plan, "R3").spinUpWeeks, 52u);   EXPECT_EQ(RunOf(plan, "R3").weeks, 52u);
    EXPECT_EQ(RunOf(plan, "R4").spinUpWeeks, 52u);   EXPECT_EQ(RunOf(plan, "R4").weeks, 23u);
    EXPECT_EQ(RunOf(plan, "R5a").spinUpWeeks, 0u);   EXPECT_EQ(RunOf(plan, "R5a").weeks, 13u);
    EXPECT_EQ(RunOf(plan, "R5b").spinUpWeeks, 0u);   EXPECT_EQ(RunOf(plan, "R5b").weeks, 13u);
    EXPECT_EQ(RunOf(plan, "R6").spinUpWeeks, 0u);    EXPECT_EQ(RunOf(plan, "R6").weeks, 52u);
    EXPECT_EQ(RunOf(plan, "R7").spinUpWeeks, 52u);   EXPECT_EQ(RunOf(plan, "R7").weeks, 208u);
}

TEST(WeatherTestbedRunTable, WorldsAndExecutors)
{
    const SR::RunPlan plan = BuildRunPlan(kStorm);
    for (const char* id : {"R1", "R2", "R3", "R4", "R5a", "R5b"}) EXPECT_TRUE(RunOf(plan, id).world == Dia::Core::StringCRC(kWorldCoastRange)) << id;
    for (const char* id : {"R6", "R7"}) EXPECT_TRUE(RunOf(plan, id).world == Dia::Core::StringCRC(kWorldDryInterior)) << id;
    for (const char* id : {"R2", "R5b"}) EXPECT_EQ(RunOf(plan, id).executor, SR::ExecutorKind::ReverseOrder7) << id;
    for (const char* id : {"R1", "R3", "R4", "R5a", "R6", "R7"}) EXPECT_EQ(RunOf(plan, id).executor, SR::ExecutorKind::Capped) << id;
}

TEST(WeatherTestbedRunTable, SetupContent)
{
    const SR::RunPlan plan = BuildRunPlan(kStorm);
    for (const char* id : {"R1", "R2", "R7"}) EXPECT_EQ(RunOf(plan, id).setup.Size(), 0u) << id;

    const SR::RunSpec& r3 = RunOf(plan, "R3");
    ASSERT_EQ(r3.setup.Size(), 1u);
    EXPECT_TRUE(HasSetup(r3, SRW::kSetupSetParameter));
    EXPECT_STREQ(r3.setup[0].args[0].text.AsCStr(), "boundary.edge_inflow");
    EXPECT_EQ(r3.setup[0].args[1].number, 0.0);

    const SR::RunSpec& r4 = RunOf(plan, "R4");
    ASSERT_EQ(r4.setup.Size(), 1u);
    EXPECT_TRUE(HasSetup(r4, SRW::kSetupStormInfluence));   // the real storm path, not a pressure hold
    EXPECT_EQ(r4.setup[0].args[0].number, static_cast<double>(kStorm));
    EXPECT_EQ(r4.setup[0].args[1].number, kStormStrength);
    EXPECT_EQ(r4.setup[0].args[2].number, static_cast<double>(kStormRadius));

    for (const char* id : {"R5a", "R5b"})
    {
        ASSERT_EQ(RunOf(plan, id).setup.Size(), 1u) << id;
        EXPECT_TRUE(HasSetup(RunOf(plan, id), SRW::kSetupApplyPreset)) << id;
        EXPECT_STREQ(RunOf(plan, id).setup[0].args[0].text.AsCStr(), "rain_shadow") << id;
    }
    ASSERT_EQ(RunOf(plan, "R6").setup.Size(), 1u);
    EXPECT_STREQ(RunOf(plan, "R6").setup[0].args[0].text.AsCStr(), "drought");
}

TEST(WeatherTestbedRunTable, StormCellIsTakenFromTheArgument)
{
    const SR::RunPlan a = BuildRunPlan(10);
    const SR::RunPlan b = BuildRunPlan(20);
    EXPECT_EQ(RunOf(a, "R4").setup[0].args[0].number, 10.0);
    EXPECT_EQ(RunOf(b, "R4").setup[0].args[0].number, 20.0);
}

TEST(WeatherTestbedRunTable, StubPresetResolverFindsTheShippedPresets)
{
    Testing::StubWorlds worlds;
    const Draoi::HexWorld::Weather::WeatherPreset* preset = nullptr;
    const Draoi::HexWorld::CellSelectorSet* resolved = nullptr;
    SR::AdapterError err;
    for (const char* id : {"rain_shadow", "drought"})
    {
        EXPECT_TRUE(worlds.Resolve(Dia::Core::StringCRC(id), worlds.CoastTerrain(), preset, resolved, err)) << id << ": " << err.message.AsCStr();
        EXPECT_NE(preset, nullptr);
        EXPECT_NE(resolved, nullptr);
    }
}

TEST(WeatherTestbedRunTable, StubPresetResolverNamesAnUnknownPreset)
{
    Testing::StubWorlds worlds;
    const Draoi::HexWorld::Weather::WeatherPreset* preset = nullptr;
    const Draoi::HexWorld::CellSelectorSet* resolved = nullptr;
    SR::AdapterError err;
    EXPECT_FALSE(worlds.Resolve(Dia::Core::StringCRC("no_such_preset"), worlds.CoastTerrain(), preset, resolved, err));
    EXPECT_NE(std::string(err.message.AsCStr()).find("no_such_preset"), std::string::npos);
}

TEST(WeatherTestbedRunTable, ShippedSidecarBindsToParameters)
{
    Draoi::HexWorld::Weather::WeatherParameters params;
    std::string error;
    EXPECT_TRUE(Testing::LoadShippedWeatherParameters(Draoi::HexWorld::Weather::Testing::TestRegistry(), params, error)) << error;
}
