// Sim-hosted GameSpeed commands (cow.gamespeed.set_speed / cow.gamespeed.step): registration through the SimCommandSet kit,
// argument validation that returns errors naming the field, and the paused-only step rule. The module runs inside a real
// Application (MessageBusHostModule + GameSpeedControllerModule on a 30 Hz SimPU); a capturing host stands in for the
// SimQueryHostModule so handlers can be invoked directly.
#include <gtest/gtest.h>
#include <DiaApplicationFlow/Application.h>
#include <DiaApplicationFlow/TypeRegistry.h>
#include <DiaApplicationFlow/ProcessingUnit.h>
#include <DiaApplicationFlow/Manifest/ApplicationManifestV3.h>
#include <Game/GameSpeed/GameSpeedControllerModule.h>
#include <Modules/MessageBusHostModule.h>
#include <Shared/Debug/SimCommandSet.h>

#include <map>
#include <memory>
#include <string>

using namespace Dia::ApplicationFlow;
using namespace Dia::Core;
using namespace CoW;

namespace {

Cluiche::AppFlow::MessageBusHostModule* g_bus  = nullptr;
GameSpeedControllerModule*              g_game = nullptr;

Module* CreateBus(const StringCRC& id)  { g_bus  = new Cluiche::AppFlow::MessageBusHostModule(id); return g_bus; }
Module* CreateGame(const StringCRC& id) { g_game = new GameSpeedControllerModule(id); return g_game; }

constexpr float kDt = 1.0f / 30.0f;

struct CapturedEntry
{
    Debug::EntryKind kind = Debug::EntryKind::kCommand;
    std::string description;
    std::string category;
    std::string owner;
    Debug::ISimCommandHost::Handler handler;
};

// Records registrations with their help and handler; attempt number failOnNth (1-based) fails.
struct CaptureHost : public Debug::ISimCommandHost
{
    bool RegisterQuery(const StringCRC& name, const Dia::DebugServer::SimHelpInfo& help, Handler handler) override
    {
        return Record(name, Debug::EntryKind::kQuery, help, handler);
    }
    bool RegisterCommand(const StringCRC& name, const Dia::DebugServer::SimHelpInfo& help, Handler handler) override
    {
        return Record(name, Debug::EntryKind::kCommand, help, handler);
    }
    bool Unregister(const StringCRC& name, Debug::EntryKind) override
    {
        return entries.erase(name.AsChar()) > 0;
    }

    Json::Value Call(const char* name, const Json::Value& args)
    {
        auto it = entries.find(name);
        if (it == entries.end()) { return Json::Value(); }
        return it->second.handler(args);
    }

    uint32_t failOnNth = 0;
    uint32_t attempts = 0;
    std::map<std::string, CapturedEntry> entries;

private:
    bool Record(const StringCRC& name, Debug::EntryKind kind, const Dia::DebugServer::SimHelpInfo& help, Handler handler)
    {
        ++attempts;
        if (attempts == failOnNth) { return false; }
        CapturedEntry e;
        e.kind = kind;
        e.description = help.meta.description ? help.meta.description : "";
        e.category = help.meta.category ? help.meta.category : "";
        e.owner = help.meta.owner ? help.meta.owner : "";
        e.handler = handler;
        entries[name.AsChar()] = e;
        return true;
    }
};

struct Fixture
{
    TypeRegistry reg;
    ApplicationManifestV3 manifest;
    CaptureHost host;   // outlives the app: the module's command set unregisters on destruction
    std::unique_ptr<Application> app;
    Cluiche::AppFlow::MessageBusHostModule* bus = nullptr;
    GameSpeedControllerModule* game = nullptr;

    Fixture()
    {
        reg.Register(StringCRC("MessageBusHostModule"), &CreateBus);
        reg.Register(StringCRC("GameSpeedControllerModule"), &CreateGame);

        manifest.version = 3;
        StageDeclaration run; run.name = StringCRC("Run");
        manifest.stages.Add(run);
        manifest.initialStage = StringCRC("Run");

        ProcessingUnitDeclaration pu;
        pu.instanceId = StringCRC("SimPU");
        pu.frequencyHz = 30.0f;
        pu.dedicatedThread = false;

        ModuleDeclaration busDecl;
        busDecl.instanceId = StringCRC("MessageBusHostModule");
        busDecl.typeId = StringCRC("MessageBusHostModule");
        busDecl.stages.Add(StringCRC("all"));
        pu.modules.Add(busDecl);

        ModuleDeclaration gameDecl;
        gameDecl.instanceId = StringCRC("GameSpeedControllerModule");
        gameDecl.typeId = StringCRC("GameSpeedControllerModule");
        gameDecl.stages.Add(StringCRC("all"));
        gameDecl.dependencies.Add(StringCRC("MessageBusHostModule"));
        pu.modules.Add(gameDecl);

        manifest.processingUnits.Add(pu);
    }

    bool Boot()
    {
        g_bus = nullptr;
        g_game = nullptr;
        app = std::make_unique<Application>(manifest, reg);
        if (!app->Start()) { return false; }
        bus = g_bus;
        game = g_game;
        if (!bus || !game) { return false; }
        for (int i = 0; i < 20; ++i)
        {
            app->Update(kDt);
            if (game->GetState() == ModuleState::kActive) { return true; }
        }
        return false;
    }

    void Pump(int frames) { for (int i = 0; i < frames; ++i) { app->Update(kDt); } }

    Json::Value Call(const char* name, const Json::Value& args) { return host.Call(name, args); }
    static Json::Value Obj(const char* key, const Json::Value& v) { Json::Value o(Json::objectValue); o[key] = v; return o; }
    SpeedTier Tier() const { return game->GetController().GetState().speedTier; }
    uint64_t Day() const { return game->GetController().GetState().dayCounter; }
};

bool ErrorNames(const Json::Value& r, const char* field)
{
    return r.isObject() && !r.get("success", true).asBool() &&
           r.get("error", "").asString().find(field) != std::string::npos;
}

} // namespace

TEST(GameSpeedSimCommands, RegistersBothCommandsWithHelpAndCategory)
{
    Fixture f;
    ASSERT_TRUE(f.Boot());
    ASSERT_TRUE(f.game->RegisterCommandsOn(f.host));
    EXPECT_TRUE(f.game->CommandsRegistered());
    EXPECT_EQ(f.host.entries.size(), 2u);

    const char* names[] = { GameSpeedControllerModule::kSetSpeedCommandName, GameSpeedControllerModule::kStepCommandName };
    for (const char* name : names)
    {
        auto it = f.host.entries.find(name);
        ASSERT_NE(it, f.host.entries.end()) << name;
        EXPECT_EQ(it->second.kind, Debug::EntryKind::kCommand) << name;
        EXPECT_FALSE(it->second.description.empty()) << name;
        EXPECT_EQ(it->second.category, "gamespeed") << name;
        EXPECT_FALSE(it->second.owner.empty()) << name;
    }
    EXPECT_STREQ(GameSpeedControllerModule::kSetSpeedCommandName, "cow.gamespeed.set_speed");
    EXPECT_STREQ(GameSpeedControllerModule::kStepCommandName, "cow.gamespeed.step");
}

TEST(GameSpeedSimCommands, SetSpeedValidTierChangesSpeed)
{
    Fixture f;
    ASSERT_TRUE(f.Boot());
    ASSERT_TRUE(f.game->RegisterCommandsOn(f.host));
    for (int tier = 1; tier <= 4; ++tier)
    {
        const Json::Value r = f.Call(GameSpeedControllerModule::kSetSpeedCommandName, Fixture::Obj("tier", tier));
        ASSERT_TRUE(r.isObject());
        EXPECT_TRUE(r["success"].asBool()) << tier;
        EXPECT_TRUE(r["accepted"].asBool()) << tier;
        f.Pump(3);
        EXPECT_EQ(static_cast<int>(f.Tier()), tier);
    }
    const Json::Value pause = f.Call(GameSpeedControllerModule::kSetSpeedCommandName, Fixture::Obj("tier", 0));
    EXPECT_TRUE(pause["success"].asBool());
    f.Pump(3);
    EXPECT_EQ(f.Tier(), SpeedTier::Paused);
}

TEST(GameSpeedSimCommands, SetSpeedInvalidTierReturnsErrorNamingTier)
{
    Fixture f;
    ASSERT_TRUE(f.Boot());
    ASSERT_TRUE(f.game->RegisterCommandsOn(f.host));
    const char* name = GameSpeedControllerModule::kSetSpeedCommandName;

    EXPECT_TRUE(ErrorNames(f.Call(name, Json::Value(Json::objectValue)), "tier"));          // missing
    EXPECT_TRUE(ErrorNames(f.Call(name, Fixture::Obj("tier", 5)), "tier"));                 // above range
    EXPECT_TRUE(ErrorNames(f.Call(name, Fixture::Obj("tier", -1)), "tier"));                // below range
    EXPECT_TRUE(ErrorNames(f.Call(name, Fixture::Obj("tier", "fast")), "tier"));            // not numeric
    EXPECT_TRUE(ErrorNames(f.Call(name, Json::Value(Json::nullValue)), "tier"));            // no args object
    f.Pump(3);
    EXPECT_EQ(f.Tier(), SpeedTier::Paused) << "a rejected request must not change the speed";
}

TEST(GameSpeedSimCommands, StepWhilePausedAdvancesRequestedDays)
{
    Fixture f;
    ASSERT_TRUE(f.Boot());
    ASSERT_TRUE(f.game->RegisterCommandsOn(f.host));
    const uint64_t before = f.Day();

    Json::Value r = f.Call(GameSpeedControllerModule::kStepCommandName, Fixture::Obj("days", 3));
    ASSERT_TRUE(r.isObject());
    EXPECT_TRUE(r["success"].asBool());
    EXPECT_TRUE(r["accepted"].asBool());
    f.Pump(40);
    EXPECT_EQ(f.Day(), before + 3);

    // days defaults to 1.
    r = f.Call(GameSpeedControllerModule::kStepCommandName, Json::Value(Json::objectValue));
    EXPECT_TRUE(r["success"].asBool());
    f.Pump(20);
    EXPECT_EQ(f.Day(), before + 4);
}

TEST(GameSpeedSimCommands, StepInvalidDaysReturnsErrorNamingDays)
{
    Fixture f;
    ASSERT_TRUE(f.Boot());
    ASSERT_TRUE(f.game->RegisterCommandsOn(f.host));
    const char* name = GameSpeedControllerModule::kStepCommandName;
    const uint64_t before = f.Day();

    EXPECT_TRUE(ErrorNames(f.Call(name, Fixture::Obj("days", 0)), "days"));
    EXPECT_TRUE(ErrorNames(f.Call(name, Fixture::Obj("days", -2)), "days"));
    EXPECT_TRUE(ErrorNames(f.Call(name, Fixture::Obj("days", 100001)), "days"));
    EXPECT_TRUE(ErrorNames(f.Call(name, Fixture::Obj("days", "seven")), "days"));
    f.Pump(20);
    EXPECT_EQ(f.Day(), before) << "a rejected step must not advance the clock";

    EXPECT_TRUE(f.Call(name, Fixture::Obj("days", 100000))["success"].asBool()) << "upper bound is inclusive";
}

TEST(GameSpeedSimCommands, StepWhileRunningIsRejectedWithReason)
{
    Fixture f;
    ASSERT_TRUE(f.Boot());
    ASSERT_TRUE(f.game->RegisterCommandsOn(f.host));
    ASSERT_TRUE(f.Call(GameSpeedControllerModule::kSetSpeedCommandName, Fixture::Obj("tier", 1))["success"].asBool());
    f.Pump(3);
    ASSERT_EQ(f.Tier(), SpeedTier::Slow);

    const Json::Value r = f.Call(GameSpeedControllerModule::kStepCommandName, Fixture::Obj("days", 2));
    ASSERT_TRUE(r.isObject());
    EXPECT_FALSE(r["success"].asBool());
    EXPECT_FALSE(r["accepted"].asBool());
    EXPECT_FALSE(r["reason"].asString().empty());
    EXPECT_EQ(r["error"].asString(), r["reason"].asString()) << "the sink surfaces 'error'";
}

TEST(GameSpeedSimCommands, UnregisterCommandsRemovesBoth)
{
    Fixture f;
    ASSERT_TRUE(f.Boot());
    ASSERT_TRUE(f.game->RegisterCommandsOn(f.host));
    f.game->UnregisterCommands();
    EXPECT_FALSE(f.game->CommandsRegistered());
    EXPECT_TRUE(f.host.entries.empty());
}

TEST(GameSpeedSimCommands, StopUnregistersCommands)
{
    Fixture f;
    ASSERT_TRUE(f.Boot());
    ASSERT_TRUE(f.game->RegisterCommandsOn(f.host));
    f.app->RequestShutdown();
    for (int i = 0; i < 50 && f.app->Update(kDt); ++i) {}
    EXPECT_TRUE(f.host.entries.empty());
}

TEST(GameSpeedSimCommands, RegistrationFailureLeavesNoneRegistered)
{
    Fixture f;
    ASSERT_TRUE(f.Boot());
    f.host.failOnNth = 2;
    EXPECT_FALSE(f.game->RegisterCommandsOn(f.host));
    EXPECT_FALSE(f.game->CommandsRegistered());
    EXPECT_TRUE(f.host.entries.empty());
}
