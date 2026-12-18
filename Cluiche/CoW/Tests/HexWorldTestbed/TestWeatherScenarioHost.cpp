// Scenarios & Walkthrough plan rows 18 and 19 (AC 17, 18; AC 5 and the health rule): the WeatherTestbed stage's scenario host.
// It loads the vocabulary and the scenario folder, validates against the REAL export once the weather commands exist (or
// after a wait budget), registers the three cow.scenario.* names through SimCommandSet, ticks the runner, and reports health
// (Degraded when a file was rejected or the vocabulary failed).
// Spec: docs/specs/applications/cow/systems/weathertestbed/scenarios-and-walkthrough.md (ScenarioModule, Instrumentation).
#include <gtest/gtest.h>

#include <Shared/Scenarios/Testing/FakeFolderSource.h>
#include <Testbeds/WeatherTestbed/WeatherScenarioHost.h>
#include <World/Weather/Debug/WeatherCommands.h>

#include <DiaDebugServer/SimQueryHost.h>
#include <DiaObservation/Health/HealthRegistry.h>

#include "../Weather/WeatherParamTestKit.h"

#include <filesystem>
#include <map>

using namespace CoW;
using namespace CoW::Scenarios;
using Dia::DebugServer::SimQueryHost;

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
    std::string Path(const char* relative) { return (RepoRoot() / relative).string(); }

    // Keeps the registered handlers so a test can call the cow.scenario.* names the way the console would.
    class CapturingHost : public Debug::ISimCommandHost
    {
    public:
        bool RegisterQuery(const Dia::Core::StringCRC& name, const Dia::DebugServer::SimHelpInfo&, Handler h) override
        {
            return Add(name, std::move(h));
        }
        bool RegisterCommand(const Dia::Core::StringCRC& name, const Dia::DebugServer::SimHelpInfo&, Handler h) override
        {
            return Add(name, std::move(h));
        }
        bool Unregister(const Dia::Core::StringCRC& name, Debug::EntryKind) override { return handlers.erase(name.AsChar()) > 0; }
        Json::Value Call(const char* name, const Json::Value& args)
        {
            auto it = handlers.find(name);
            if (it == handlers.end()) { ADD_FAILURE() << "not registered: " << name; return Json::Value(); }
            return it->second(args);
        }
        bool Has(const char* name) const { return handlers.count(name) != 0; }
        std::map<std::string, Handler> handlers;
        size_t failOnCall = 0;   // 1-based: the registration that is refused
    private:
        bool Add(const Dia::Core::StringCRC& name, Handler h)
        {
            if (failOnCall != 0 && ++calls == failOnCall) { return false; }
            handlers[name.AsChar()] = std::move(h);
            return true;
        }
        size_t calls = 0;
    };

    class FakeWorld : public IWorldSource
    {
    public:
        std::string CurrentWorld() const override { return current; }
        bool IsReady() const override { return ready; }
        bool Request(const std::string& world, std::string&) override { requested.push_back(world); current = world; return true; }
        bool HasFailed(std::string&) const override { return false; }
        std::string current = "coast_range";
        bool ready = true;
        std::vector<std::string> requested;
    };
    class FakeClock : public IClockControl { public: void Pause() override { ++pauses; } int pauses = 0; };
    class FakeView : public IViewControl
    {
    public:
        void ShowLayer(const std::string& id) override { layers.push_back(id); }
        void SetOverlay(const std::string& id, bool on) override { overlays.push_back(id + (on ? "=on" : "=off")); }
        void RestoreDefaults() override { ++restores; }
        std::vector<std::string> layers, overlays;
        int restores = 0;
    };

    struct Rig
    {
        FakeWorld world;
        FakeClock clock;
        FakeView view;
        std::vector<std::string> executed;
        CapturingHost commandHost;
        WeatherScenarioHost::Deps deps;

        Rig()
        {
            deps.world = &world;
            deps.clock = &clock;
            deps.view = &view;
            deps.folderPath = Path("Cluiche/Assets/CoW/Stages/WeatherTestbed/scenarios");
            deps.vocabularyPath = Path("Cluiche/Assets/CoW/Stages/WeatherTestbed/scenarios/vocabulary.json");
            deps.worldIds = []() { return std::vector<std::string>{ "coast_range", "dry_interior" }; };
            deps.execute = [this](const std::string& name, const Json::Value&, Json::Value& result)
            {
                executed.push_back(name);
                result = Json::Value(Json::objectValue);
                result["success"] = true;
                return Dia::DebugServer::SimReplyStatus::Ok;
            };
        }
    };
}

TEST(WeatherScenarioHost, StartRegistersTheThreeNamesAndLoadsTheShippedScenarios)
{
    Rig r;
    WeatherScenarioHost host(r.deps);
    ASSERT_TRUE(host.Start(r.commandHost));
    EXPECT_TRUE(r.commandHost.Has("cow.scenario.list"));
    EXPECT_TRUE(r.commandHost.Has("cow.scenario.run"));
    EXPECT_TRUE(r.commandHost.Has("cow.scenario.walk"));
    host.Update(false);   // no export host: the library loads on the first update, with the setup rules skipped
    EXPECT_TRUE(host.IsLoaded());
    ASSERT_NE(host.Library(), nullptr);
    EXPECT_EQ(host.Library()->Result().valid.size(), 14u);
    EXPECT_TRUE(host.Library()->Result().rejected.empty());
}

TEST(WeatherScenarioHost, AForcedRegistrationFailureLeavesNoneRegisteredAndStartReportsIt)
{
    for (size_t n = 1; n <= 3; ++n)
    {
        Rig r;
        r.commandHost.failOnCall = n;
        WeatherScenarioHost host(r.deps);
        EXPECT_FALSE(host.Start(r.commandHost)) << n;
        EXPECT_TRUE(r.commandHost.handlers.empty()) << n;
    }
}

TEST(WeatherScenarioHost, RunningAScenarioPausesTheClockRunsItsSetupThroughTheExecutorAndStaysReady)
{
    Rig r;
    WeatherScenarioHost host(r.deps);
    ASSERT_TRUE(host.Start(r.commandHost));
    host.Update(false);

    Json::Value args(Json::objectValue);
    args["id"] = "weather_testbed_p_drought";
    const Json::Value reply = r.commandHost.Call("cow.scenario.run", args);
    EXPECT_TRUE(reply["success"].asBool()) << reply.toStyledString();
    EXPECT_EQ(r.clock.pauses, 1);
    ASSERT_EQ(r.executed.size(), 1u);
    EXPECT_EQ(r.executed[0], "cow.weather.load_preset");
    EXPECT_EQ(host.Runner().State(), RunState::Ready);

    host.Update(true);   // the clock resumed
    EXPECT_EQ(host.Runner().State(), RunState::Running);
}

TEST(WeatherScenarioHost, ARefusedSetupLineLeavesSetupFailedWithTheReason)
{
    Rig r;
    r.deps.execute = [](const std::string&, const Json::Value&, Json::Value& result)
    {
        result = Json::Value(Json::objectValue);
        result["success"] = false;
        result["error"] = "name: no such preset";
        return Dia::DebugServer::SimReplyStatus::Ok;
    };
    WeatherScenarioHost host(r.deps);
    ASSERT_TRUE(host.Start(r.commandHost));
    host.Update(false);
    Json::Value args(Json::objectValue);
    args["id"] = "weather_testbed_p_drought";
    r.commandHost.Call("cow.scenario.run", args);
    EXPECT_EQ(host.Runner().State(), RunState::SetupFailed);
    EXPECT_NE(host.Status()["run"]["failedError"].asString().find("no such preset"), std::string::npos) << host.Status().toStyledString();
}

TEST(WeatherScenarioHost, StopEndsTheRunUnregistersTheNamesAndIsIdempotent)
{
    Rig r;
    WeatherScenarioHost host(r.deps);
    ASSERT_TRUE(host.Start(r.commandHost));
    host.Update(false);
    Json::Value args(Json::objectValue);
    args["id"] = "weather_testbed_p_drought";
    r.commandHost.Call("cow.scenario.run", args);
    host.Stop();
    EXPECT_EQ(host.Runner().State(), RunState::Idle);
    EXPECT_TRUE(r.commandHost.handlers.empty());
    host.Stop();   // again
    EXPECT_TRUE(r.commandHost.handlers.empty());
}

TEST(WeatherScenarioHost, AMissingVocabularyDegradesHealthButTheNamesStillRegister)
{
    Rig r;
    r.deps.vocabularyPath = Path("Cluiche/Assets/CoW/Stages/WeatherTestbed/scenarios/does_not_exist.json");
    WeatherScenarioHost host(r.deps);
    ASSERT_TRUE(host.Start(r.commandHost));
    host.Update(false);
    EXPECT_TRUE(r.commandHost.Has("cow.scenario.list"));
    EXPECT_EQ(host.Report().status, Dia::Observation::Health::HealthStatus::kDegraded);
}

TEST(WeatherScenarioHost, ARejectedFileDegradesHealthAndAGoodFolderIsOk)
{
    {
        Rig r;
        WeatherScenarioHost host(r.deps);
        ASSERT_TRUE(host.Start(r.commandHost));
        host.Update(false);
        EXPECT_EQ(host.Report().status, Dia::Observation::Health::HealthStatus::kOK);
    }
    Rig r;
    Testing::FakeFolderSource folder;
    folder.Add("weather_testbed_bad.scenario.json", "{ not json");
    r.deps.folder = &folder;
    WeatherScenarioHost host(r.deps);
    ASSERT_TRUE(host.Start(r.commandHost));
    host.Update(false);
    EXPECT_EQ(host.Library()->Result().rejected.size(), 1u);
    const Dia::Observation::Health::Health h = host.Report();
    EXPECT_EQ(h.status, Dia::Observation::Health::HealthStatus::kDegraded);
    EXPECT_GE(h.errors, 1u);
}

TEST(WeatherScenarioHost, ItRegistersAsAHealthReporterOnStart)
{
    Rig r;
    WeatherScenarioHost host(r.deps);
    ASSERT_TRUE(host.Start(r.commandHost));
    Dia::Observation::Health::HealthRegistry::ReporterSnapshot snaps[Dia::Observation::Health::HealthRegistry::kMaxReporters];
    unsigned int count = 0;
    Dia::Observation::Health::HealthRegistry::Instance().Snapshot(snaps, Dia::Observation::Health::HealthRegistry::kMaxReporters, count);
    bool found = false;
    for (unsigned int i = 0; i < count; ++i) { found = found || snaps[i].name == host.GetReporterName(); }
    EXPECT_TRUE(found);
    host.Stop();
    ASSERT_TRUE(host.Start(r.commandHost));   // a stopped host starts again
}

// ---- the real export ------------------------------------------------------------------------------------------------------

class WeatherScenarioHostRealExport : public WeatherParamKit::ParamStageTest
{
protected:
    void SetUp() override
    {
        WeatherParamKit::ParamStageTest::SetUp();
        ASSERT_TRUE(Load());
        SpinUp(1);
        ASSERT_TRUE(stage.IsReadyForRevision(1));
        cmds.reset(new CoW::WeatherDebug::WeatherCommands(stage));
        cmds->SetPresetSource(&presets);
        adapter.reset(new Debug::SimQueryHostAdapter(simHost));
    }
    void TearDown() override
    {
        cmds.reset();
        WeatherParamKit::ParamStageTest::TearDown();
    }

    SimQueryHost simHost;
    CoW::WeatherDebug::DirectoryPresetSource presets{ Path("Cluiche/Assets/CoW") };
    std::unique_ptr<Debug::SimQueryHostAdapter> adapter;
    std::unique_ptr<CoW::WeatherDebug::WeatherCommands> cmds;
};

TEST_F(WeatherScenarioHostRealExport, TheLibraryWaitsForTheWeatherCommandsThenLoadsAllFourteenAgainstThem)
{
    Rig r;
    r.deps.exportHost = &simHost;
    WeatherScenarioHost host(r.deps);
    ASSERT_TRUE(host.Start(r.commandHost));

    for (uint32_t i = 0; i < 5; ++i) { host.Update(false); }
    EXPECT_FALSE(host.IsLoaded());          // the weather commands are not registered yet

    ASSERT_TRUE(cmds->Register(*adapter));
    host.Update(false);
    EXPECT_TRUE(host.IsLoaded());
    ASSERT_NE(host.Library(), nullptr);
    EXPECT_EQ(host.Library()->Result().valid.size(), 14u);
    EXPECT_TRUE(host.Library()->Result().rejected.empty());
    EXPECT_EQ(host.Report().status, Dia::Observation::Health::HealthStatus::kOK);
}

TEST_F(WeatherScenarioHostRealExport, WithNoWeatherCommandsAfterTheBudgetTheSetupFilesAreRejectedAndHealthIsDegraded)
{
    Rig r;
    r.deps.exportHost = &simHost;
    WeatherScenarioHost host(r.deps);
    ASSERT_TRUE(host.Start(r.commandHost));
    for (uint32_t i = 0; i <= WeatherScenarioHost::kLoadWaitFrames; ++i) { host.Update(false); }
    EXPECT_TRUE(host.IsLoaded());           // gave up waiting
    EXPECT_FALSE(host.Library()->Result().rejected.empty());   // every scenario with a setup line names a command nobody exports
    EXPECT_EQ(host.Report().status, Dia::Observation::Health::HealthStatus::kDegraded);
}

// ---- scenario=<id> launch parameter ----

TEST(WeatherScenarioHost, LaunchScenarioRunsOnceTheLibraryHasLoaded)
{
    Rig r;
    WeatherScenarioHost host(r.deps);
    ASSERT_TRUE(host.Start(r.commandHost));
    host.SetLaunchScenario("weather_testbed_p_drought");
    EXPECT_EQ(host.Runner().State(), RunState::Idle) << "nothing runs before the library loads";
    host.Update(false);
    EXPECT_NE(host.Runner().State(), RunState::Idle);
    EXPECT_EQ(host.Runner().GetStatus().scenarioId, "weather_testbed_p_drought");
    ASSERT_FALSE(r.world.requested.empty());
    EXPECT_EQ(r.world.requested.back(), "dry_interior");
}

TEST(WeatherScenarioHost, LaunchScenarioRunsOnlyOnce)
{
    Rig r;
    WeatherScenarioHost host(r.deps);
    ASSERT_TRUE(host.Start(r.commandHost));
    host.SetLaunchScenario("weather_testbed_p_drought");
    host.Update(false);
    host.Runner().Stop();
    host.Update(false);
    EXPECT_EQ(host.Runner().State(), RunState::Idle) << "a stopped launch scenario is not restarted";
}

TEST(WeatherScenarioHost, UnknownLaunchScenarioStartsNothingAndDegradesHealth)
{
    Rig r;
    WeatherScenarioHost host(r.deps);
    ASSERT_TRUE(host.Start(r.commandHost));
    host.SetLaunchScenario("no_such_scenario");
    host.Update(false);
    EXPECT_EQ(host.Runner().State(), RunState::Idle);
    EXPECT_NE(host.Report().status, Dia::Observation::Health::HealthStatus::kOK);
    EXPECT_EQ(host.Status()["launch_scenario"].asString(), "no_such_scenario");
}

TEST(WeatherScenarioHost, NoLaunchScenarioLeavesTheRunnerIdle)
{
    Rig r;
    WeatherScenarioHost host(r.deps);
    ASSERT_TRUE(host.Start(r.commandHost));
    host.Update(false);
    EXPECT_EQ(host.Runner().State(), RunState::Idle);
}

TEST(WeatherScenarioHost, LaunchScenarioWaitsForTheStagesOwnWorldLoad)
{
    Rig r;
    r.world.ready = false;   // the stage's initial bundle load is still in flight
    WeatherScenarioHost host(r.deps);
    ASSERT_TRUE(host.Start(r.commandHost));
    host.SetLaunchScenario("weather_testbed_p_coastal_storm");
    host.Update(false);
    host.Update(false);
    EXPECT_EQ(host.Runner().State(), RunState::Idle) << "no run (and no refused world request) while a load is in flight";
    EXPECT_TRUE(r.world.requested.empty());
    r.world.ready = true;
    host.Update(false);
    EXPECT_NE(host.Runner().State(), RunState::Idle);
    EXPECT_EQ(host.Runner().GetStatus().scenarioId, "weather_testbed_p_coastal_storm");
}
