// A4 weather-debug Task 22: the Weather debug domain and its card stats (DIA_DEBUG only, like the domain).
// Spec ACs: 24 (the card's strings come from the stats struct, not a cross-thread read; description <= 80 characters;
// accent is a DebugGroupAccents constant), 26 (half: the domain exists in DIA_DEBUG builds only; the Release compile
// check is a later plan row).
#include <gtest/gtest.h>

#include <Modules/Weather/WeatherModule.h>   // first: pulls WorldGenerationModule.h before windows.h
#include <Modules/Weather/WeatherMessages.h>
#include <Modules/WorldGen/WorldGenerationMessages.h>

#ifdef DIA_DEBUG

#include <cstring>
#include <memory>
#include <string>

#include <DiaApplicationFlow/Application.h>
#include <DiaApplicationFlow/Manifest/ApplicationManifestV3.h>
#include <DiaApplicationFlow/Module.h>
#include <DiaApplicationFlow/TypeRegistry.h>
#include <DiaDeferredStep/Testing/LogCapture.h>
#include <DiaMessageBus/Bus.h>
#include <DiaVisualDebugger/Domain/DebugGroupAccents.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>
#include <Modules/DomainStateBridgeModule.h>
#include <Modules/DomainStateRelayModule.h>
#include <Modules/WeatherDebug/WeatherDebugDomain.h>
#include <Shared/Weather/BiomeSeasonalBaseline.h>

#include "../WorldStep/WorldStepTestRig.h"
#include "WeatherTestWorld.h"

namespace
{
using Dia::Core::StringCRC;
using Dia::DeferredStep::Testing::LogCapture;
using Dia::VisualDebugger::IDebugDomain;
using CoW::WeatherDebug::WeatherDebugDomain;
using CoW::WeatherDebug::WeatherDebugStats;
using CoW::Weather::WeatherStage;
namespace WT = Draoi::HexWorld::Weather::Testing;

// ---- Module rig: the real WeatherModule over a hand-built 8 x 6 world (as TestWeatherLayers does) ----------------------

class FakeWorldSource : public CoW::Weather::IWeatherWorldSource
{
public:
    bool GetWorld(CoW::WorldStep::WorldView& view, Draoi::HexWorld::Weather::WeatherTerrain& terrain) override
    {
        WT::HexTerrainOptions o;
        o.waterColumns = 2;
        o.latitudeRamp = true;
        WeatherTestWorld::CopyTerrain(WT::MakeHexTerrain(8, 6, o), terrain);
        view.present = true;
        view.width = 8;
        view.height = 6;
        return true;
    }
};

struct FakeHold : public CoW::WorldStep::IGenerationHold
{
    void Hold() override {}
    void Release() override {}
};

class FakeBaseline : public CoW::Weather::IBiomeSeasonalBaseline
{
public:
    float GetBaseline(uint32_t, Draoi::HexWorld::Weather::Season) const override { return 0.5f; }
};

class DomainProbe : public CoW::WeatherModule
{
public:
    explicit DomainProbe(const StringCRC& id) : CoW::WeatherModule(id) {}
    Dia::ApplicationFlow::StartResult CallStart() { return DoStart(); }
    Dia::ApplicationFlow::StopResult CallStop() { return DoStop(); }
};

struct DomainRig
{
    DomainRig()
        : harness(WsTest::Config("weather", 7, true))
        , module(StringCRC("WeatherModule"))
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
        module.UseTestHosts(hosts);
        module.GetStage().SetRegistry(&WT::TestRegistry());
        module.GetStage().SetParameters(WT::MakeTestParams());
        module.GetStage().SetSpinupWeeks(4);
        module.GetStage().SetLaunchMode(WeatherStage::LaunchMode::kSynchronous);
    }
    ~DomainRig() { module.GetStage().SetBaselineProvider(nullptr); }

    void Announce(uint32_t revision)
    {
        CoW::WorldGenerationComplete msg;
        msg.worldRevision = revision;
        ASSERT_TRUE(bus.Broadcast(msg));
        bus.Update();
        module.GetStage().Update();
    }
    // One applied step: the stage's commit observer refreshes the card stats.
    void Step(uint64_t day)
    {
        module.GetStage().Capture(static_cast<Dia::DeferredStep::StepKey>(day));
        module.GetStage().Run(exec);
        module.GetStage().Commit();
    }
    Json::Value State()
    {
        Json::Value out;
        module.GetDebugDomain().GetJSONState(out);
        return out;
    }

    WsTest::Harness harness;
    DomainProbe module;
    Dia::MessageBus::Bus bus;
    FakeWorldSource world;
    FakeHold hold;
    Dia::ParallelExecutor::SerialExecutor exec;
};
}

// ---- Identity (AC 24) ------------------------------------------------------------------------------------------------

TEST(WeatherDebugDomainIdentity, DescriptionIsAtMostEightyCharactersAndAccentIsADebugGroupAccentsConstant)   // AC 24
{
    WeatherDebugDomain domain;
    ASSERT_NE(nullptr, domain.GetDescription());
    EXPECT_GT(std::strlen(domain.GetDescription()), 0u);
    EXPECT_LE(std::strlen(domain.GetDescription()), 80u);
    EXPECT_TRUE(domain.GetAccentColour() == Dia::VisualDebugger::DebugGroupAccents::kSpatial);
}

TEST(WeatherDebugDomainIdentity, IdNameGroupAndNoWorldDrawers)
{
    WeatherDebugDomain domain;
    EXPECT_EQ(StringCRC("Weather"), domain.GetDomainId());
    EXPECT_STREQ("Weather", domain.GetDisplayName());
    EXPECT_EQ(StringCRC("Systems"), domain.GetGroup());
    EXPECT_FALSE(domain.HasWorldDrawers());
}

TEST(WeatherDebugDomainIdentity, CreationLogsOneInfoAndNothingPerFrame)
{
    LogCapture log("WTH");
    WeatherDebugDomain domain;
    EXPECT_EQ(1u, log.Count(Dia::Observation::Log::LogLevel::kInfo, "weather debug domain created"));
    Json::Value out;
    for (int i = 0; i < 10; ++i) { domain.GetJSONState(out); }
    EXPECT_EQ(1u, log.Count(Dia::Observation::Log::LogLevel::kInfo, "weather debug domain"));
}

// ---- JSON renders from the stats copy only (AC 24) ------------------------------------------------------------------

TEST(WeatherDebugDomainJson, EveryCardFieldComesFromTheStatsStruct)   // AC 24
{
    WeatherDebugStats s;
    s.week = 30;
    s.season = 2;
    s.cellCount = 48;
    s.meanMoisture = 0.25;
    s.totalSnowPack = 12.5;
    s.rainingCells = 7;
    s.parameterSource = "file";
    s.baselineProvider = "A1";
    s.lastStepMs = 1.5;
    s.slackKnown = true;
    s.slackDays = 6.0;
    s.overlayEnabled = false;
    s.layersRegistered = true;
    s.commandsRegistered = true;
    s.degradedReason = "weather.snow_pack";
    WeatherDebugDomain domain;
    domain.SetStats(s);
    Json::Value out;
    domain.GetJSONState(out);

    ASSERT_TRUE(out["drawers"].isArray());
    ASSERT_EQ(1u, out["drawers"].size());
    EXPECT_EQ("Wind overlay", out["drawers"][0u]["name"].asString());
    EXPECT_FALSE(out["drawers"][0u]["enabled"].asBool());
    const Json::Value& st = out["stats"];
    EXPECT_EQ(30u, st["week"].asUInt());
    EXPECT_EQ(2u, st["season"].asUInt());
    EXPECT_EQ("Autumn", st["seasonName"].asString());
    EXPECT_EQ(48u, st["cellCount"].asUInt());
    EXPECT_DOUBLE_EQ(0.25, st["meanMoisture"].asDouble());
    EXPECT_DOUBLE_EQ(12.5, st["totalSnowPack"].asDouble());
    EXPECT_EQ(7u, st["rainingCells"].asUInt());
    EXPECT_EQ("file", st["parameterSource"].asString());
    EXPECT_EQ("A1", st["baselineProvider"].asString());
    EXPECT_DOUBLE_EQ(1.5, st["lastStepMs"].asDouble());
    EXPECT_DOUBLE_EQ(6.0, st["slackDays"].asDouble());
    EXPECT_EQ("6 days", st["slackText"].asString());
    EXPECT_FALSE(st["overlayEnabled"].asBool());
    EXPECT_TRUE(st["layersRegistered"].asBool());
    EXPECT_TRUE(st["commandsRegistered"].asBool());
    EXPECT_TRUE(st["degraded"].asBool());
    EXPECT_EQ("weather.snow_pack", st["degradedReason"].asString());
}

TEST(WeatherDebugDomainJson, SlackReadsNotAvailableWithoutAProvider)
{
    WeatherDebugDomain domain;   // default stats: no slack known
    Json::Value out;
    domain.GetJSONState(out);
    EXPECT_TRUE(out["stats"]["slackDays"].isNull());
    EXPECT_EQ("n/a", out["stats"]["slackText"].asString());
    EXPECT_FALSE(out["stats"]["degraded"].asBool());
    EXPECT_EQ("", out["stats"]["degradedReason"].asString());
}

// ---- Commands ----------------------------------------------------------------------------------------------------------

TEST(WeatherDebugDomainCommands, ToggleAndSetFlipTheOverlayAndCallTheHandler)
{
    WeatherDebugDomain domain;
    int calls = 0;
    bool last = true;
    domain.SetOverlayHandler([&](bool enabled) { ++calls; last = enabled; });
    EXPECT_TRUE(domain.Stats().overlayEnabled);   // default on

    domain.OnCommand(StringCRC("toggle_wind_overlay"), Json::Value(Json::nullValue));
    EXPECT_FALSE(domain.Stats().overlayEnabled);
    EXPECT_FALSE(last);
    domain.OnCommand(StringCRC("toggle_wind_overlay"), Json::Value(Json::nullValue));
    EXPECT_TRUE(domain.Stats().overlayEnabled);

    Json::Value args(Json::objectValue);
    args["enabled"] = false;
    domain.OnCommand(StringCRC("set_wind_overlay"), args);
    EXPECT_FALSE(domain.Stats().overlayEnabled);
    args["enabled"] = false;   // setting the same value is idempotent
    domain.OnCommand(StringCRC("set_wind_overlay"), args);
    EXPECT_FALSE(domain.Stats().overlayEnabled);

    Json::Value drawer(Json::objectValue);
    drawer["drawer"] = "Wind overlay";
    domain.OnCommand(StringCRC("toggle"), drawer);   // the IDebugDomain-required alias
    EXPECT_TRUE(domain.Stats().overlayEnabled);
    EXPECT_EQ(5, calls);
    Json::Value out;
    domain.GetJSONState(out);
    EXPECT_TRUE(out["drawers"][0u]["enabled"].asBool());
}

TEST(WeatherDebugDomainCommands, BadArgsAndUnknownCommandsAreIgnoredWithAWarning)
{
    WeatherDebugDomain domain;
    LogCapture log("WTH");
    Json::Value bad(Json::objectValue);
    bad["enabled"] = "yes";
    domain.OnCommand(StringCRC("set_wind_overlay"), bad);
    domain.OnCommand(StringCRC("set_wind_overlay"), Json::Value(Json::nullValue));
    Json::Value wrongDrawer(Json::objectValue);
    wrongDrawer["drawer"] = "Tiles";
    domain.OnCommand(StringCRC("toggle"), wrongDrawer);
    domain.OnCommand(StringCRC("no_such_command"), Json::Value(Json::nullValue));
    EXPECT_TRUE(domain.Stats().overlayEnabled);   // nothing changed
    EXPECT_EQ(4u, log.Warnings());
}

// ---- The module keeps the stats fresh, once per applied commit ------------------------------------------------------

TEST(WeatherDebugDomainModule, ASteppedStageShowsTheCommittedValuesInTheJson)
{
    DomainRig rig;
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    rig.Step(0);

    const CoW::Weather::WeatherStage& stage = rig.module.GetStage();
    const Draoi::HexWorld::Weather::WeatherSimulation* sim = stage.CommittedSim();
    ASSERT_NE(nullptr, sim);
    const Json::Value out = rig.State();
    const Json::Value& st = out["stats"];
    EXPECT_EQ(stage.GetSnapshot().week, st["week"].asUInt64());
    EXPECT_EQ((stage.GetSnapshot().week / 13u) % 4u, st["season"].asUInt64());
    EXPECT_EQ(48u, st["cellCount"].asUInt());
    EXPECT_DOUBLE_EQ(sim->GetGridTotals().meanMoisture, st["meanMoisture"].asDouble());
    EXPECT_DOUBLE_EQ(sim->GetGridTotals().totalSnowPack, st["totalSnowPack"].asDouble());
    EXPECT_EQ(sim->GetGridTotals().rainingCellCount, st["rainingCells"].asUInt());
    EXPECT_DOUBLE_EQ(static_cast<double>(sim->GetLastProfile().totalCpuMicros) / 1000.0, st["lastStepMs"].asDouble());
    EXPECT_GE(st["lastStepMs"].asDouble(), 0.0);
    EXPECT_EQ("fallback", st["parameterSource"].asString());   // the stage was handed a struct, no sidecar
    EXPECT_EQ("table", st["baselineProvider"].asString());
    EXPECT_FALSE(st["layersRegistered"].asBool());
    EXPECT_FALSE(st["commandsRegistered"].asBool());
    EXPECT_TRUE(st["overlayEnabled"].asBool());
    // The stage itself reports Degraded while it runs on the baseline table instead of an A1 provider.
    EXPECT_TRUE(st["degraded"].asBool());
    EXPECT_EQ("fallback_baseline", st["degradedReason"].asString());

    const uint64_t firstWeek = st["week"].asUInt64();
    rig.Step(7);   // the next applied commit refreshes the copy
    EXPECT_GT(rig.State()["stats"]["week"].asUInt64(), firstWeek);
    rig.module.CallStop();
}

TEST(WeatherDebugDomainModule, TheJsonIsStaleUntilTheNextRefreshAndNeverReadsTheStage)   // AC 24
{
    DomainRig rig;
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    rig.Step(0);
    EXPECT_EQ("table", rig.State()["stats"]["baselineProvider"].asString());

    FakeBaseline baseline;
    rig.module.GetStage().SetBaselineProvider(&baseline);   // the stage changes after the refresh
    EXPECT_TRUE(rig.module.GetStage().HasBaselineProvider());
    EXPECT_EQ("table", rig.State()["stats"]["baselineProvider"].asString());   // still the old value: no direct read

    rig.module.RefreshDebugStats();
    EXPECT_EQ("A1", rig.State()["stats"]["baselineProvider"].asString());
    rig.module.GetStage().SetBaselineProvider(nullptr);
    rig.module.CallStop();
}

TEST(WeatherDebugDomainModule, SlackIsReadFromTheCoordinatorAndNotAvailableWithoutOne)
{
    {
        DomainRig rig;   // never started: no coordinator
        EXPECT_EQ("n/a", rig.State()["stats"]["slackText"].asString());
        EXPECT_TRUE(rig.State()["stats"]["slackDays"].isNull());
    }
    {
        DomainRig rig;
        ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
        const Json::Value out = rig.State();   // DoStart wires WorldStepModule::LastSlackDays
        EXPECT_FALSE(out["stats"]["slackDays"].isNull());
        EXPECT_DOUBLE_EQ(rig.harness.module.LastSlackDays(), out["stats"]["slackDays"].asDouble());
        rig.module.CallStop();
        EXPECT_EQ("n/a", rig.State()["stats"]["slackText"].asString());   // the default provider goes with the coordinator
    }
    {
        DomainRig rig;
        rig.module.SetSlackProvider([]() { return 3.5; });   // an explicit provider is kept by DoStart
        ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
        EXPECT_DOUBLE_EQ(3.5, rig.State()["stats"]["slackDays"].asDouble());
        rig.module.CallStop();
    }
}

TEST(WeatherDebugDomainModule, TheOverlayToggleCommandReachesTheOverlay)
{
    DomainRig rig;
    EXPECT_TRUE(rig.module.GetWindOverlay().IsEnabled());
    rig.module.GetDebugDomain().OnCommand(StringCRC("toggle_wind_overlay"), Json::Value(Json::nullValue));
    EXPECT_FALSE(rig.module.GetWindOverlay().IsEnabled());
    EXPECT_FALSE(rig.module.GetDebugDomain().Stats().overlayEnabled);
    rig.module.RefreshDebugStats();   // a refresh keeps the overlay's state
    EXPECT_FALSE(rig.State()["stats"]["overlayEnabled"].asBool());
    Json::Value args(Json::objectValue);
    args["enabled"] = true;
    rig.module.GetDebugDomain().OnCommand(StringCRC("set_wind_overlay"), args);
    EXPECT_TRUE(rig.module.GetWindOverlay().IsEnabled());
}

// ---- Through DomainStateRelayModule: a stats publish on SimPU reaches a Main-side reader from the snapshot only ----------

namespace
{
using namespace Dia::ApplicationFlow;
using Cluiche::AppFlow::DomainStateBridgeModule;
using Cluiche::AppFlow::DomainStateRelayModule;

DomainStateRelayModule* gRelay = nullptr;
DomainStateBridgeModule* gBridge = nullptr;
Module* MakeRelay(const StringCRC& id) { gRelay = new DomainStateRelayModule(id); return gRelay; }
Module* MakeBridge(const StringCRC& id) { gBridge = new DomainStateBridgeModule(id); return gBridge; }

ModuleDeclaration Mod(const StringCRC& typeId, const char* instance)
{
    ModuleDeclaration m;
    m.instanceId = StringCRC(instance);
    m.typeId = typeId;
    m.startTimeoutMs = 10000.0f;
    m.stopTimeoutMs = 5000.0f;
    m.stages.Add(StringCRC("Boot"));
    return m;
}

void AddStream(ApplicationManifestV3& m, const char* id, const char* kind, const char* from, const char* to, unsigned capacity = 0)
{
    StreamDeclaration s;
    s.id = StringCRC(id);
    s.kind = StringCRC(kind);
    s.fromPU = StringCRC(from);
    s.toPU = StringCRC(to);
    s.capacity = capacity;
    m.streams.Add(s);
}

void Bind(ModuleDeclaration& m, const char* id, const char* role)
{
    ChannelBinding b;
    b.id = StringCRC(id);
    b.role = StringCRC(role);
    m.channels.Add(b);
}

struct RelayHarness
{
    static constexpr float kDt = 0.0334f;   // just over one 30 Hz sim step: one sim tick per Update
    TypeRegistry reg;
    ApplicationManifestV3 manifest;
    std::unique_ptr<Application> app;

    RelayHarness()
    {
        gRelay = nullptr; gBridge = nullptr;
        reg.Register(DomainStateRelayModule::kTypeId, MakeRelay);
        reg.Register(DomainStateBridgeModule::kTypeId, MakeBridge);

        manifest.version = 3;
        StageDeclaration boot;
        boot.name = StringCRC("Boot");
        manifest.stages.Add(boot);
        manifest.initialStage = StringCRC("Boot");

        ModuleDeclaration bridge = Mod(DomainStateBridgeModule::kTypeId, "bridge");
        ModuleDeclaration relay = Mod(DomainStateRelayModule::kTypeId, "relay");
        for (uint32_t i = 0; i < DomainStateBridgeModule::kSlotCount; ++i)
        {
            AddStream(manifest, DomainStateBridgeModule::kSnapshotStreamIds[i], "FrameStream", "SimPU", "MainPU");
            AddStream(manifest, DomainStateBridgeModule::kDemandStreamIds[i], "EventStream", "MainPU", "SimPU", 8);
            AddStream(manifest, DomainStateBridgeModule::kChannelStreamIds[i], "ServiceStream", "MainPU", "SimPU");
            Bind(bridge, DomainStateBridgeModule::kSnapshotStreamIds[i], "reads");
            Bind(bridge, DomainStateBridgeModule::kDemandStreamIds[i], "writes");
            Bind(bridge, DomainStateBridgeModule::kChannelStreamIds[i], "provides");
            Bind(relay, DomainStateBridgeModule::kSnapshotStreamIds[i], "writes");
            Bind(relay, DomainStateBridgeModule::kDemandStreamIds[i], "reads");
            Bind(relay, DomainStateBridgeModule::kChannelStreamIds[i], "consumes");
        }

        ProcessingUnitDeclaration mainPu;
        mainPu.instanceId = StringCRC("MainPU");
        mainPu.frequencyHz = 30.0f;
        mainPu.dedicatedThread = false;
        mainPu.modules.Add(bridge);
        manifest.processingUnits.Add(mainPu);

        ProcessingUnitDeclaration simPu;
        simPu.instanceId = StringCRC("SimPU");
        simPu.frequencyHz = 30.0f;
        simPu.dedicatedThread = false;
        simPu.modules.Add(relay);
        manifest.processingUnits.Add(simPu);

        app.reset(new Application(manifest, reg));
    }

    bool Start()
    {
        if (!app->Start()) return false;
        for (int i = 0; i < 20; ++i) app->Update(kDt);
        return gRelay && gBridge;
    }
    void Pump(int n) { for (int i = 0; i < n; ++i) app->Update(kDt); }
    ~RelayHarness()
    {
        if (!app) return;
        app->RequestShutdown();
        for (int guard = 0; guard < 1000 && app->Update(kDt); ++guard) {}
        app.reset();
    }
};

// Polls the Main-side adapter until a snapshot with the card's stats arrives.
bool FetchState(RelayHarness& h, IDebugDomain& adapter, Json::Value& out)
{
    for (int i = 0; i < 60; ++i)
    {
        Json::Value s;
        adapter.GetJSONState(s);
        if (s.isMember("stats") && s["stats"].isMember("week")) { out = s; return true; }   // not the pending placeholder
        h.Pump(1);
    }
    return false;
}
}

TEST(WeatherDebugDomainRelay, AStatsPublishOnSimReachesTheMainReaderFromTheSnapshotAndCommandsForward)   // AC 24
{
    RelayHarness h;
    ASSERT_TRUE(h.Start());
    WeatherDebugDomain domain;
    WeatherDebugStats s;
    s.week = 9;
    s.cellCount = 48;
    s.rainingCells = 3;
    s.parameterSource = "file";
    domain.SetStats(s);
    bool overlayState = true;
    domain.SetOverlayHandler([&](bool enabled) { overlayState = enabled; });

    IDebugDomain* adapter = gRelay->Attach(domain);   // what the host stage does; it registers the adapter, not the domain
    ASSERT_NE(nullptr, adapter);
    EXPECT_EQ(StringCRC("Weather"), adapter->GetDomainId());
    EXPECT_LE(std::strlen(adapter->GetDescription()), 80u);

    Json::Value state;
    ASSERT_TRUE(FetchState(h, *adapter, state));
    EXPECT_EQ(9u, state["stats"]["week"].asUInt());
    EXPECT_EQ(3u, state["stats"]["rainingCells"].asUInt());
    EXPECT_EQ("file", state["stats"]["parameterSource"].asString());

    // The Sim-side copy changes; the Main-side reader sees it only after the next publish (a snapshot, not a shared read).
    s.week = 10;
    domain.SetStats(s);
    Json::Value before;
    adapter->GetJSONState(before);
    EXPECT_EQ(9u, before["stats"]["week"].asUInt());
    bool arrived = false;
    for (int i = 0; i < 60 && !arrived; ++i)
    {
        h.Pump(1);
        Json::Value now;
        adapter->GetJSONState(now);
        arrived = now.isMember("stats") && now["stats"]["week"].asUInt() == 10u;
    }
    EXPECT_TRUE(arrived);

    // A command posted on the Main-side adapter runs on the Sim side, where the domain's handler flips the overlay.
    adapter->OnCommand(StringCRC("toggle_wind_overlay"), Json::Value(Json::nullValue));
    for (int i = 0; i < 20 && overlayState; ++i) { h.Pump(1); }
    EXPECT_FALSE(overlayState);
    EXPECT_FALSE(domain.Stats().overlayEnabled);

    gRelay->Detach(domain);
    EXPECT_FALSE(gRelay->IsAttached(domain));
}

#endif // DIA_DEBUG
