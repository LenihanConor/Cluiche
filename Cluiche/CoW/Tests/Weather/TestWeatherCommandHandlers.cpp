// A4 weather-debug Feature 5, task 15a (nine names since weather-influence Task 20): the sim-hosted cow.weather.* names (AC 12) and the handlers behind them
// (AC 13, 14, 15, 19, load_preset). Registration runs over a capturing host (it validates the help through the real
// CopyHelp and keeps the handlers); the handlers run over the real stage (hand-built 8x6 world, manual spin-up).
#include <TestPaths.h>
#include <World/Weather/WeatherModule.h>   // first: pulls WorldGenerationModule.h before windows.h
#include <World/Weather/WeatherMessages.h>
#include <World/WorldGen/WorldGenerationMessages.h>

#include "WeatherParamTestKit.h"
#include "../WorldStep/WorldStepTestRig.h"

#include <chrono>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

#include <DiaDebugServer/SimHelpInfo.h>
#include <DiaDeferredStep/Testing/LogCapture.h>
#include <DiaMessageBus/Bus.h>
#include <DiaValueSchema/ValueSchemaLoader.h>
#include <DiaValueSchema/ValueSchemaRegistry.h>
#include <World/Weather/Debug/WeatherCommands.h>
#include <Shared/Debug/SimCommandSet.h>
#include <World/Weather/WeatherSaveFields.h>
#include <Shared/WorldSimNames.h>

namespace
{
using namespace WeatherParamKit;
using CoW::Debug::EntryKind;
using CoW::WeatherDebug::IWeatherPresetSource;
using CoW::WeatherDebug::WeatherCommands;
using Draoi::HexWorld::Weather::ForcingKind;
namespace fs = std::filesystem;

constexpr uint32_t kCells = 48;   // the FakeWorldSource grid, 8 x 6

// Records registrations like the real host: the help must pass CopyHelp (so every limit is enforced), a name registers
// once, and the Nth attempt can be forced to fail. Keeps the handlers so the registered names can be called.
class CapturingHost : public CoW::Debug::ISimCommandHost
{
public:
    bool RegisterQuery(const Dia::Core::StringCRC& name, const Dia::DebugServer::SimHelpInfo& help, Handler handler) override
    {
        return Add(name, EntryKind::kQuery, help, handler);
    }
    bool RegisterCommand(const Dia::Core::StringCRC& name, const Dia::DebugServer::SimHelpInfo& help, Handler handler) override
    {
        return Add(name, EntryKind::kCommand, help, handler);
    }
    bool Unregister(const Dia::Core::StringCRC& name, EntryKind kind) override
    {
        for (size_t i = 0; i < live.size(); ++i)
        {
            if (live[i].name == name.AsChar() && live[i].kind == kind) { live.erase(live.begin() + static_cast<long>(i)); return true; }
        }
        return false;
    }
    Json::Value Call(const char* name, const Json::Value& args)
    {
        for (Entry& e : live) { if (e.name == name) { return e.handler(args); } }
        ADD_FAILURE() << "not registered: " << name;
        return Json::Value();
    }
    bool Has(const char* name) const { for (const Entry& e : live) { if (e.name == name) { return true; } } return false; }

    struct Entry
    {
        std::string name;
        EntryKind kind;
        Dia::DebugServer::SimHelpStored help;
        Handler handler;
    };
    std::vector<Entry> live;
    uint32_t failOnNth = 0;
    uint32_t attempts = 0;
    uint32_t helpRejected = 0;

private:
    bool Add(const Dia::Core::StringCRC& name, EntryKind kind, const Dia::DebugServer::SimHelpInfo& help, Handler handler)
    {
        ++attempts;
        if (attempts == failOnNth) { return false; }
        Entry e;
        e.name = name.AsChar();
        e.kind = kind;
        if (Dia::DebugServer::CopyHelp(help, e.help) != Dia::DebugServer::SimHelpResult::Ok) { ++helpRejected; return false; }
        for (const Entry& other : live) { if (other.name == e.name) { return false; } }
        e.handler = handler;
        live.push_back(e);
        return true;
    }
};

const char* const kExpectedNames[9] = {
    "cow.weather.force", "cow.weather.wind", "cow.weather.params", "cow.weather.state",
    "cow.weather.load_preset", "cow.weather.find", "cow.weather.info", "cow.weather.influence", "cow.weather.records" };

fs::path RepoAssetRoot()
{
    std::error_code ec;
    fs::path dir = fs::absolute(fs::path(__FILE__), ec).parent_path();
    while (!dir.empty())
    {
        if (fs::is_directory(dir / "Cluiche/Assets/CoW/Global/Weather/Presets", ec)) { return dir / "Cluiche/Assets/CoW"; }
        const fs::path parent = dir.parent_path();
        if (parent == dir) { break; }
        dir = parent;
    }
    ADD_FAILURE() << "shipped weather presets not found";
    return fs::path();
}

std::string ReadLayersSidecar()
{
    std::error_code ec;
    fs::path dir = fs::absolute(fs::path(__FILE__), ec).parent_path();
    while (!dir.empty())
    {
        const fs::path candidate = dir / "Cluiche/Assets/CoW/Global/Weather/weather_layers.schema.json";
        if (fs::is_regular_file(candidate, ec))
        {
            std::ifstream in(candidate, std::ios::binary);
            std::stringstream ss;
            ss << in.rdbuf();
            return ss.str();
        }
        const fs::path parent = dir.parent_path();
        if (parent == dir) { break; }
        dir = parent;
    }
    ADD_FAILURE() << "layers sidecar not found";
    return std::string();
}

// A preset source over fixed documents.
class FakePresets : public IWeatherPresetSource
{
public:
    void List(std::vector<std::string>& names) override { names.clear(); for (auto& p : docs) { names.push_back(p.first); } }
    bool Load(const char* name, Json::Value& doc, std::string& error) override
    {
        for (auto& p : docs) { if (p.first == name) { doc = p.second; return true; } }
        error = "missing";
        return false;
    }
    std::vector<std::pair<std::string, Json::Value>> docs;
};

class FakeHistory : public CoW::Weather::IPrecipitationHistory
{
public:
    bool IsTracked() const override { return true; }
    uint32_t RetainedWeeks() const override { return 6; }
    uint32_t CellCount() const override { return kCells; }
    bool ReadWeek(uint32_t weeksAgo, float* out, uint32_t n) const override
    {
        if (weeksAgo >= 6) { return false; }
        for (uint32_t i = 0; i < n; ++i) { out[i] = 0.0f; }
        return true;
    }
};

Json::Value Args(const char* json) { return ParseJson(json); }

class WeatherCommandHandlersTest : public ParamStageTest
{
protected:
    void SetUp() override
    {
        ParamStageTest::SetUp();
        ASSERT_TRUE(Load()) << err.key << ": " << err.reason;
        SpinUp(1);
        ASSERT_TRUE(stage.IsReadyForRevision(1));
        cmds.reset(new WeatherCommands(stage));
    }
    void TearDown() override
    {
        cmds.reset();
        ParamStageTest::TearDown();
    }
    uint32_t Forcings() const { const auto* s = stage.ReadableSim(); return s != nullptr ? s->ForcingCount() : 0; }
    uint32_t WindForcings() const
    {
        const auto* s = stage.ReadableSim();
        uint32_t n = 0;
        if (s == nullptr) { return 0; }
        for (uint32_t i = 0; i < s->LiveForcings().Size(); ++i) { if (s->LiveForcings()[i].kind == ForcingKind::WindOverride) { ++n; } }
        return n;
    }
    // A request that must be refused: success false, `field` named in both the field member and the message, nothing queued.
    void ExpectRejected(const Json::Value& reply, const char* field)
    {
        ASSERT_TRUE(reply.isObject());
        EXPECT_FALSE(reply["success"].asBool()) << DumpJson(reply);
        EXPECT_EQ(std::string(field), reply["field"].asString()) << DumpJson(reply);
        EXPECT_NE(std::string::npos, reply["error"].asString().find(field)) << DumpJson(reply);
        EXPECT_EQ(0u, stage.QueueCount());
    }
    void ExpectQueued(const Json::Value& reply, uint32_t depth)
    {
        EXPECT_TRUE(reply["success"].asBool()) << DumpJson(reply);
        EXPECT_TRUE(reply["queued"].asBool()) << DumpJson(reply);
        EXPECT_NE(std::string::npos, reply["message"].asString().find("next Capture")) << DumpJson(reply);
        EXPECT_EQ(depth, stage.QueueCount());
    }
    CapturingHost host;   // outlives `cmds` (reset in TearDown), which unregisters from it
    std::unique_ptr<WeatherCommands> cmds;
};

// ---- AC 12: registration ----------------------------------------------------------------------------------------------

TEST_F(WeatherCommandHandlersTest, RegistersExactlyTheEightNamesEachWithHelp)
{
    ASSERT_TRUE(cmds->Register(host));
    EXPECT_TRUE(cmds->IsRegistered());
    EXPECT_STREQ("", cmds->FailedEntry());
    EXPECT_EQ(0u, host.helpRejected);
    ASSERT_EQ(9u, host.live.size());
    std::set<std::string> got;
    for (const auto& e : host.live)
    {
        got.insert(e.name);
        EXPECT_GT(strlen(e.help.description), 0u) << e.name;
        EXPECT_LE(strlen(e.help.description), 256u) << e.name;
        EXPECT_STREQ("weather", e.help.category) << e.name;
        EXPECT_STREQ("WeatherModule", e.help.owner) << e.name;
        EXPECT_LE(e.help.paramCount, 16u) << e.name;
        EXPECT_GT(e.help.paramCount, 0u) << e.name;
    }
    EXPECT_EQ(std::set<std::string>(kExpectedNames, kExpectedNames + 9), got);
    EXPECT_FALSE(host.Has("cow.weather.reload"));      // retired
    EXPECT_TRUE(host.Has("cow.weather.influence"));    // Feature 7 (weather-influence Task 20)
    for (const auto& e : host.live)
    {
        const bool query = e.name == "cow.weather.find" || e.name == "cow.weather.info";
        EXPECT_EQ(query ? EntryKind::kQuery : EntryKind::kCommand, e.kind) << e.name;
    }
    EXPECT_LE(WeatherCommands::kCommandCount, 192u);   // SimQueryHost::kMaxHandlers
}

TEST_F(WeatherCommandHandlersTest, ForcedFailureOfAnyNthRegistrationLeavesNothingAndNamesTheEntry)
{
    for (uint32_t n = 1; n <= 9; ++n)
    {
        CapturingHost failing;
        failing.failOnNth = n;
        EXPECT_FALSE(cmds->Register(failing)) << n;
        EXPECT_FALSE(cmds->IsRegistered()) << n;
        EXPECT_EQ(0u, failing.live.size()) << "failure at " << n;
        EXPECT_STREQ(kExpectedNames[n - 1], cmds->FailedEntry()) << n;
    }
    ASSERT_TRUE(cmds->Register(host));   // a later clean attempt works and clears the failure
    EXPECT_STREQ("", cmds->FailedEntry());
}

TEST_F(WeatherCommandHandlersTest, UnregisterRemovesEveryNameAndIsIdempotent)
{
    ASSERT_TRUE(cmds->Register(host));
    cmds->Unregister();
    EXPECT_EQ(0u, host.live.size());
    EXPECT_FALSE(cmds->IsRegistered());
    cmds->Unregister();
    ASSERT_TRUE(cmds->Register(host));   // again, no duplicates
    EXPECT_EQ(9u, host.live.size());
}

TEST_F(WeatherCommandHandlersTest, ParamsActionsAndCycleAreReachableUnderTheOneName)
{
    ASSERT_TRUE(cmds->Register(host));
    EXPECT_TRUE(host.Call("cow.weather.params", Args(R"({"action":"list"})"))["success"].asBool());
    EXPECT_TRUE(host.Call("cow.weather.params", Args(R"({"action":"get","key":"solar.cloud_albedo"})"))["success"].asBool());
    EXPECT_TRUE(host.Call("cow.weather.params", Args(R"({"action":"set","key":"solar.cloud_albedo","value":0.5})"))["success"].asBool());
    EXPECT_TRUE(host.Call("cow.weather.params", Args(R"({"action":"reload"})"))["success"].asBool());
    const Json::Value save = host.Call("cow.weather.params", Args(R"({"action":"save_defaults"})"));
    EXPECT_FALSE(save["success"].asBool());   // reachable; no sidecar IO is wired here, so it says so
    EXPECT_NE(std::string::npos, save["error"].asString().find("sidecar")) << DumpJson(save);
    const Json::Value cycle = host.Call("cow.weather.params", Args(R"({"action":"cycle","id":"x","enabled":true})"));
    EXPECT_FALSE(cycle["success"].asBool());
    EXPECT_NE(std::string::npos, cycle["error"].asString().find("unknown cycle id 'x'")) << DumpJson(cycle);   // no cycles loaded here
    EXPECT_EQ("id", cycle["field"].asString());
    EXPECT_EQ(2u, stage.QueueCount());   // the set and the reload
}

TEST_F(WeatherCommandHandlersTest, EveryRegisteredHandlerAnswersAnObject)
{
    ASSERT_TRUE(cmds->Register(host));
    for (const char* name : kExpectedNames) { EXPECT_TRUE(host.Call(name, Json::Value(Json::objectValue)).isObject()) << name; }
}

// ---- AC 13: force and wind queue and take effect at the next Capture ---------------------------------------------------

// AC 13 storm half (weather-influence Task 22a): storm is an influence, not two holds. This fixture loads no influence kinds,
// so the book refuses it with BadKind; the success path is in TestWeatherInfluenceCommands.cpp. Either way no hold is queued.
TEST_F(WeatherCommandHandlersTest, ForceStormNoLongerQueuesAnyHold)
{
    const Json::Value r = cmds->Force(Args(R"({"action":"storm","cell":10,"intensity":0.8,"weeks":4})"));
    EXPECT_FALSE(r["success"].asBool()) << DumpJson(r);
    EXPECT_NE(std::string::npos, r["error"].asString().find("BadKind")) << DumpJson(r);
    EXPECT_EQ(0u, stage.QueueCount());
    Step(0);
    EXPECT_EQ(0u, Forcings());
}

TEST_F(WeatherCommandHandlersTest, ForceHighPressureAndRainQueueTheirForcings)
{
    ExpectQueued(cmds->Force(Args(R"({"action":"high_pressure","cell":3,"intensity":1,"weeks":6})")), 2);
    Step(0);
    EXPECT_EQ(2u, Forcings());
    ExpectQueued(cmds->Force(Args(R"({"action":"rain","cell":4,"amount":0.5})")), 1);
    Step(7);
    EXPECT_GE(Forcings(), 2u);
}

TEST_F(WeatherCommandHandlersTest, WindSetQueuesOneOverrideAndTakesEffectAtTheNextCapture)
{
    ExpectQueued(cmds->Wind(Args(R"({"action":"set","cell":7,"degrees":90,"speed":0.5})")), 1);
    EXPECT_EQ(0u, WindForcings());
    Step(0);
    EXPECT_EQ(1u, WindForcings());
}

TEST_F(WeatherCommandHandlersTest, RepliesCarryTheDayWhenAProviderIsWiredAndOmitItOtherwise)
{
    Json::Value r = cmds->Force(Args(R"({"action":"rain","cell":4,"amount":0.5})"));
    EXPECT_FALSE(r.isMember("effectiveDay")) << DumpJson(r);
    cmds->SetDayProvider([]() { CoW::Debug::ParamDayInfo d; d.effectiveDay = 42; d.deferLag = 3; return d; });
    r = cmds->Force(Args(R"({"action":"rain","cell":4,"amount":0.5})"));
    EXPECT_EQ(42u, r["effectiveDay"].asUInt()) << DumpJson(r);
    EXPECT_EQ(45u, r["visibleDay"].asUInt()) << DumpJson(r);
    r = cmds->Wind(Args(R"({"action":"clear"})"));
    EXPECT_EQ(42u, r["effectiveDay"].asUInt()) << DumpJson(r);
    r = cmds->Params(Args(R"({"action":"set","key":"solar.cloud_albedo","value":0.5})"));
    EXPECT_EQ(42u, r["effectiveDay"].asUInt()) << DumpJson(r);
}

TEST_F(WeatherCommandHandlersTest, ParamsSetAppliesAtTheNextCaptureAndNotBeforeAndOmitsTheDayWhenUnknown)
{
    const Json::Value r = cmds->Params(Args(R"({"action":"set","key":"solar.cloud_albedo","value":0.5})"));
    ExpectQueued(r, 1);
    EXPECT_FALSE(r.isMember("effectiveDay")) << DumpJson(r);
    EXPECT_FLOAT_EQ(0.4f, Snapshot().cloudAlbedo);
    Step(0);
    EXPECT_FLOAT_EQ(0.5f, Snapshot().cloudAlbedo);
}

// Living Weather row 10c: through the real command, a bool set false and then true applies both times, and `get` agrees.
TEST_F(WeatherCommandHandlersTest, ParamsBoolSetFalseThenTrueAppliesBothAndGetAgrees)
{
    EXPECT_TRUE(Snapshot().stormGenesisEnabled);
    ExpectQueued(cmds->Params(Args(R"({"action":"set","key":"storm.genesis_enabled","value":false})")), 1);
    Step(0);
    EXPECT_FALSE(Snapshot().stormGenesisEnabled);
    Json::Value g = cmds->Params(Args(R"({"action":"get","key":"storm.genesis_enabled"})"));
    EXPECT_FALSE(g["value"].asBool()) << DumpJson(g);
    ASSERT_TRUE(cmds->Params(Args(R"({"action":"set","key":"storm.genesis_enabled","value":true})"))["success"].asBool());
    Step(7);
    EXPECT_TRUE(Snapshot().stormGenesisEnabled);
    g = cmds->Params(Args(R"({"action":"get","key":"storm.genesis_enabled"})"));
    EXPECT_TRUE(g["value"].asBool()) << DumpJson(g);
}

TEST_F(WeatherCommandHandlersTest, ParamsBadSetIsRejectedNamingTheKeyAndQueuesNothing)
{
    Json::Value r = cmds->Params(Args(R"({"action":"set","key":"solar.cloud_albedo","value":9})"));
    EXPECT_FALSE(r["success"].asBool());
    EXPECT_NE(std::string::npos, r["error"].asString().find("solar.cloud_albedo")) << DumpJson(r);
    r = cmds->Params(Args(R"({"action":"set","key":"no.such","value":1})"));
    EXPECT_FALSE(r["success"].asBool());
    r = cmds->Params(Args(R"({"action":"bogus"})"));
    ExpectRejected(r, "action");
    r = cmds->Params(Args(R"({})"));
    EXPECT_FALSE(r["success"].asBool());
    EXPECT_EQ(0u, stage.QueueCount());
}

// ---- AC 14 / 15: bad input names the field and queues nothing ---------------------------------------------------------

TEST_F(WeatherCommandHandlersTest, ForceBadInputNamesTheFieldAndQueuesNothing)
{
    ExpectRejected(cmds->Force(Args(R"({})")), "action");
    ExpectRejected(cmds->Force(Args(R"({"action":"bogus"})")), "action");
    ExpectRejected(cmds->Force(Args(R"({"action":"storm","intensity":0.5,"weeks":3})")), "cell");
    ExpectRejected(cmds->Force(Args(R"({"action":"storm","cell":48,"intensity":0.5,"weeks":3})")), "cell");   // unknown cell
    ExpectRejected(cmds->Force(Args(R"({"action":"storm","cell":1,"intensity":2,"weeks":3})")), "intensity");
    ExpectRejected(cmds->Force(Args(R"({"action":"storm","cell":1,"weeks":3})")), "intensity");
    ExpectRejected(cmds->Force(Args(R"({"action":"storm","cell":1,"intensity":0.5,"weeks":14})")), "weeks");
    ExpectRejected(cmds->Force(Args(R"({"action":"storm","cell":1,"intensity":0.5,"weeks":0})")), "weeks");
    ExpectRejected(cmds->Force(Args(R"({"action":"high_pressure","cell":1,"intensity":0.5,"weeks":53})")), "weeks");
    ExpectRejected(cmds->Force(Args(R"({"action":"rain","cell":1,"amount":-0.1})")), "amount");
    ExpectRejected(cmds->Force(Args(R"({"action":"rain","cell":"x","amount":0.1})")), "cell");
    ExpectRejected(cmds->Force(Json::Value("not an object")), "action");
}

TEST_F(WeatherCommandHandlersTest, WindBadInputNamesTheFieldAndQueuesNothing)
{
    ExpectRejected(cmds->Wind(Args(R"({})")), "action");
    ExpectRejected(cmds->Wind(Args(R"({"action":"bogus"})")), "action");
    ExpectRejected(cmds->Wind(Args(R"({"action":"set","degrees":10,"speed":0.5})")), "cell");
    ExpectRejected(cmds->Wind(Args(R"({"action":"set","cell":99,"degrees":10,"speed":0.5})")), "cell");
    ExpectRejected(cmds->Wind(Args(R"({"action":"set","cell":1,"degrees":361,"speed":0.5})")), "degrees");
    ExpectRejected(cmds->Wind(Args(R"({"action":"set","cell":1,"degrees":10,"speed":1.5})")), "speed");
    ExpectRejected(cmds->Wind(Args(R"({"action":"set","cell":1,"degrees":10})")), "speed");
}

TEST_F(WeatherCommandHandlersTest, SetRegionWithoutAResolverOrWithABadSelectorNamesTheSelector)
{
    ExpectRejected(cmds->Wind(Args(R"({"action":"set_region","selector":"coast","degrees":10,"speed":0.5})")), "selector");   // no resolver
    cmds->SetSelectorResolver([](const char*, Dia::Core::Containers::DynamicArray<uint32_t>&) { return false; });
    ExpectRejected(cmds->Wind(Args(R"({"action":"set_region","selector":"nope","degrees":10,"speed":0.5})")), "selector");
    cmds->SetSelectorResolver([](const char*, Dia::Core::Containers::DynamicArray<uint32_t>&) { return true; });   // selects nothing
    ExpectRejected(cmds->Wind(Args(R"({"action":"set_region","selector":"empty","degrees":10,"speed":0.5})")), "selector");
    cmds->SetSelectorResolver([](const char*, Dia::Core::Containers::DynamicArray<uint32_t>& cells) { cells.Add(5); cells.Add(kCells); return true; });
    ExpectRejected(cmds->Wind(Args(R"({"action":"set_region","selector":"far","degrees":10,"speed":0.5})")), "selector");   // cell out of range
    cmds->SetSelectorResolver([](const char*, Dia::Core::Containers::DynamicArray<uint32_t>& cells) { cells.Add(5); return true; });
    ExpectRejected(cmds->Wind(Args(R"({"action":"set_region","degrees":10,"speed":0.5})")), "region");   // neither selector nor region
    ExpectRejected(cmds->Wind(Args(R"({"action":"set_region","selector":"ok","degrees":400,"speed":0.5})")), "degrees");
}

// AC 15: ONE region forcing covering exactly the selector's cells (unsorted with a duplicate in, sorted and unique out).
TEST_F(WeatherCommandHandlersTest, SetRegionQueuesOneForcingCoveringExactlyTheSelectorsCells)
{
    cmds->SetSelectorResolver([](const char* name, Dia::Core::Containers::DynamicArray<uint32_t>& cells) {
        if (strcmp(name, "ridge") != 0) { return false; }
        for (uint32_t c : { 9u, 3u, 1u, 3u, 2u }) { cells.Add(c); }
        return true;
    });
    ExpectQueued(cmds->Wind(Args(R"({"action":"set_region","selector":"ridge","degrees":180,"speed":0.75})")), 1);
    EXPECT_EQ(0u, stage.ReadableSim()->CellSetCount());   // not before Capture
    Step(0);
    const auto* sim = stage.ReadableSim();
    ASSERT_NE(nullptr, sim);
    EXPECT_EQ(1u, sim->ForcingCount());
    ASSERT_EQ(1u, sim->CellSetCount());
    const auto& sets = sim->LiveCellSets();
    ASSERT_EQ(4u, sets.counts[0]);
    const uint32_t expected[4] = { 1, 2, 3, 9 };
    for (uint32_t i = 0; i < 4; ++i) { EXPECT_EQ(expected[i], sets.cells[i]) << i; }
    EXPECT_EQ(Draoi::HexWorld::Weather::ForcingKind::WindOverride, sim->LiveForcings()[0u].kind);
    EXPECT_EQ(0u, sim->LiveForcings()[0u].cellSet);
}

TEST_F(WeatherCommandHandlersTest, SetRegionAcceptsTheRegionAlias)
{
    cmds->SetSelectorResolver([](const char*, Dia::Core::Containers::DynamicArray<uint32_t>& cells) { cells.Add(6); return true; });
    ExpectQueued(cmds->Wind(Args(R"({"action":"set_region","region":"north","degrees":0,"speed":1})")), 1);
}

TEST_F(WeatherCommandHandlersTest, ClearRemovesEveryWindOverrideAtTheNextCaptureAndKeepsTheRest)
{
    cmds->SetSelectorResolver([](const char*, Dia::Core::Containers::DynamicArray<uint32_t>& cells) { cells.Add(4); cells.Add(5); return true; });
    ASSERT_TRUE(cmds->Wind(Args(R"({"action":"set","cell":1,"degrees":10,"speed":0.5})"))["success"].asBool());
    ASSERT_TRUE(cmds->Wind(Args(R"({"action":"set","cell":2,"degrees":20,"speed":0.5})"))["success"].asBool());
    ASSERT_TRUE(cmds->Wind(Args(R"({"action":"set_region","selector":"r","degrees":30,"speed":0.5})"))["success"].asBool());
    ASSERT_TRUE(cmds->Force(Args(R"({"action":"high_pressure","cell":3,"intensity":0.5,"weeks":10})"))["success"].asBool());
    Step(0);
    EXPECT_EQ(3u, WindForcings());
    EXPECT_EQ(5u, Forcings());
    ExpectQueued(cmds->Wind(Args(R"({"action":"clear"})")), 1);
    EXPECT_EQ(3u, WindForcings());   // not before Capture
    Step(7);
    EXPECT_EQ(0u, WindForcings());
    EXPECT_EQ(2u, Forcings());       // the high-pressure forcings stay
}

// ---- AC 19: a full queue is an error reply, not a drop ----------------------------------------------------------------

TEST_F(WeatherCommandHandlersTest, AFullQueueIsAnErrorReplyForEveryMutationAndNothingIsDropped)
{
    cmds->SetSelectorResolver([](const char*, Dia::Core::Containers::DynamicArray<uint32_t>& cells) { cells.Add(1); return true; });
    for (uint32_t i = 0; i < 128; ++i) { ASSERT_TRUE(stage.QueueClearWindOverrides()) << i; }
    const char* const full[] = {
        R"({"action":"rain","cell":1,"amount":0.5})", R"({"action":"high_pressure","cell":1,"intensity":0.5,"weeks":2})" };
    for (const char* a : full)
    {
        const Json::Value r = cmds->Force(Args(a));
        EXPECT_FALSE(r["success"].asBool()) << DumpJson(r);
        EXPECT_NE(std::string::npos, r["error"].asString().find("queue is full")) << DumpJson(r);
    }
    EXPECT_FALSE(cmds->Wind(Args(R"({"action":"set","cell":1,"degrees":1,"speed":1})"))["success"].asBool());
    EXPECT_FALSE(cmds->Wind(Args(R"({"action":"set_region","selector":"r","degrees":1,"speed":1})"))["success"].asBool());
    EXPECT_FALSE(cmds->Wind(Args(R"({"action":"clear"})"))["success"].asBool());
    EXPECT_FALSE(cmds->Params(Args(R"({"action":"set","key":"solar.cloud_albedo","value":0.5})"))["success"].asBool());
    EXPECT_FALSE(cmds->Params(Args(R"({"action":"reload"})"))["success"].asBool());
    EXPECT_EQ(128u, stage.QueueCount());
}

TEST_F(WeatherCommandHandlersTest, AHighPressureNeedingTwoSlotsWithOneFreeQueuesNeitherForcing)
{
    for (uint32_t i = 0; i < 127; ++i) { ASSERT_TRUE(stage.QueueClearWindOverrides()) << i; }
    const Json::Value r = cmds->Force(Args(R"({"action":"high_pressure","cell":1,"intensity":0.5,"weeks":2})"));
    EXPECT_FALSE(r["success"].asBool()) << DumpJson(r);
    EXPECT_EQ(127u, stage.QueueCount());   // all-or-nothing: not even the first forcing was queued
}

// ---- state ------------------------------------------------------------------------------------------------------------

class WeatherCommandStateTest : public WeatherCommandHandlersTest
{
protected:
    void SetUp() override
    {
        WeatherCommandHandlersTest::SetUp();
        Dia::ValueSchema::LoadResult r = Dia::ValueSchema::ValueSchemaLoader::LoadFromText(ReadLayersSidecar().c_str(), "layers.json");
        ASSERT_TRUE(r.mOk);
        for (unsigned i = 0; i < r.mEntries.Size(); ++i) { ASSERT_EQ(Dia::ValueSchema::RegisterResult::Ok, layers.Register(r.mEntries[i])); }
        layers.Publish();
        Draoi::HexWorld::SaveError serr;
        ASSERT_TRUE(CoW::Weather::ResolveWeatherSaveFields(layers, fields, serr)) << serr.field.AsCStr();
        spec = CoW::Weather::WeatherSaveRecordSpec(fields);
        static int counter = 0;
        dir = Dia::Testing::TempDir() / ("cow_weather_cmd_state_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "_" + std::to_string(counter++));
        cmds->SetStateDirectory(dir.string());
        cmds->SetRecordSpecSource([this]() { return &spec; });
    }
    void TearDown() override
    {
        std::error_code ec;
        fs::remove_all(dir, ec);
        WeatherCommandHandlersTest::TearDown();
    }
    Dia::ValueSchema::ValueSchemaRegistry layers;
    Draoi::HexWorld::SavedField fields[CoW::Weather::kWeatherSaveFieldCount];
    CoW::WorldStep::RecordSpec spec;
    fs::path dir;
};

TEST_F(WeatherCommandStateTest, ExportWritesTheFileAndImportQueuesAReplaceForTheNextCapture)
{
    Step(0);
    const Json::Value exported = cmds->State(Args(R"({"action":"export","file":"snap"})"));
    EXPECT_TRUE(exported["success"].asBool()) << DumpJson(exported);
    EXPECT_TRUE(fs::is_regular_file(dir / "snap.json"));
    EXPECT_EQ(0u, stage.QueueCount());   // export is not a mutation
    const uint32_t replaces = stage.StateReplaceCount();
    const Json::Value imported = cmds->State(Args(R"({"action":"import","file":"snap"})"));
    ExpectQueued(imported, 1);
    EXPECT_EQ(replaces, stage.StateReplaceCount());   // not before Capture
    Step(7);
    EXPECT_EQ(replaces + 1, stage.StateReplaceCount());
}

TEST_F(WeatherCommandStateTest, BadStateInputNamesTheFieldAndQueuesNothing)
{
    ExpectRejected(cmds->State(Args(R"({})")), "action");
    ExpectRejected(cmds->State(Args(R"({"action":"bogus"})")), "action");
    ExpectRejected(cmds->State(Args(R"({"action":"export"})")), "file");
    ExpectRejected(cmds->State(Args(R"({"action":"export","file":"../evil"})")), "file");
    ExpectRejected(cmds->State(Args(R"({"action":"import","file":"a/b"})")), "file");
    const Json::Value missing = cmds->State(Args(R"({"action":"import","file":"does_not_exist"})"));
    EXPECT_FALSE(missing["success"].asBool()) << DumpJson(missing);
    EXPECT_EQ("file", missing["field"].asString());
    EXPECT_EQ(0u, stage.QueueCount());
}

TEST_F(WeatherCommandStateTest, ImportWithoutARecordSpecIsRefusedNamingIt)
{
    Step(0);
    ASSERT_TRUE(cmds->State(Args(R"({"action":"export","file":"snap"})"))["success"].asBool());
    cmds->SetRecordSpecSource(nullptr);
    const Json::Value r = cmds->State(Args(R"({"action":"import","file":"snap"})"));
    EXPECT_FALSE(r["success"].asBool()) << DumpJson(r);
    EXPECT_NE(std::string::npos, r["error"].asString().find("schema")) << DumpJson(r);
    EXPECT_EQ(0u, stage.QueueCount());
}

// ---- load_preset ------------------------------------------------------------------------------------------------------

TEST_F(WeatherCommandHandlersTest, LoadPresetLoadsValidatesAndQueuesEveryShippedPreset)
{
    CoW::WeatherDebug::DirectoryPresetSource source(RepoAssetRoot().string());
    cmds->SetPresetSource(&source);
    std::vector<std::string> names;
    source.List(names);
    ASSERT_EQ(5u, names.size());
    for (const std::string& name : names)
    {
        Json::Value a(Json::objectValue);
        a["name"] = name;
        const Json::Value r = cmds->LoadPreset(a);
        ExpectQueued(r, 1);
        EXPECT_EQ(name, r["preset"].asString());
        Step(0);   // drains it (the preset applies at Capture)
        EXPECT_EQ(0u, stage.QueueCount());
    }
}

TEST_F(WeatherCommandHandlersTest, UnknownPresetListsTheAvailableNamesAndQueuesNothing)
{
    CoW::WeatherDebug::DirectoryPresetSource source(RepoAssetRoot().string());
    cmds->SetPresetSource(&source);
    const Json::Value r = cmds->LoadPreset(Args(R"({"name":"no_such_preset"})"));
    ExpectRejected(r, "name");
    for (const char* n : { "coastal_storm", "drought", "rain_shadow", "spring_melt", "winter_snow" })
    {
        EXPECT_NE(std::string::npos, r["error"].asString().find(n)) << n << ": " << DumpJson(r);
    }
    ExpectRejected(cmds->LoadPreset(Args(R"({})")), "name");
    ExpectRejected(cmds->LoadPreset(Args(R"({"name":"../../x"})")), "name");   // never reaches the filesystem
}

TEST_F(WeatherCommandHandlersTest, AnInvalidPresetDocumentIsRejectedNamingTheKeyAndQueuesNothing)
{
    FakePresets presets;
    presets.docs.push_back({ "broken", Args(R"({"format":"draoi.weather_preset","version":1,"name":"broken","season":"Summer","bogus_key":1})") });
    cmds->SetPresetSource(&presets);
    const Json::Value r = cmds->LoadPreset(Args(R"({"name":"broken"})"));
    EXPECT_FALSE(r["success"].asBool()) << DumpJson(r);
    EXPECT_FALSE(r["field"].asString().empty()) << DumpJson(r);
    EXPECT_NE(std::string::npos, r["error"].asString().find(r["field"].asString())) << DumpJson(r);
    EXPECT_EQ(0u, stage.QueueCount());
}

TEST_F(WeatherCommandHandlersTest, LoadPresetOnAFullQueueIsAnErrorReply)
{
    CoW::WeatherDebug::DirectoryPresetSource source(RepoAssetRoot().string());
    cmds->SetPresetSource(&source);
    for (uint32_t i = 0; i < 128; ++i) { ASSERT_TRUE(stage.QueueClearWindOverrides()); }
    const Json::Value r = cmds->LoadPreset(Args(R"({"name":"drought"})"));
    EXPECT_FALSE(r["success"].asBool()) << DumpJson(r);
    EXPECT_NE(std::string::npos, r["error"].asString().find("queue is full")) << DumpJson(r);
    EXPECT_EQ(128u, stage.QueueCount());
}

// ---- find and info ----------------------------------------------------------------------------------------------------

TEST_F(WeatherCommandHandlersTest, FindStormsAnswersFromTheCommittedWeather)
{
    Step(0);
    const Json::Value r = cmds->Find(Args(R"({"what":"storms"})"));
    EXPECT_TRUE(r["success"].asBool()) << DumpJson(r);
    EXPECT_TRUE(r.isMember("count")) << DumpJson(r);
    EXPECT_TRUE(r["storms"].isArray());
}

TEST_F(WeatherCommandHandlersTest, FindDroughtsFailsLoudlyUntilTheSeamsAreWired)
{
    Step(0);
    Json::Value r = cmds->Find(Args(R"({"what":"droughts","weeks":3})"));
    EXPECT_FALSE(r["success"].asBool());
    EXPECT_NE(std::string::npos, r["error"].asString().find("history")) << DumpJson(r);
    FakeHistory history;
    cmds->SetHistoryProvider(&history);
    r = cmds->Find(Args(R"({"what":"droughts","weeks":3})"));
    EXPECT_FALSE(r["success"].asBool());
    EXPECT_NE(std::string::npos, r["error"].asString().find("region")) << DumpJson(r);
    std::vector<Draoi::HexWorld::RegionId> regions(kCells, 1);
    cmds->SetRegionIds(regions.data());
    r = cmds->Find(Args(R"({"what":"droughts","weeks":3})"));
    EXPECT_TRUE(r["success"].asBool()) << DumpJson(r);
    EXPECT_TRUE(r["regions"].isArray()) << DumpJson(r);
    EXPECT_EQ(1u, r["regions"].size());
    EXPECT_EQ(kCells, r["regions"][0u]["cell_count"].asUInt());
}

TEST_F(WeatherCommandHandlersTest, FindRainShadowAnswersForACellAndRejectsAnUnknownOne)
{
    Step(0);
    const Json::Value r = cmds->Find(Args(R"({"what":"rain_shadow","cell":20})"));
    EXPECT_TRUE(r["success"].asBool()) << DumpJson(r);
    EXPECT_EQ(20u, r["cell"].asUInt());
    EXPECT_TRUE(r.isMember("windward_mean")) << DumpJson(r);
    ExpectRejected(cmds->Find(Args(R"({"what":"rain_shadow","cell":48})")), "cell");
}

TEST_F(WeatherCommandHandlersTest, FindAndInfoBadInputNameTheField)
{
    ExpectRejected(cmds->Find(Args(R"({})")), "what");
    ExpectRejected(cmds->Find(Args(R"({"what":"bogus"})")), "what");
    ExpectRejected(cmds->Find(Args(R"({"what":"droughts","weeks":0})")), "weeks");
    ExpectRejected(cmds->Find(Args(R"({"what":"droughts"})")), "weeks");
    ExpectRejected(cmds->Find(Args(R"({"what":"rain_shadow"})")), "cell");
    ExpectRejected(cmds->Info(Args(R"({})")), "what");
    ExpectRejected(cmds->Info(Args(R"({"what":"bogus"})")), "what");
}

TEST_F(WeatherCommandHandlersTest, QueriesBeforeAnyCommittedWeatherAreAnErrorNotACrash)
{
    CoW::Weather::WeatherStage bare;
    WeatherCommands bareCmds(bare);
    for (const char* a : { R"({"what":"storms"})", R"({"what":"droughts","weeks":2})", R"({"what":"rain_shadow","cell":0})" })
    {
        const Json::Value r = bareCmds.Find(Args(a));
        EXPECT_FALSE(r["success"].asBool()) << a << " " << DumpJson(r);
    }
    EXPECT_FALSE(bareCmds.Info(Args(R"({"what":"profile"})"))["success"].asBool());
    EXPECT_TRUE(bareCmds.Info(Args(R"({"what":"memory"})"))["success"].asBool());   // answers with zero cells
}

TEST_F(WeatherCommandHandlersTest, InfoProfileAndMemoryAnswer)
{
    Step(0);
    Json::Value r = cmds->Info(Args(R"({"what":"profile"})"));
    EXPECT_TRUE(r["success"].asBool()) << DumpJson(r);
    EXPECT_TRUE(r["passes"].isArray());
    EXPECT_GT(r["passes"].size(), 0u);
    ASSERT_TRUE(cmds->Wind(Args(R"({"action":"clear"})"))["success"].asBool());
    r = cmds->Info(Args(R"({"what":"memory"})"));
    EXPECT_TRUE(r["success"].asBool()) << DumpJson(r);
    EXPECT_EQ(kCells, r["cell_count"].asUInt());
    EXPECT_EQ(1u, r["queue_depth"].asUInt());
    EXPECT_FALSE(r["layers_registered"].asBool());
    cmds->SetLayersRegisteredSource([]() { return true; });
    EXPECT_TRUE(cmds->Info(Args(R"({"what":"memory"})"))["layers_registered"].asBool());
}

// ---- logging ----------------------------------------------------------------------------------------------------------

TEST_F(WeatherCommandHandlersTest, ARejectedCommandLogsAWarningAndRegistrationLogsInfo)
{
    ASSERT_TRUE(cmds->Register(host));
    EXPECT_EQ(0u, Log().Count(Dia::Observation::Log::LogLevel::kWarning, "force"));
    cmds->Force(Args(R"({"action":"storm","cell":999,"intensity":0.5,"weeks":3})"));
    EXPECT_EQ(1u, Log().Count(Dia::Observation::Log::LogLevel::kWarning, "force"));
    EXPECT_EQ(1u, Log().Count(Dia::Observation::Log::LogLevel::kInfo, "commands registered"));
}
}

// ---- Module wiring: register after the first world, Degraded on a refusal, unregister in DoStop --------------------------

namespace
{
class WeatherCommandsProbe : public CoW::WeatherModule
{
public:
    explicit WeatherCommandsProbe(const Dia::Core::StringCRC& id) : CoW::WeatherModule(id) {}
    Dia::ApplicationFlow::StartResult CallStart() { return DoStart(); }
    Dia::ApplicationFlow::StopResult CallStop() { return DoStop(); }
    void CallUpdate() { Dia::SimTime::SimTimeContext ctx{ Dia::Core::TimeAbsolute::Zero(), Dia::Core::TimeRelative::Zero(), 0, 1.0f, false }; DoUpdate(ctx); }
};

struct ModuleCommandsRig
{
    ModuleCommandsRig()
        : harness(WsTest::Config("weather", 7, true))
        , module(Dia::Core::StringCRC("WeatherModule"))
    {
        bus.Initialize();
        bus.RegisterType<CoW::WorldGenerationComplete, 4>();
        bus.RegisterType<CoW::WorldGenerationFailed, 4>();
        bus.RegisterType<CoW::WeatherUpdated, 4>();
        CoW::WeatherModule::TestHosts hosts;
        hosts.worldStep = &harness.module;
        hosts.bus = &bus;
        hosts.worldSource = &world;
        hosts.generationHold = &hold;
        hosts.commandHost = &host;
        module.UseTestHosts(hosts);
        module.GetStage().SetRegistry(&WT::TestRegistry());
        module.GetStage().SetParameters(WT::MakeTestParams());
        module.GetStage().SetSpinupWeeks(4);
        module.GetStage().SetLaunchMode(CoW::Weather::WeatherStage::LaunchMode::kSynchronous);
    }
    void Announce(uint32_t revision)
    {
        CoW::WorldGenerationComplete msg;
        msg.worldRevision = revision;
        ASSERT_TRUE(bus.Broadcast(msg));
        bus.Update();
        module.GetStage().Update();
    }
    WsTest::Harness harness;
    WeatherCommandsProbe module;
    Dia::MessageBus::Bus bus;
    FakeWorldSource world;
    FakeHold hold;
    CapturingHost host;
};
}

TEST(WeatherCommandHandlersModule, RegistersEightNamesAfterTheFirstWorldAndUnregistersInDoStop)
{
    ModuleCommandsRig rig;
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    EXPECT_EQ(0u, rig.host.live.size());   // before the first world
    EXPECT_FALSE(rig.module.CommandsRegistered());
    rig.Announce(5);
    EXPECT_EQ(9u, rig.host.live.size());
    EXPECT_TRUE(rig.module.CommandsRegistered());
    EXPECT_EQ(Dia::Observation::Health::HealthStatus::kOK, rig.module.GetStage().GetHealth().status);
    rig.Announce(6);   // a second world: still exactly eight
    EXPECT_EQ(9u, rig.host.live.size());
    rig.module.CallStop();
    EXPECT_EQ(0u, rig.host.live.size());
    EXPECT_FALSE(rig.module.CommandsRegistered());
}

TEST(WeatherCommandHandlersModule, ReEntryRegistersAgainWithoutDuplicates)
{
    ModuleCommandsRig rig;
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    rig.module.CallStop();
    EXPECT_EQ(0u, rig.host.live.size());
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    rig.Announce(6);
    EXPECT_EQ(9u, rig.host.live.size());
    rig.module.CallStop();
    EXPECT_EQ(0u, rig.host.live.size());
}

TEST(WeatherCommandHandlersModule, ARefusalAtAnyNthRegistrationLeavesNothingAndReportsDegradedNamingTheEntry)
{
    for (uint32_t n = 1; n <= 9; ++n)
    {
        ModuleCommandsRig rig;
        rig.host.failOnNth = n;
        ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
        Dia::DeferredStep::Testing::LogCapture log("WorldSim");
        rig.Announce(5);
        EXPECT_EQ(0u, rig.host.live.size()) << "refusal at " << n;
        EXPECT_FALSE(rig.module.CommandsRegistered());
        EXPECT_EQ(1u, log.Count(Dia::Observation::Log::LogLevel::kError, kExpectedNames[n - 1])) << n;
        const Dia::Observation::Health::Health h = rig.module.GetStage().GetHealth();
        EXPECT_EQ(Dia::Observation::Health::HealthStatus::kDegraded, h.status) << n;
        EXPECT_EQ(Dia::Core::StringCRC(kExpectedNames[n - 1]), h.reason) << n;
        rig.module.CallStop();
    }
}

TEST(WeatherCommandHandlersModule, AFailedRegistrationIsRetriedWithTheNextWorldAndClearsDegraded)
{
    ModuleCommandsRig rig;
    rig.host.failOnNth = 3;
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    EXPECT_EQ(Dia::Observation::Health::HealthStatus::kDegraded, rig.module.GetStage().GetHealth().status);
    rig.host.failOnNth = 0;
    rig.Announce(6);
    EXPECT_EQ(9u, rig.host.live.size());
    EXPECT_EQ(Dia::Observation::Health::HealthStatus::kOK, rig.module.GetStage().GetHealth().status);
    rig.module.CallStop();
}

TEST(WeatherCommandHandlersModule, WithNoHostNothingRegistersAndNothingBreaks)
{
    ModuleCommandsRig rig;
    CoW::WeatherModule::TestHosts hosts;
    hosts.worldStep = &rig.harness.module;
    hosts.bus = &rig.bus;
    hosts.worldSource = &rig.world;
    hosts.generationHold = &rig.hold;
    rig.module.UseTestHosts(hosts);   // no commandHost
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    rig.module.CallUpdate();
    EXPECT_FALSE(rig.module.CommandsRegistered());
    EXPECT_EQ(Dia::Observation::Health::HealthStatus::kOK, rig.module.GetStage().GetHealth().status);
    rig.module.CallStop();
}

TEST(WeatherCommandHandlersModule, TheModulesCommandsSeeTheRealStage)
{
    ModuleCommandsRig rig;
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    ASSERT_TRUE(rig.module.CommandsRegistered());
    const Json::Value r = rig.host.Call("cow.weather.info", ParseJson(R"({"what":"memory"})"));
    EXPECT_TRUE(r["success"].asBool()) << DumpJson(r);
    EXPECT_EQ(kCells, r["cell_count"].asUInt());
    EXPECT_FALSE(r["layers_registered"].asBool());   // no layer registry in this rig
    const Json::Value w = rig.host.Call("cow.weather.wind", ParseJson(R"({"action":"clear"})"));
    EXPECT_TRUE(w["success"].asBool()) << DumpJson(w);
    EXPECT_EQ(1u, rig.module.GetStage().QueueCount());
    rig.module.CallStop();
}
