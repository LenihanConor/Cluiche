// WeatherTestbedCardModel (plan row 15, ACs 3, 23, 24): the pure stats struct and the control-to-command hand-off list.
#include <gtest/gtest.h>

#include "Testbeds/WeatherTestbed/WeatherTestbedCardModel.h"
#include "World/WorldStep/WorldStepModule.h"
#include <Shared/WorldSimNames.h>

#include <set>
#include <string>

using CoW::WeatherTestbedStepMode;
using CoW::WeatherTestbedCardCommand;
using CoW::WeatherTestbedControl;
using Dia::Observation::Health::HealthStatus;
namespace Model = CoW::WeatherTestbedCardModel;

namespace {

CoW::WeatherTestbedBundleStatus Bundle()
{
    CoW::WeatherTestbedBundleStatus b;
    b.bundleId = "coast_range"; b.size = "Small"; b.terrainHash = 0xABCDEFull; b.revision = 4;
    return b;
}

// The command names the stage actually registers (walked by the control list test).
bool IsRegistered(const WeatherTestbedCardCommand& c)
{
    if (c.target == WeatherTestbedCardCommand::Target::kSimCommand)
    {
        return c.name == CoW::WorldStepModule::kStepCommandName ||
               c.name == CoW::World::CommandName(CoW::World::kWeather, "params").c_str();
    }
    // GameSpeedDebugDomain: domain id "GameSpeed", OnCommand handles "step" and "setScale".
    return c.domain == "GameSpeed" && (c.name == "step" || c.name == "setScale");
}

} // namespace

TEST(WeatherTestbedCardModel, StatsCopyTheBundleModeAndBaselineNote)
{
    const CoW::WeatherTestbedCardStats s = Model::Make(Bundle(), WeatherTestbedStepMode::kDeferred, {});
    EXPECT_EQ(s.bundleId, "coast_range");
    EXPECT_EQ(s.size, "Small");
    EXPECT_EQ(s.terrainHash, "0000000000abcdef");
    EXPECT_EQ(s.revision, 4u);
    EXPECT_EQ(s.stepMode, WeatherTestbedStepMode::kDeferred);
    EXPECT_EQ(s.baselineNote, "table baseline (no ecology), expected");
}

TEST(WeatherTestbedCardModel, AnEmptyBundleGivesEmptyFieldsButStillTheBaselineNote)
{
    const CoW::WeatherTestbedCardStats s = Model::Make(CoW::WeatherTestbedBundleStatus(), WeatherTestbedStepMode::kSync, {});
    EXPECT_TRUE(s.bundleId.empty());
    EXPECT_TRUE(s.terrainHash.empty());
    EXPECT_EQ(s.revision, 0u);
    EXPECT_EQ(s.stepMode, WeatherTestbedStepMode::kSync);
    EXPECT_EQ(s.baselineNote, "table baseline (no ecology), expected");
}

TEST(WeatherTestbedCardModel, AFailingWeatherModuleShowsAsFailingWithItsCause)
{
    CoW::WeatherTestbedHealthInput h;
    h.status = HealthStatus::kFailing;
    h.cause = "parameter_fault";
    const CoW::WeatherTestbedCardStats s = Model::Make(Bundle(), WeatherTestbedStepMode::kSync, h);
    EXPECT_EQ(s.healthStatus, HealthStatus::kFailing);
    EXPECT_EQ(s.healthCause, "parameter_fault");
}

TEST(WeatherTestbedCardModel, AFailingStatusWithNoReportedCauseStillNamesOne)
{
    CoW::WeatherTestbedHealthInput h;
    h.status = HealthStatus::kFailing;
    const CoW::WeatherTestbedCardStats s = Model::Make(Bundle(), WeatherTestbedStepMode::kSync, h);
    EXPECT_EQ(s.healthStatus, HealthStatus::kFailing);
    EXPECT_EQ(s.healthCause, "unknown");
}

TEST(WeatherTestbedCardModel, TheTableBaselineIsDegradedWithoutAFailingCause)
{
    CoW::WeatherTestbedHealthInput h;
    h.status = HealthStatus::kDegraded;
    h.cause = "fallback_baseline";
    const CoW::WeatherTestbedCardStats s = Model::Make(Bundle(), WeatherTestbedStepMode::kSync, h);
    EXPECT_EQ(s.healthStatus, HealthStatus::kDegraded);
    EXPECT_EQ(s.healthCause, "fallback_baseline");
}

TEST(WeatherTestbedCardModel, AHealthyModuleHasNoCause)
{
    const CoW::WeatherTestbedCardStats s = Model::Make(Bundle(), WeatherTestbedStepMode::kSync, {});
    EXPECT_EQ(s.healthStatus, HealthStatus::kOK);
    EXPECT_TRUE(s.healthCause.empty());
}

TEST(WeatherTestbedCardModel, DescriptionFitsEightyCharacters)
{
    EXPECT_FALSE(std::string(Model::kDescription).empty());
    EXPECT_LE(std::string(Model::kDescription).size(), 80u);
}

TEST(WeatherTestbedCardModel, StepModeNamesAreTheSetModeArguments)
{
    EXPECT_STREQ(CoW::WeatherTestbedStepModeName(WeatherTestbedStepMode::kSync), "sync");
    EXPECT_STREQ(CoW::WeatherTestbedStepModeName(WeatherTestbedStepMode::kDeferred), "deferred");
}

TEST(WeatherTestbedCardModel, TheStageOwnsExactlyThreeControlsAndNoPickers)
{
    const auto& controls = Model::Controls();
    ASSERT_EQ(controls.size(), 3u);
    EXPECT_EQ(controls[0].control, WeatherTestbedControl::kModeSwitch);
    EXPECT_EQ(controls[1].control, WeatherTestbedControl::kStepOneWeek);
    EXPECT_EQ(controls[2].control, WeatherTestbedControl::kBoundarySwitch);
    for (const auto& c : controls) { EXPECT_FALSE(std::string(c.label).empty()); }
}

// AC 23: every control corresponds to a registered command.
TEST(WeatherTestbedCardModel, EveryControlPostsOnlyRegisteredCommands)
{
    for (const auto& control : Model::Controls())
    {
        ASSERT_FALSE(control.commands.empty()) << control.id;
        for (const auto& cmd : control.commands) { EXPECT_TRUE(IsRegistered(cmd)) << control.id << ": " << cmd.name; }
    }
}

TEST(WeatherTestbedCardModel, ModeSwitchPostsSetModeToTheWorldStepCommand)
{
    const auto sync = Model::ModeSwitchCommands(WeatherTestbedStepMode::kSync);
    ASSERT_EQ(sync.size(), 1u);
    EXPECT_EQ(sync[0].target, WeatherTestbedCardCommand::Target::kSimCommand);
    EXPECT_EQ(sync[0].name, "cow.worldstep.step");
    EXPECT_EQ(sync[0].args["action"].asString(), "set_mode");
    EXPECT_EQ(sync[0].args["mode"].asString(), "sync");
    const auto deferred = Model::ModeSwitchCommands(WeatherTestbedStepMode::kDeferred);
    ASSERT_EQ(deferred.size(), 1u);
    EXPECT_EQ(deferred[0].args["mode"].asString(), "deferred");
}

TEST(WeatherTestbedCardModel, SyncStepOneWeekKicksTheStepThenPauses)
{
    const auto cmds = Model::StepOneWeekCommands(WeatherTestbedStepMode::kSync);
    ASSERT_EQ(cmds.size(), 2u);
    EXPECT_EQ(cmds[0].target, WeatherTestbedCardCommand::Target::kSimCommand);
    EXPECT_EQ(cmds[0].name, "cow.worldstep.step");
    EXPECT_EQ(cmds[0].args["action"].asString(), "kick");
    EXPECT_EQ(cmds[1].target, WeatherTestbedCardCommand::Target::kDomainCommand);
    EXPECT_EQ(cmds[1].domain, "GameSpeed");
    EXPECT_EQ(cmds[1].name, "setScale");
    EXPECT_EQ(cmds[1].args["key"].asString(), "speed");
    EXPECT_EQ(cmds[1].args["value"].asInt(), 0);
}

TEST(WeatherTestbedCardModel, DeferredStepOneWeekAdvancesSevenDaysThroughGameSpeed)
{
    const auto cmds = Model::StepOneWeekCommands(WeatherTestbedStepMode::kDeferred);
    ASSERT_EQ(cmds.size(), 1u);
    EXPECT_EQ(cmds[0].target, WeatherTestbedCardCommand::Target::kDomainCommand);
    EXPECT_EQ(cmds[0].domain, "GameSpeed");
    EXPECT_EQ(cmds[0].name, "step");
    EXPECT_EQ(cmds[0].args["days"].asInt(), 7);
}

TEST(WeatherTestbedCardModel, BoundarySwitchSetsEdgeInflowThroughWeatherParams)
{
    const auto on = Model::BoundarySwitchCommands(true);
    ASSERT_EQ(on.size(), 1u);
    EXPECT_EQ(on[0].name, "cow.weather.params");
    EXPECT_EQ(on[0].args["action"].asString(), "set");
    EXPECT_EQ(on[0].args["key"].asString(), "boundary.edge_inflow");
    EXPECT_EQ(on[0].args["value"].asInt(), 1);
    const auto off = Model::BoundarySwitchCommands(false);
    ASSERT_EQ(off.size(), 1u);
    EXPECT_EQ(off[0].args["value"].asInt(), 0);
}
