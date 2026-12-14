// Scenarios & Walkthrough plan rows 14 and 15 (AC 12, 13, 14, 15): the runner state machine over fakes, the setup order and
// failure rule, the world-load skip, the <chosen> storm cell, and the walkthrough (clamping, refusal, overlay switching).
// Spec: docs/specs/applications/cow/systems/weathertestbed/scenarios-and-walkthrough.md (Scenario runner, Walkthrough).
#include <gtest/gtest.h>

#include <Shared/Scenarios/ScenarioRunner.h>
#include <Shared/Scenarios/Testing/FakeCatalogue.h>
#include <Shared/Scenarios/Testing/FakeScenarioIo.h>

using namespace CoW::Scenarios;
using namespace CoW::Scenarios::Testing;

namespace
{
    Scenario Basic()
    {
        Scenario s;
        s.id = "rain_shadow";
        s.world = "coast_range";
        s.watch = "The range blocks the wind.";
        s.setup = { "cow.weather.load_preset name=rain_shadow", "cow.weather.params action=set key=boundary.edge_inflow value=0" };
        WalkStep a; a.overlays = { "wind" }; a.text = "Find the wind.";
        WalkStep b; b.overlays = { "precipitation" }; b.text = "Compare the sides.";
        WalkStep c; c.overlays = { "moisture", "wind" }; c.text = "Moisture with the wind.";
        s.walkthrough = { a, b, c };
        return s;
    }

    struct Rig
    {
        FakeWorldSource world;
        FakeSink sink;
        FakeClock clock;
        FakeView view;
        FakeWalkTargets targets;
        FakeCatalogue catalogue;
        ScenarioRunner runner{ world, sink, clock, view, targets, &catalogue };
    };
}

TEST(ScenarioRunner, StartsIdle)
{
    Rig rig;
    EXPECT_EQ(rig.runner.State(), RunState::Idle);
    EXPECT_EQ(rig.runner.GetStatus().scenarioId, "");
}

TEST(ScenarioRunner, ReusesTheReadyWorldAndRunsSetupInOrderThenGoesRunningOnTheFirstResumedTick)
{
    Rig rig;
    rig.world.current = "coast_range";
    rig.world.ready = true;
    EXPECT_TRUE(rig.runner.Start(Basic()));
    EXPECT_TRUE(rig.world.requests.empty());                 // the loaded world is reused, keeping its spin-up
    EXPECT_EQ(rig.clock.pauses, 1);                          // paused so the watch text can be read
    EXPECT_EQ(rig.runner.State(), RunState::Ready);
    ASSERT_EQ(rig.sink.calls.size(), 2u);
    EXPECT_EQ(rig.sink.calls[0].command, "cow.weather.load_preset");
    EXPECT_EQ(rig.sink.calls[0].args["name"].asString(), "rain_shadow");
    EXPECT_EQ(rig.sink.calls[1].command, "cow.weather.params");
    EXPECT_EQ(rig.sink.calls[1].args["key"].asString(), "boundary.edge_inflow");
    EXPECT_EQ(rig.runner.GetStatus().watch, "The range blocks the wind.");

    rig.runner.Tick(false);                                  // still paused
    EXPECT_EQ(rig.runner.State(), RunState::Ready);
    rig.runner.Tick(true);                                   // resumed
    EXPECT_EQ(rig.runner.State(), RunState::Running);
}

TEST(ScenarioRunner, LoadsADifferentWorldAndWaitsForItBeforeSettingUp)
{
    Rig rig;
    rig.world.current = "dry_interior";
    rig.world.ready = true;
    EXPECT_TRUE(rig.runner.Start(Basic()));
    ASSERT_EQ(rig.world.requests.size(), 1u);
    EXPECT_EQ(rig.world.requests[0], "coast_range");
    EXPECT_EQ(rig.runner.State(), RunState::LoadingWorld);
    EXPECT_TRUE(rig.sink.calls.empty());                      // nothing runs before the world is ready

    rig.runner.Tick(false);
    EXPECT_EQ(rig.runner.State(), RunState::LoadingWorld);
    rig.world.ready = true;
    rig.runner.Tick(false);
    EXPECT_EQ(rig.runner.State(), RunState::Ready);
    EXPECT_EQ(rig.sink.calls.size(), 2u);
}

TEST(ScenarioRunner, ALoadRequestThatIsRefusedOrFailsStopsInSetupFailed)
{
    Rig rig;
    rig.world.failRequest = true;
    EXPECT_FALSE(rig.runner.Start(Basic()));
    EXPECT_EQ(rig.runner.State(), RunState::SetupFailed);
    EXPECT_EQ(rig.runner.GetStatus().failedLine, 0);
    EXPECT_NE(rig.runner.GetStatus().failedError.find("coast_range"), std::string::npos);

    Rig rig2;
    EXPECT_TRUE(rig2.runner.Start(Basic()));
    rig2.world.failed = true;
    rig2.world.failedWhy = "terrain hash mismatch";
    rig2.runner.Tick(false);
    EXPECT_EQ(rig2.runner.State(), RunState::SetupFailed);
    EXPECT_EQ(rig2.runner.GetStatus().failedError, "terrain hash mismatch");
}

TEST(ScenarioRunner, ASetupErrorStopsWithTheLineCommandAndErrorAndKeepsEarlierLines)
{
    Rig rig;
    rig.world.current = "coast_range";
    rig.world.ready = true;
    rig.sink.failOnCall = 2;
    rig.sink.failError = "key: required";
    EXPECT_FALSE(rig.runner.Start(Basic()));
    EXPECT_EQ(rig.runner.State(), RunState::SetupFailed);
    const RunStatus s = rig.runner.GetStatus();
    EXPECT_EQ(s.failedLine, 2);
    EXPECT_EQ(s.failedCommand, "cow.weather.params action=set key=boundary.edge_inflow value=0");
    EXPECT_EQ(s.failedError, "key: required");
    EXPECT_EQ(rig.sink.calls.size(), 2u);                     // line 1 ran and took effect; no further lines run
}

TEST(ScenarioRunner, ASetupLineThatDoesNotParseFailsWithItsEntryNumber)
{
    Rig rig;
    rig.world.current = "coast_range";
    rig.world.ready = true;
    Scenario s = Basic();
    s.setup = { "cow.weather.load_preset name=rain_shadow", "cow.weather.params action=\"open" };
    EXPECT_FALSE(rig.runner.Start(s));
    EXPECT_EQ(rig.runner.GetStatus().failedLine, 2);
    EXPECT_EQ(rig.sink.calls.size(), 1u);
}

TEST(ScenarioRunner, PositionalValuesBindThroughTheCatalogue)
{
    Rig rig;
    rig.world.current = "coast_range";
    rig.world.ready = true;
    Scenario s = Basic();
    s.setup = { "cow.weather.load_preset drought" };
    EXPECT_TRUE(rig.runner.Start(s));
    ASSERT_EQ(rig.sink.calls.size(), 1u);
    EXPECT_EQ(rig.sink.calls[0].args["name"].asString(), "drought");
}

TEST(ScenarioRunner, TheChosenStormCellIsResolvedIntoTheLine)
{
    Rig rig;
    rig.world.current = "coast_range";
    rig.world.ready = true;
    rig.runner.SetChosenCellResolver([](std::string& value, std::string&) { value = "412"; return true; });
    Scenario s = Basic();
    s.setup = { "cow.weather.force action=storm cell=<chosen> intensity=1 weeks=3" };
    EXPECT_TRUE(rig.runner.Start(s));
    ASSERT_EQ(rig.sink.calls.size(), 1u);
    EXPECT_EQ(rig.sink.calls[0].args["cell"].asInt(), 412);
}

TEST(ScenarioRunner, AChosenCellThatCannotBeResolvedFailsTheSetup)
{
    Rig rig;
    rig.world.current = "coast_range";
    rig.world.ready = true;
    Scenario s = Basic();
    s.setup = { "cow.weather.force action=storm cell=<chosen>" };
    EXPECT_FALSE(rig.runner.Start(s));                        // no resolver set
    EXPECT_EQ(rig.runner.GetStatus().failedLine, 1);

    rig.runner.SetChosenCellResolver([](std::string&, std::string& e) { e = "no ocean cell"; return false; });
    EXPECT_FALSE(rig.runner.Start(s));
    EXPECT_NE(rig.runner.GetStatus().failedError.find("no ocean cell"), std::string::npos);
}

TEST(ScenarioRunner, StartingAnotherScenarioStopsTheCurrentOneAndRestoresTheView)
{
    Rig rig;
    rig.world.current = "coast_range";
    rig.world.ready = true;
    ASSERT_TRUE(rig.runner.Start(Basic()));
    ASSERT_TRUE(rig.runner.Walk(WalkDirection::Next).ok);
    EXPECT_EQ(rig.view.restores, 0);

    Scenario other = Basic();
    other.id = "other";
    EXPECT_TRUE(rig.runner.Start(other));
    EXPECT_EQ(rig.view.restores, 1);                          // the first scenario's step was undone
    EXPECT_EQ(rig.runner.GetStatus().scenarioId, "other");
    EXPECT_EQ(rig.runner.GetStatus().step, -1);
}

TEST(ScenarioRunner, StopWhileLoadingTheWorldReturnsToIdleAndLaterTicksDoNothing)
{
    Rig rig;
    rig.world.current = "dry_interior";
    rig.world.ready = true;
    ASSERT_TRUE(rig.runner.Start(Basic()));
    ASSERT_EQ(rig.runner.State(), RunState::LoadingWorld);
    rig.runner.Stop();
    EXPECT_EQ(rig.runner.State(), RunState::Idle);
    rig.world.ready = true;
    rig.runner.Tick(true);
    EXPECT_EQ(rig.runner.State(), RunState::Idle);
    EXPECT_TRUE(rig.sink.calls.empty());
    EXPECT_EQ(rig.view.restores, 0);                          // the view was never touched
}

TEST(ScenarioRunner, RunningTheSameScenarioTwiceRestartsIt)
{
    Rig rig;
    rig.world.current = "coast_range";
    rig.world.ready = true;
    ASSERT_TRUE(rig.runner.Start(Basic()));
    ASSERT_TRUE(rig.runner.Start(Basic()));
    EXPECT_EQ(rig.sink.calls.size(), 4u);                     // setup ran again
    EXPECT_EQ(rig.clock.pauses, 2);
    EXPECT_EQ(rig.runner.State(), RunState::Ready);
}

TEST(ScenarioRunner, WalkIsRefusedWhenIdleOrWhenThereIsNoWalkthrough)
{
    Rig rig;
    WalkResult r = rig.runner.Walk(WalkDirection::Next);
    EXPECT_FALSE(r.ok);
    EXPECT_NE(r.reason.find("no scenario"), std::string::npos);

    rig.world.current = "coast_range";
    rig.world.ready = true;
    Scenario s = Basic();
    s.walkthrough.clear();
    ASSERT_TRUE(rig.runner.Start(s));
    r = rig.runner.Walk(WalkDirection::Next);
    EXPECT_FALSE(r.ok);
    EXPECT_NE(r.reason.find("no walkthrough"), std::string::npos);
}

TEST(ScenarioRunner, WalkIsRefusedWhileSetupHasFailed)
{
    Rig rig;
    rig.world.failRequest = true;
    rig.runner.Start(Basic());
    EXPECT_FALSE(rig.runner.Walk(WalkDirection::Next).ok);
}

TEST(ScenarioRunner, WalkClampsAtBothEnds)
{
    Rig rig;
    rig.world.current = "coast_range";
    rig.world.ready = true;
    ASSERT_TRUE(rig.runner.Start(Basic()));

    EXPECT_EQ(rig.runner.Walk(WalkDirection::Prev).index, 0);   // before any step: shows the first
    EXPECT_EQ(rig.runner.Walk(WalkDirection::Next).index, 1);
    EXPECT_EQ(rig.runner.Walk(WalkDirection::Next).index, 2);
    EXPECT_EQ(rig.runner.Walk(WalkDirection::Next).index, 2);   // no wrap
    EXPECT_EQ(rig.runner.Walk(WalkDirection::Prev).index, 1);
    EXPECT_EQ(rig.runner.Walk(WalkDirection::Prev).index, 0);
    EXPECT_EQ(rig.runner.Walk(WalkDirection::Prev).index, 0);   // no wrap
    EXPECT_EQ(rig.runner.GetStatus().stepText, "Find the wind.");
    EXPECT_EQ(rig.runner.GetStatus().stepCount, 3);
}

TEST(ScenarioRunner, EachStepTurnsOnExactlyItsLayerAndOverlays)
{
    Rig rig;
    rig.world.current = "coast_range";
    rig.world.ready = true;
    ASSERT_TRUE(rig.runner.Start(Basic()));

    rig.runner.Walk(WalkDirection::Next);                       // step 0: wind overlay only
    EXPECT_TRUE(rig.view.overlays["weather.wind"]);
    EXPECT_TRUE(rig.view.layers.empty());

    rig.runner.Walk(WalkDirection::Next);                       // step 1: the precipitation layer, wind off
    ASSERT_EQ(rig.view.layers.size(), 1u);
    EXPECT_EQ(rig.view.layers[0], "weather.precipitation");
    EXPECT_FALSE(rig.view.overlays["weather.wind"]);

    rig.runner.Walk(WalkDirection::Next);                       // step 2: moisture layer plus wind back on
    EXPECT_EQ(rig.view.layers.back(), "weather.moisture");
    EXPECT_TRUE(rig.view.overlays["weather.wind"]);
}

TEST(ScenarioRunner, LeavingTheScenarioRestoresTheStageDefaults)
{
    Rig rig;
    rig.world.current = "coast_range";
    rig.world.ready = true;
    ASSERT_TRUE(rig.runner.Start(Basic()));
    rig.runner.Walk(WalkDirection::Next);
    rig.runner.Stop();
    EXPECT_EQ(rig.view.restores, 1);
    EXPECT_EQ(rig.runner.State(), RunState::Idle);
    EXPECT_EQ(rig.runner.GetStatus().scenarioId, "");

    rig.runner.Stop();                                          // idempotent
    EXPECT_EQ(rig.view.restores, 1);
}

TEST(ScenarioRunner, AOneStepWalkthroughStaysOnItsStep)
{
    Rig rig;
    rig.world.current = "coast_range";
    rig.world.ready = true;
    Scenario s = Basic();
    s.walkthrough.resize(1);
    ASSERT_TRUE(rig.runner.Start(s));
    EXPECT_EQ(rig.runner.Walk(WalkDirection::Next).index, 0);
    EXPECT_EQ(rig.runner.Walk(WalkDirection::Next).index, 0);
    EXPECT_EQ(rig.runner.Walk(WalkDirection::Prev).index, 0);
}
