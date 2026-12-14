// Scenarios & Walkthrough plan row 17 (AC 17, 18): the three cow.scenario.* names register through SimCommandSet with help,
// all-or-nothing under a forced failure at each position, two stages register the same names on their own hosts, and
// invalid arguments return an error naming the field and change nothing.
// Spec: docs/specs/applications/cow/systems/weathertestbed/scenarios-and-walkthrough.md (Commands).
#include <gtest/gtest.h>

#include <Shared/Scenarios/ScenarioCommandList.h>
#include <Shared/Scenarios/Testing/FakeCatalogue.h>
#include <Shared/Scenarios/Testing/FakeFolderSource.h>
#include <Shared/Scenarios/Testing/FakeScenarioIo.h>
#include <Shared/Scenarios/Testing/FakeVocabulary.h>
#include <Shared/Debug/Testing/FakeSimCommandHost.h>

using namespace CoW::Scenarios;
using namespace CoW::Scenarios::Testing;
using CoW::Debug::EntryKind;

namespace
{
    // Records the help each entry registered with.
    struct HelpHost : public CoW::Debug::ISimCommandHost
    {
        struct Entry { Dia::Core::StringCRC name; std::string description; std::string category; EntryKind kind; };
        std::vector<Entry> entries;
        uint32_t failOnNth = 0;
        uint32_t attempts = 0;
        uint32_t unregistered = 0;

        bool Take(const Dia::Core::StringCRC& name, const Dia::DebugServer::SimHelpInfo& help, EntryKind kind)
        {
            ++attempts;
            if (attempts == failOnNth) { return false; }
            entries.push_back({ name, help.meta.description != nullptr ? help.meta.description : "", help.meta.category != nullptr ? help.meta.category : "", kind });
            return true;
        }
        bool RegisterQuery(const Dia::Core::StringCRC& n, const Dia::DebugServer::SimHelpInfo& h, Handler) override
        {
            return Take(n, h, EntryKind::kQuery);
        }
        bool RegisterCommand(const Dia::Core::StringCRC& n, const Dia::DebugServer::SimHelpInfo& h, Handler) override
        {
            return Take(n, h, EntryKind::kCommand);
        }
        bool Unregister(const Dia::Core::StringCRC&, EntryKind) override { ++unregistered; return true; }
    };

    std::string ScenarioFile(const char* id, const char* world = "coast_range")
    {
        Json::Value s(Json::objectValue);
        s["format"] = "cow.scenario";
        s["version"] = 1;
        s["id"] = id;
        s["world"] = world;
        s["watch"] = "Watch.";
        s["setup"].append("cow.weather.load_preset name=rain_shadow");
        s["checks"].append("check.a");
        Json::Value step(Json::objectValue);
        step["overlays"].append("wind");
        step["text"] = "Look at the wind.";
        s["walkthrough"].append(step);
        return Json::FastWriter().write(s);
    }

    struct Rig
    {
        FakeFolderSource folder;
        FakeCatalogue catalogue;
        FakeVocabulary vocabulary;
        FakeWorldIds worlds;
        FakeWorldSource world;
        FakeSink sink;
        FakeClock clock;
        FakeView view;
        FakeWalkTargets targets;
        ScenarioLibrary library;
        ScenarioRunner runner;
        ScenarioCommandList list;

        static ScenarioLibrary::Sources Sources(Rig& r)
        {
            ScenarioLibrary::Sources s;
            s.folder = &r.folder;
            s.context.catalogue = &r.catalogue;
            s.context.vocabulary = &r.vocabulary;
            s.context.worlds = &r.worlds;
            return s;
        }

        Rig()
            : library(Sources(*this))
            , runner(world, sink, clock, view, targets, &catalogue)
            , list(library, runner, "ScenarioCommandsTest")
        {
            vocabulary.checks = { "check.a" };
            vocabulary.overlays = { "wind" };
            worlds.worlds = { "coast_range", "dry_interior" };
            world.current = "coast_range";
            world.ready = true;
            folder.Add("alpha.scenario.json", ScenarioFile("alpha"));
            folder.Add("beta.scenario.json", ScenarioFile("beta", "dry_interior"));
            library.Load();
        }
    };

    Json::Value Obj(const char* key, const char* value)
    {
        Json::Value v(Json::objectValue);
        v[key] = value;
        return v;
    }
}

TEST(ScenarioCommands, RegistersTheThreeNamesWithHelpAndTheRightKinds)
{
    HelpHost host;    // declared first: the rig's list unregisters from it on destruction
    Rig rig;
    ASSERT_TRUE(rig.list.Register(host));
    ASSERT_EQ(host.entries.size(), 3u);
    EXPECT_TRUE(host.entries[0].name == Dia::Core::StringCRC("cow.scenario.list"));
    EXPECT_TRUE(host.entries[1].name == Dia::Core::StringCRC("cow.scenario.run"));
    EXPECT_TRUE(host.entries[2].name == Dia::Core::StringCRC("cow.scenario.walk"));
    EXPECT_EQ(host.entries[0].kind, EntryKind::kQuery);
    EXPECT_EQ(host.entries[1].kind, EntryKind::kCommand);
    EXPECT_EQ(host.entries[2].kind, EntryKind::kCommand);
    for (const HelpHost::Entry& e : host.entries)
    {
        EXPECT_FALSE(e.description.empty());
        EXPECT_EQ(e.category, "scenario");
    }
    EXPECT_TRUE(rig.list.IsRegistered());
}

TEST(ScenarioCommands, AForcedFailureAtAnyPositionLeavesNoNamesBehind)
{
    for (uint32_t position = 1; position <= 3; ++position)
    {
        Rig rig;
        HelpHost host;
        host.failOnNth = position;
        EXPECT_FALSE(rig.list.Register(host)) << "position " << position;
        EXPECT_FALSE(rig.list.IsRegistered()) << "position " << position;
        EXPECT_EQ(host.unregistered, position - 1) << "position " << position;   // every earlier name was rolled back
    }
}

TEST(ScenarioCommands, TwoStagesRegisterTheSameNamesOnTheirOwnHostsWithoutConflict)
{
    HelpHost a, b;    // declared first: each rig's list unregisters from its host on destruction
    Rig weather, ecology;
    EXPECT_TRUE(weather.list.Register(a));
    EXPECT_TRUE(ecology.list.Register(b));
    EXPECT_EQ(a.entries.size(), 3u);
    EXPECT_EQ(b.entries.size(), 3u);
}

TEST(ScenarioCommands, UnregisterRemovesEveryName)
{
    Rig rig;
    HelpHost host;
    ASSERT_TRUE(rig.list.Register(host));
    rig.list.Unregister();
    EXPECT_EQ(host.unregistered, 3u);
    EXPECT_FALSE(rig.list.IsRegistered());
}

TEST(ScenarioCommands, ListReportsScenariosAndRejectedFiles)
{
    Rig rig;
    rig.folder.Add("broken.scenario.json", "{ nope");
    Json::Value reload(Json::objectValue);
    reload["reload"] = true;
    const Json::Value r = rig.list.HandleList(reload);
    ASSERT_TRUE(r["success"].asBool());
    EXPECT_TRUE(r["degraded"].asBool());
    ASSERT_EQ(r["scenarios"].size(), 2u);
    EXPECT_EQ(r["scenarios"][0]["id"].asString(), "alpha");
    EXPECT_EQ(r["scenarios"][1]["world"].asString(), "dry_interior");
    EXPECT_EQ(r["scenarios"][0]["steps"].asUInt(), 1u);
    bool sawBroken = false;
    for (const Json::Value& f : r["findings"]) { sawBroken = sawBroken || f["file"].asString() == "broken.scenario.json"; }
    EXPECT_TRUE(sawBroken);
}

TEST(ScenarioCommands, ListWithoutReloadDoesNotTouchTheFolder)
{
    Rig rig;
    rig.folder.Add("late.scenario.json", ScenarioFile("late"));
    const Json::Value r = rig.list.HandleList(Json::Value(Json::objectValue));
    EXPECT_EQ(r["scenarios"].size(), 2u);                    // 'late' is not loaded until a reload
    EXPECT_EQ(rig.list.HandleList(Obj("reload", "yes"))["field"].asString(), "reload");
}

TEST(ScenarioCommands, RunStartsAScenarioAndReportsItsState)
{
    Rig rig;
    Json::Value args(Json::objectValue);
    args["id"] = "alpha";
    const Json::Value r = rig.list.HandleRun(args);
    ASSERT_TRUE(r["success"].asBool()) << r.toStyledString();
    EXPECT_EQ(r["state"].asString(), "Ready");
    EXPECT_EQ(r["scenario"].asString(), "alpha");
    EXPECT_EQ(r["watch"].asString(), "Watch.");
    EXPECT_EQ(rig.clock.pauses, 1);
}

TEST(ScenarioCommands, RunReportsASetupFailureWithTheLineAndError)
{
    Rig rig;
    rig.sink.failOnCall = 1;
    rig.sink.failError = "preset not found";
    Json::Value args(Json::objectValue);
    args["id"] = "alpha";
    const Json::Value r = rig.list.HandleRun(args);
    EXPECT_FALSE(r["success"].asBool());
    EXPECT_EQ(r["state"].asString(), "SetupFailed");
    EXPECT_NE(r["error"].asString().find("preset not found"), std::string::npos);
    EXPECT_NE(r["error"].asString().find("setup line 1"), std::string::npos);
}

TEST(ScenarioCommands, RunStopStopsAndRestoresTheView)
{
    Rig rig;
    Json::Value run(Json::objectValue);
    run["id"] = "alpha";
    rig.list.HandleRun(run);
    rig.list.HandleWalk(Obj("action", "next"));
    const Json::Value r = rig.list.HandleRun(Obj("action", "stop"));
    EXPECT_TRUE(r["success"].asBool());
    EXPECT_EQ(r["state"].asString(), "Idle");
    EXPECT_EQ(rig.view.restores, 1);
}

TEST(ScenarioCommands, RunWithBadArgumentsNamesTheFieldAndChangesNothing)
{
    Rig rig;
    Json::Value r = rig.list.HandleRun(Obj("id", "nope"));
    EXPECT_FALSE(r["success"].asBool());
    EXPECT_EQ(r["field"].asString(), "id");
    EXPECT_NE(r["error"].asString().find("alpha"), std::string::npos);      // lists the valid ids

    EXPECT_EQ(rig.list.HandleRun(Json::Value(Json::objectValue))["field"].asString(), "id");
    EXPECT_EQ(rig.list.HandleRun(Obj("action", "pause"))["field"].asString(), "action");
    Json::Value both(Json::objectValue);
    both["id"] = "alpha";
    both["action"] = "stop";
    EXPECT_EQ(rig.list.HandleRun(both)["field"].asString(), "id");

    EXPECT_EQ(rig.runner.State(), RunState::Idle);
    EXPECT_EQ(rig.clock.pauses, 0);
    EXPECT_TRUE(rig.sink.calls.empty());
}

TEST(ScenarioCommands, WalkMovesThroughStepsAndRefusesWhenNothingRuns)
{
    Rig rig;
    Json::Value idle = rig.list.HandleWalk(Obj("action", "next"));
    EXPECT_FALSE(idle["success"].asBool());
    EXPECT_NE(idle["error"].asString().find("no scenario"), std::string::npos);

    Json::Value run(Json::objectValue);
    run["id"] = "alpha";
    rig.list.HandleRun(run);
    const Json::Value r = rig.list.HandleWalk(Obj("action", "next"));
    ASSERT_TRUE(r["success"].asBool());
    EXPECT_EQ(r["step"].asInt(), 0);
    EXPECT_EQ(r["stepText"].asString(), "Look at the wind.");
    EXPECT_TRUE(rig.view.overlays["weather.wind"]);
}

TEST(ScenarioCommands, WalkWithBadArgumentsNamesTheField)
{
    Rig rig;
    EXPECT_EQ(rig.list.HandleWalk(Json::Value(Json::objectValue))["field"].asString(), "action");
    EXPECT_EQ(rig.list.HandleWalk(Obj("action", "sideways"))["field"].asString(), "action");
    EXPECT_EQ(rig.list.HandleWalk(Json::Value(5))["field"].asString(), "action");
}
