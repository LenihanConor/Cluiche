// Scenarios & Walkthrough plan row 16 (live command sink, AC 13 real sink): the sink runs a setup command through the
// sim-hosted dispatch (SimQueryHost::Execute) and reports a refusal with its reason. Row 23 (AC 7): the shipped scenarios
// load with no Errors against the REAL command export (the help the registered cow.weather.* commands announce), and a
// scenario's setup runs through the real handlers.
// Spec: docs/specs/applications/cow/systems/weathertestbed/scenarios-and-walkthrough.md (Runner, sinks, AC 7, AC 13).
#include <gtest/gtest.h>

#include <Shared/Scenarios/LiveCommandSink.h>
#include <Shared/Scenarios/ScenarioLoader.h>
#include <Shared/Scenarios/ScenarioRunner.h>
#include <Shared/Scenarios/ScenarioVocabulary.h>
#include <Shared/Scenarios/SimHostCatalogue.h>
#include <Shared/Scenarios/Testing/FakeVocabulary.h>
#include <Testbeds/WeatherTestbed/WeatherTestbedWeatherChecks.h>
#include <World/Weather/Debug/WeatherCommands.h>

#include <DraoiHexWorldSimRunner/CheckRegistry.h>
#include <DiaDebugServer/SimQueryHost.h>

#include "../Weather/WeatherParamTestKit.h"

#include <filesystem>

using namespace CoW::Scenarios;
using namespace CoW::Scenarios::Testing;
using Dia::DebugServer::SimHelpInfo;
using Dia::DebugServer::SimQueryHost;
using Dia::DebugServer::SimReplyStatus;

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

    LiveCommandSink::Executor ExecutorOver(SimQueryHost& host)
    {
        return [&host](const std::string& name, const Json::Value& args, Json::Value& result)
        {
            return host.Execute(Dia::Core::StringCRC(name.c_str()), args, result);
        };
    }

    Json::Value Obj(const char* key, const char* value)
    {
        Json::Value v(Json::objectValue);
        v[key] = value;
        return v;
    }
}

TEST(LiveCommandSink, RunsTheCommandThroughTheHostAndAcceptsASuccessReply)
{
    SimQueryHost host;
    Json::Value seen;
    host.RegisterCommand("t.ok", SimHelpInfo{ "test" }, [&seen](const Json::Value& a)
    {
        seen = a;
        Json::Value r(Json::objectValue);
        r["success"] = true;
        return r;
    });
    LiveCommandSink sink(ExecutorOver(host));
    std::string error;
    EXPECT_TRUE(sink.Execute("t.ok", Obj("name", "drought"), error)) << error;
    EXPECT_EQ(seen["name"].asString(), "drought");
}

TEST(LiveCommandSink, AReplyWithNoSuccessMemberCountsAsAccepted)
{
    SimQueryHost host;
    host.RegisterQuery("t.q", SimHelpInfo{ "test" }, [](const Json::Value&) { return Json::Value(Json::objectValue); });
    LiveCommandSink sink(ExecutorOver(host));
    std::string error;
    EXPECT_TRUE(sink.Execute("t.q", Json::Value(Json::objectValue), error)) << error;
}

TEST(LiveCommandSink, ARefusalCarriesTheHandlersReason)
{
    SimQueryHost host;
    host.RegisterCommand("t.no", SimHelpInfo{ "test" }, [](const Json::Value&)
    {
        Json::Value r(Json::objectValue);
        r["success"] = false;
        r["error"] = "name: no such preset";
        return r;
    });
    LiveCommandSink sink(ExecutorOver(host));
    std::string error;
    EXPECT_FALSE(sink.Execute("t.no", Json::Value(Json::objectValue), error));
    EXPECT_NE(error.find("no such preset"), std::string::npos) << error;
}

TEST(LiveCommandSink, AnUnknownCommandIsNamedInTheError)
{
    SimQueryHost host;
    LiveCommandSink sink(ExecutorOver(host));
    std::string error;
    EXPECT_FALSE(sink.Execute("t.missing", Json::Value(Json::objectValue), error));
    EXPECT_NE(error.find("t.missing"), std::string::npos) << error;
}

TEST(LiveCommandSink, AHandlerThatThrowsIsAFailureNotACrash)
{
    SimQueryHost host;
    host.RegisterCommand("t.boom", SimHelpInfo{ "test" }, [](const Json::Value&) -> Json::Value { throw 1; });
    LiveCommandSink sink(ExecutorOver(host));
    std::string error;
    EXPECT_FALSE(sink.Execute("t.boom", Json::Value(Json::objectValue), error));
    EXPECT_FALSE(error.empty());
}

TEST(LiveCommandSink, WithNoExecutorEverythingIsRefused)
{
    LiveCommandSink sink(LiveCommandSink::Executor{});
    std::string error;
    EXPECT_FALSE(sink.Execute("t.x", Json::Value(Json::objectValue), error));
    EXPECT_FALSE(error.empty());
}

// ---- the real export: the real WeatherCommands on a real SimQueryHost ----------------------------------------------------

class RealExportTest : public WeatherParamKit::ParamStageTest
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
        adapter.reset(new CoW::Debug::SimQueryHostAdapter(host));
        ASSERT_TRUE(cmds->Register(*adapter));
    }
    void TearDown() override
    {
        cmds.reset();   // unregisters from `host` (declared before it, so destroyed after)
        WeatherParamKit::ParamStageTest::TearDown();
    }

    SimQueryHost host;
    CoW::WeatherDebug::DirectoryPresetSource presets{ Path("Cluiche/Assets/CoW") };   // the shipped presets, whatever the cwd
    std::unique_ptr<CoW::Debug::SimQueryHostAdapter> adapter;
    std::unique_ptr<CoW::WeatherDebug::WeatherCommands> cmds;
};

TEST_F(RealExportTest, TheCatalogueReadsTheRegisteredHelpOfARealCommand)
{
    SimHostCatalogue catalogue(host);
    const CommandSpec* force = catalogue.Find("cow.weather.force");
    ASSERT_NE(force, nullptr);
    bool hasAction = false;
    for (const ArgSpec& a : force->args)
    {
        if (a.name == "action") { hasAction = true; EXPECT_EQ(a.type, ArgType::Enum); EXPECT_FALSE(a.enumValues.empty()); }
    }
    EXPECT_TRUE(hasAction);
    EXPECT_EQ(catalogue.Find("cow.weather.does_not_exist"), nullptr);
}

TEST_F(RealExportTest, TheFourteenShippedScenariosLoadWithNoErrorsAgainstTheRealExport)
{
    ScenarioVocabulary vocabulary;
    std::string error;
    ASSERT_TRUE(vocabulary.LoadFromFile(Path("Cluiche/Assets/CoW/Stages/WeatherTestbed/scenarios/vocabulary.json").c_str(), error)) << error;
    SimHostCatalogue catalogue(host);
    FakeWorldIds worlds;
    worlds.worlds = { "coast_range", "dry_interior" };
    Draoi::HexWorld::SimRunner::CheckRegistry registry;
    CoW::WeatherTestbed::WeatherTestbedWeatherChecks::RegisterAll(registry);

    ValidateContext ctx;
    ctx.catalogue = &catalogue;
    ctx.vocabulary = &vocabulary;
    ctx.worlds = &worlds;
    DirectoryFolderSource folder(Path("Cluiche/Assets/CoW/Stages/WeatherTestbed/scenarios"));
    LoadResult result;
    LoadScenarioFolder(folder, ctx, &registry, result);

    for (const FileFinding& f : result.findings)
    {
        ADD_FAILURE() << f.file << ": [" << f.finding.rule << "] " << f.finding.jsonPath << " " << f.finding.message;
    }
    EXPECT_TRUE(result.rejected.empty());
    EXPECT_EQ(result.valid.size(), 14u);
}

namespace
{
    class FakeWorld : public IWorldSource
    {
    public:
        std::string CurrentWorld() const override { return "coast_range"; }
        bool IsReady() const override { return true; }
        bool Request(const std::string&, std::string&) override { return true; }
        bool HasFailed(std::string&) const override { return false; }
    };
    class FakeClock : public IClockControl { public: void Pause() override { ++pauses; } int pauses = 0; };
    class FakeView : public IViewControl
    {
    public:
        void ShowLayer(const std::string&) override {}
        void SetOverlay(const std::string&, bool) override {}
        void RestoreDefaults() override {}
    };
}

TEST_F(RealExportTest, AScenariosSetupRunsThroughTheRealHandlersAndQueuesTheMutation)
{
    ScenarioVocabulary vocabulary;
    std::string error;
    ASSERT_TRUE(vocabulary.LoadFromFile(Path("Cluiche/Assets/CoW/Stages/WeatherTestbed/scenarios/vocabulary.json").c_str(), error)) << error;
    SimHostCatalogue catalogue(host);
    LiveCommandSink sink(ExecutorOver(host));
    FakeWorld world;
    FakeClock clock;
    FakeView view;
    ScenarioRunner runner(world, sink, clock, view, vocabulary, &catalogue);

    Scenario s;
    s.id = "t_drought";
    s.world = "coast_range";
    s.setup = { "cow.weather.load_preset name=drought" };
    s.watch = "test";

    const uint32_t queuedBefore = stage.QueueCount();
    EXPECT_TRUE(runner.Start(s));
    EXPECT_EQ(runner.State(), RunState::Ready);
    EXPECT_EQ(clock.pauses, 1);
    EXPECT_GT(stage.QueueCount(), queuedBefore);   // the preset was queued on the stage by the real handler
}

TEST_F(RealExportTest, ARealRefusalStopsTheRunWithTheHandlersReasonAndTheLineNumber)
{
    ScenarioVocabulary vocabulary;
    std::string error;
    ASSERT_TRUE(vocabulary.LoadFromFile(Path("Cluiche/Assets/CoW/Stages/WeatherTestbed/scenarios/vocabulary.json").c_str(), error)) << error;
    SimHostCatalogue catalogue(host);
    LiveCommandSink sink(ExecutorOver(host));
    FakeWorld world;
    FakeClock clock;
    FakeView view;
    ScenarioRunner runner(world, sink, clock, view, vocabulary, &catalogue);

    Scenario s;
    s.id = "t_bad_preset";
    s.world = "coast_range";
    s.setup = { "cow.weather.load_preset name=not_a_preset" };
    s.watch = "test";

    EXPECT_FALSE(runner.Start(s));
    const RunStatus status = runner.GetStatus();
    EXPECT_EQ(status.state, RunState::SetupFailed);
    EXPECT_EQ(status.failedLine, 1);
    EXPECT_FALSE(status.failedError.empty());
}
