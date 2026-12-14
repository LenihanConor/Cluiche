// A4 weather-debug Task 22: the Weather debug domain and its card stats (DIA_DEBUG only, like the domain).
// Spec ACs: 24 (the card's strings come from the stats struct, not a cross-thread read; description <= 80 characters;
// accent is a DebugGroupAccents constant), 26 (half: the domain exists in DIA_DEBUG builds only; the Release compile
// check is a later plan row).
#include <gtest/gtest.h>

#include <World/Weather/WeatherModule.h>   // first: pulls WorldGenerationModule.h before windows.h
#include <World/Weather/WeatherMessages.h>
#include <World/WorldGen/WorldGenerationMessages.h>

#ifdef DIA_DEBUG

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>

#include <DiaApplicationFlow/Application.h>
#include <DiaApplicationFlow/Manifest/ApplicationManifestV3.h>
#include <DiaApplicationFlow/Module.h>
#include <DiaApplicationFlow/TypeRegistry.h>
#include <DiaDeferredStep/Testing/LogCapture.h>
#include <DiaMessageBus/Bus.h>
#include <DiaVisualDebugger/Domain/DebugGroupAccents.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldWeather/Testing/InfluenceTestHelpers.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>
#include <Modules/DomainStateBridgeModule.h>
#include <Modules/DomainStateRelayModule.h>
#include <World/Weather/Debug/WeatherDebugDomain.h>
#include <World/Weather/Debug/WeatherLayerRegistration.h>
#include <World/Weather/BiomeSeasonalBaseline.h>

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

// ---- Card redesign (weather-debug.md "Card redesign amendment (2026-12-11)", mockup mockups/weather-card-v1.html) ------

namespace
{
// The mockup's "normal running" card: coast_range, week 4, no storm.
WeatherDebugStats CardStats()
{
    WeatherDebugStats s;
    s.week = 4;
    s.season = 0;
    s.cellCount = 2772;
    s.meanMoisture = 0.488;
    s.totalSnowPack = 32.406;
    s.rainingCells = 458;
    s.parameterSource = "file";
    s.baselineProvider = "table";
    s.lastStepMs = 7.263;
    s.slackKnown = true;
    s.slackDays = 0.0;
    s.commandsRegistered = true;
    s.worldBundle = "coast_range";
    s.degradedReason = "fallback_baseline";
    s.committed = true;
    s.hasPrevious = true;
    s.prevMeanMoisture = 0.508;
    s.prevTotalSnowPack = 38.5;
    s.prevRainingCells = 427;
    s.stepHistoryMs = { 6.9, 7.1, 7.263 };
    s.stepBudgetMs = 25.0;
    s.layerCount = 10;
    s.commandCount = 9;
    return s;
}

Json::Value Card(const WeatherDebugStats& s)
{
    WeatherDebugDomain domain;
    domain.SetStats(s);
    Json::Value out;
    domain.GetJSONState(out);
    return out;
}

const Json::Value* Section(const Json::Value& card, const char* title)
{
    for (const Json::Value& sec : card["sections"]) { if (sec["title"].asString() == title) return &sec; }
    return nullptr;
}

const Json::Value* Row(const Json::Value& card, const char* section, const char* label)
{
    const Json::Value* sec = Section(card, section);
    if (sec == nullptr) return nullptr;
    for (const Json::Value& row : (*sec)["rows"]) { if (row["label"].asString() == label) return &row; }
    return nullptr;
}

// "tone:text|tone:text" for the status chips, in order.
std::string Chips(const Json::Value& card)
{
    std::string out;
    for (const Json::Value& c : card["status"]["chips"])
    {
        if (!out.empty()) out += "|";
        out += c["tone"].asString() + ":" + c["text"].asString();
    }
    return out;
}
}

TEST(WeatherDebugCard, SectionsComeInTheMockupOrderAndTheFooterNamesTheSetup)
{
    const Json::Value card = Card(CardStats());
    ASSERT_TRUE(card["sections"].isArray());
    ASSERT_EQ(3u, card["sections"].size());
    EXPECT_EQ("Now", card["sections"][0u]["title"].asString());
    EXPECT_EQ("vs last week", card["sections"][0u]["aside"].asString());
    EXPECT_EQ("Storms & influences", card["sections"][1u]["title"].asString());
    EXPECT_EQ("Step", card["sections"][2u]["title"].asString());
    EXPECT_EQ("last 16", card["sections"][2u]["aside"].asString());

    ASSERT_TRUE(card["footer"].isArray());
    ASSERT_EQ(4u, card["footer"].size());
    EXPECT_EQ("world", card["footer"][0u]["label"].asString());
    EXPECT_EQ("coast_range", card["footer"][0u]["value"].asString());
    EXPECT_EQ("params", card["footer"][1u]["label"].asString());
    EXPECT_EQ("file", card["footer"][1u]["value"].asString());
    EXPECT_EQ("layers", card["footer"][2u]["label"].asString());
    EXPECT_EQ("10", card["footer"][2u]["value"].asString());
    EXPECT_EQ("cmds", card["footer"][3u]["label"].asString());
    EXPECT_EQ("9", card["footer"][3u]["value"].asString());
    EXPECT_TRUE(card["stats"].isObject());   // kept for E2E and scripts
}

TEST(WeatherDebugCard, AMissingWorldBundleReadsNoneAndRejectedParamsAreBad)
{
    WeatherDebugStats s = CardStats();
    s.worldBundle.clear();
    s.parameterSource = "fallback";
    const Json::Value card = Card(s);
    EXPECT_EQ("none", card["footer"][0u]["value"].asString());
    EXPECT_EQ("fallback", card["footer"][1u]["value"].asString());
    EXPECT_EQ("warn", card["footer"][1u]["tone"].asString());
}

TEST(WeatherDebugCard, HeadlineShowsSeasonWeekAndRainingShareWhenRunning)
{
    EXPECT_EQ("Spring \xC2\xB7 wk 5 \xC2\xB7 17% raining", Card(CardStats())["headline"].asString());
}

TEST(WeatherDebugCard, HeadlinePrecedenceIsFailingThenLateThenStormsThenRain)
{
    WeatherDebugStats s = CardStats();
    s.week = 6;
    s.influences.push_back({ 3, "storm", "debug", 1.0f, 1, 2 });
    EXPECT_EQ("Spring \xC2\xB7 wk 7 \xC2\xB7 1 storm", Card(s)["headline"].asString());
    s.influences.push_back({ 4, "warmer", "debug", 0.5f, 0, 3 });
    EXPECT_EQ("Spring \xC2\xB7 wk 7 \xC2\xB7 2 influences", Card(s)["headline"].asString());

    s.slackDays = -2.0;
    EXPECT_EQ("Spring \xC2\xB7 wk 7 \xC2\xB7 step late", Card(s)["headline"].asString());

    s.failing = true;
    s.degradedReason = "params";
    EXPECT_EQ("\xE2\x97\x8F failing: params", Card(s)["headline"].asString());
}

TEST(WeatherDebugCard, HeadlineWaitsForTheWorldBeforeTheFirstCommit)
{
    WeatherDebugStats s;
    const Json::Value card = Card(s);
    EXPECT_EQ("waiting for world\xE2\x80\xA6", card["headline"].asString());
    ASSERT_TRUE(card["sections"].isArray());
    EXPECT_EQ(0u, card["sections"].size());
}

TEST(WeatherDebugCard, TheBaselineTableIsAnInfoChipNotADegradedWarning)
{
    const Json::Value card = Card(CardStats());
    EXPECT_EQ("ok:\xE2\x97\x8F running|info:baseline: biome table (no ecology)", Chips(card));
    EXPECT_FALSE(card["status"].isMember("banner"));
    EXPECT_FALSE(card["status"]["chips"][1u]["title"].asString().empty());   // the tooltip says why it is expected
}

TEST(WeatherDebugCard, OtherDegradedReasonsWarnAndFailingIsABannerWithTheCause)
{
    WeatherDebugStats s = CardStats();
    s.degradedReason = "weather.snow_pack";
    EXPECT_EQ("warn:\xE2\x97\x8F degraded: weather.snow_pack|info:baseline: biome table (no ecology)", Chips(Card(s)));

    s.failing = true;
    s.degradedReason = "params";
    const Json::Value card = Card(s);
    ASSERT_TRUE(card["status"].isMember("banner"));
    EXPECT_EQ("bad", card["status"]["banner"]["tone"].asString());
    EXPECT_EQ("Weather is not stepping", card["status"]["banner"]["text"].asString());
    EXPECT_EQ("params", card["status"]["banner"]["why"].asString());
    EXPECT_EQ("bad:\xE2\x97\x8F failing", Chips(card).substr(0, std::strlen("bad:\xE2\x97\x8F failing")));
    EXPECT_EQ("last good week", (*Section(card, "Now"))["aside"].asString());   // stale numbers are labelled as such
}

TEST(WeatherDebugCard, AnA1BaselineShowsNoBaselineChip)
{
    WeatherDebugStats s = CardStats();
    s.baselineProvider = "A1";
    s.degradedReason.clear();
    EXPECT_EQ("ok:\xE2\x97\x8F running", Chips(Card(s)));
}

TEST(WeatherDebugCard, NowRowsCarryBarsAndTheChangeSinceLastWeek)
{
    const Json::Value card = Card(CardStats());
    const Json::Value* rain = Row(card, "Now", "Raining cells");
    ASSERT_NE(nullptr, rain);
    EXPECT_EQ("458", (*rain)["value"].asString());
    EXPECT_EQ("/ 2772", (*rain)["unit"].asString());
    EXPECT_DOUBLE_EQ(458.0, (*rain)["bar"]["value"].asDouble());
    EXPECT_DOUBLE_EQ(0.0, (*rain)["bar"]["min"].asDouble());
    EXPECT_DOUBLE_EQ(2772.0, (*rain)["bar"]["max"].asDouble());
    EXPECT_EQ("\xE2\x96\xB2 31", (*rain)["delta"]["text"].asString());
    EXPECT_EQ("up", (*rain)["delta"]["dir"].asString());

    const Json::Value* moist = Row(card, "Now", "Mean moisture");
    ASSERT_NE(nullptr, moist);
    EXPECT_EQ("0.49", (*moist)["value"].asString());
    EXPECT_DOUBLE_EQ(1.0, (*moist)["bar"]["max"].asDouble());
    EXPECT_EQ("\xE2\x96\xBC 0.02", (*moist)["delta"]["text"].asString());
    EXPECT_EQ("down", (*moist)["delta"]["dir"].asString());

    const Json::Value* snow = Row(card, "Now", "Snow pack");
    ASSERT_NE(nullptr, snow);
    EXPECT_EQ("32.4", (*snow)["value"].asString());
    EXPECT_EQ("\xCE\xA3", (*snow)["unit"].asString());
    EXPECT_DOUBLE_EQ(2772.0, (*snow)["bar"]["max"].asDouble());   // a full snow pack on every cell
    EXPECT_EQ("snow", (*snow)["bar"]["tone"].asString());
    EXPECT_EQ("\xE2\x96\xBC 6.1", (*snow)["delta"]["text"].asString());
}

TEST(WeatherDebugCard, WithoutAPreviousWeekTheChangeIsBlankAndNoChangeReadsZero)
{
    WeatherDebugStats s = CardStats();
    s.hasPrevious = false;
    const Json::Value blank = Card(s);
    const Json::Value* rain = Row(blank, "Now", "Raining cells");
    ASSERT_NE(nullptr, rain);
    EXPECT_EQ("\xE2\x80\x93", (*rain)["delta"]["text"].asString());
    EXPECT_EQ("none", (*rain)["delta"]["dir"].asString());

    s = CardStats();
    s.prevRainingCells = s.rainingCells;
    const Json::Value unchanged = Card(s);
    const Json::Value* same = Row(unchanged, "Now", "Raining cells");
    ASSERT_NE(nullptr, same);
    EXPECT_EQ("0", (*same)["delta"]["text"].asString());
    EXPECT_EQ("none", (*same)["delta"]["dir"].asString());
}

TEST(WeatherDebugCard, ActiveInfluencesAreTableRowsAndNoneShowsTheAddCommand)
{
    const Json::Value quiet = Card(CardStats());
    const Json::Value* none = Section(quiet, "Storms & influences");
    ASSERT_NE(nullptr, none);
    EXPECT_EQ("0 active", (*none)["aside"].asString());
    EXPECT_NE(std::string::npos, (*none)["empty"].asString().find("cow.weather.influence"));
    EXPECT_FALSE(none->isMember("table"));

    WeatherDebugStats s = CardStats();
    s.influences.push_back({ 3, "storm", "debug", 1.0f, 1, 2 });
    const Json::Value card = Card(s);
    const Json::Value* sec = Section(card, "Storms & influences");
    ASSERT_NE(nullptr, sec);
    EXPECT_EQ("1 active", (*sec)["aside"].asString());
    EXPECT_FALSE(sec->isMember("empty"));
    const Json::Value& table = (*sec)["table"];
    ASSERT_EQ(6u, table["cols"].size());
    EXPECT_EQ("#", table["cols"][0u].asString());
    EXPECT_EQ("left", table["cols"][5u].asString());
    ASSERT_EQ(1u, table["rows"].size());
    const Json::Value& r = table["rows"][0u];
    EXPECT_EQ("3", r[0u].asString());
    EXPECT_EQ("storm", r[1u].asString());
    EXPECT_EQ("debug", r[2u].asString());
    EXPECT_EQ("1.00", r[3u].asString());
    EXPECT_DOUBLE_EQ(1.0, r[4u]["bar"]["value"].asDouble());   // weeks applied of the whole life
    EXPECT_DOUBLE_EQ(3.0, r[4u]["bar"]["max"].asDouble());
    EXPECT_EQ("2 wk", r[5u].asString());
}

TEST(WeatherDebugCard, DeepestLowRowShowsTheCellAndTheRainBoost)
{
    WeatherDebugStats s = CardStats();
    const Json::Value calm = Card(s);
    EXPECT_EQ(nullptr, Row(calm, "Now", "Deepest low"));   // no low: no row

    s.lowKnown = true;
    s.lowAnomaly = -0.21f;
    s.lowCell = 1417;
    s.lowRainBoost = 1.24f;
    const Json::Value stormy = Card(s);
    const Json::Value* low = Row(stormy, "Now", "Deepest low");
    ASSERT_NE(nullptr, low);
    EXPECT_EQ("\xE2\x88\x92" "0.21", (*low)["value"].asString());
    EXPECT_EQ("cell 1417 \xC2\xB7 rain \xC3\x97" "1.24", (*low)["note"].asString());
    EXPECT_FALSE(low->isMember("command"));   // no grid width known: plain text, not a dead click target

    s.gridWidth = 104;   // 1417 = row 13, column 65
    const Json::Value clickable = Card(s);
    const Json::Value* click = Row(clickable, "Now", "Deepest low");
    ASSERT_NE(nullptr, click);
    ASSERT_TRUE((*click).isMember("command"));
    EXPECT_EQ("viewer", (*click)["command"]["domain"].asString());
    EXPECT_EQ("select", (*click)["command"]["name"].asString());
    EXPECT_EQ(65, (*click)["command"]["args"]["x"].asInt());
    EXPECT_EQ(13, (*click)["command"]["args"]["y"].asInt());

    s.lowAnomaly = -0.05f;   // above the storm line: no boost
    s.lowRainBoost = 1.0f;
    const Json::Value weak = Card(s);
    const Json::Value* shallow = Row(weak, "Now", "Deepest low");
    ASSERT_NE(nullptr, shallow);
    EXPECT_EQ("cell 1417 \xC2\xB7 no rain boost", (*shallow)["note"].asString());
}

TEST(WeatherDebugCard, StepRowHasTheBudgetLimitSparkAndLandsOnTimeOrLate)
{
    WeatherDebugStats s = CardStats();
    Json::Value card = Card(s);
    const Json::Value* cpu = Row(card, "Step", "CPU");
    ASSERT_NE(nullptr, cpu);
    EXPECT_EQ("7.3", (*cpu)["value"].asString());
    EXPECT_EQ("ms", (*cpu)["unit"].asString());
    EXPECT_DOUBLE_EQ(25.0, (*cpu)["bar"]["max"].asDouble());
    EXPECT_DOUBLE_EQ(25.0, (*cpu)["bar"]["limit"].asDouble());
    EXPECT_EQ("ok", (*cpu)["bar"]["tone"].asString());
    ASSERT_EQ(3u, (*cpu)["spark"].size());
    EXPECT_DOUBLE_EQ(7.263, (*cpu)["spark"][2u].asDouble());
    const Json::Value* lands = Row(card, "Step", "Lands");
    ASSERT_NE(nullptr, lands);
    EXPECT_EQ("on time", (*lands)["value"].asString());
    EXPECT_EQ("slack 0 days", (*lands)["note"].asString());

    s.lastStepMs = 18.6;   // past half the budget
    s.slackDays = -2.0;
    card = Card(s);
    cpu = Row(card, "Step", "CPU");
    ASSERT_NE(nullptr, cpu);
    EXPECT_EQ("warn", (*cpu)["bar"]["tone"].asString());
    EXPECT_EQ("warn", (*cpu)["tone"].asString());
    lands = Row(card, "Step", "Lands");
    ASSERT_NE(nullptr, lands);
    EXPECT_EQ("2 days late", (*lands)["value"].asString());
    EXPECT_EQ("warn", (*lands)["tone"].asString());
    EXPECT_NE(std::string::npos, Chips(card).find("warn:\xE2\x97\x8F step late 2 days"));

    s.stepBudgetMs = 0.0;   // unknown budget: a bar with no limit, scaled to the largest recent step
    s.slackKnown = false;
    card = Card(s);
    cpu = Row(card, "Step", "CPU");
    ASSERT_NE(nullptr, cpu);
    EXPECT_FALSE((*cpu)["bar"].isMember("limit"));
    EXPECT_EQ("n/a", (*Row(card, "Step", "Lands"))["value"].asString());
}

TEST(WeatherDebugCard, YearStripPlacesTheWeekInItsSeason)
{
    WeatherDebugStats s = CardStats();
    Json::Value year = Card(s)["year"];
    EXPECT_EQ(0u, year["season"].asUInt());
    EXPECT_EQ(5u, year["weekInSeason"].asUInt());   // week 4 is the fifth week of spring
    EXPECT_EQ(13u, year["weeksPerSeason"].asUInt());
    ASSERT_EQ(4u, year["seasons"].size());
    EXPECT_EQ("Winter", year["seasons"][3u].asString());

    s.week = 52 + 19;   // year 2, week 19: summer, week 7
    s.season = 1;
    year = Card(s)["year"];
    EXPECT_EQ(1u, year["season"].asUInt());
    EXPECT_EQ(7u, year["weekInSeason"].asUInt());
    EXPECT_EQ(0u, Card(s)["headline"].asString().find("Summer \xC2\xB7 wk 7 "));   // the headline names the same week as the strip
}

// The panel's Vitest suite (weathercard.cow.test.ts) renders this exact state: the mockup's "storm in flight" card.
// DIA_UPDATE_GOLDEN=1 rewrites the fixture.
TEST(WeatherDebugCard, TheStormCardStateMatchesTheVitestFixture)
{
    WeatherDebugStats s = CardStats();
    s.week = 6;
    s.rainingCells = 512;
    s.prevRainingCells = 458;
    s.meanMoisture = 0.47;
    s.prevMeanMoisture = 0.48;
    s.totalSnowPack = 24.9;
    s.prevTotalSnowPack = 28.7;
    s.lowKnown = true;
    s.lowAnomaly = -0.21f;
    s.lowCell = 1417;
    s.lowRainBoost = 1.24f;
    s.influences.push_back({ 3, "storm", "debug", 1.0f, 1, 2 });
    s.lastStepMs = 7.9;
    s.stepHistoryMs = { 7.1, 7.0, 7.4, 7.2, 8.1, 7.8, 7.6, 7.9 };
    WeatherDebugDomain domain;
    domain.SetStats(s);
    Json::Value state;
    domain.GetJSONState(state);
    state["_displayName"] = "Weather";
    state["_id"] = "Weather";
    state["_description"] = domain.GetDescription();
    Json::Value root(Json::objectValue);
    root["Weather"] = state;
    Json::StreamWriterBuilder wb;
    wb["indentation"] = "  ";
    wb["emitUTF8"] = true;
    const std::string produced = Json::writeString(wb, root);

    const std::string fixture = Draoi::HexWorld::Testing::Detail::FindUpwards("Cluiche/CluicheTest/UI/src/test/debugpanel/fixtures", true);
    ASSERT_FALSE(fixture.empty()) << "fixtures folder Cluiche/CluicheTest/UI/src/test/debugpanel/fixtures not found";
    const std::filesystem::path file = std::filesystem::path(fixture) / "weather_card_state.json";
    const char* update = std::getenv("DIA_UPDATE_GOLDEN");
    if (update != nullptr && std::string(update) == "1")
    {
        std::ofstream f(file, std::ios::binary | std::ios::trunc);
        ASSERT_TRUE(f.good()) << file.string();
        f << produced;
        return;
    }
    std::ifstream in(file, std::ios::binary);
    ASSERT_TRUE(in.good()) << file.string() << " missing; regenerate with DIA_UPDATE_GOLDEN=1";
    std::stringstream ss;
    ss << in.rdbuf();
    EXPECT_EQ(ss.str(), produced) << "regenerate with DIA_UPDATE_GOLDEN=1 and review the diff";
}

// ---- The module fills the card fields once per applied commit -----------------------------------------------------------

namespace
{
const char* kCardKindsData =
    "{\"format\":\"draoi.weather_influence_kinds\",\"version\":1,\"kinds\":["
    "{\"id\":\"storm\",\"name\":\"Storm\",\"mode\":\"impulse\",\"pressure\":-0.3,\"moisture\":0.2}]}";
const char* kCardKindsSidecar =
    "{\"format\":\"dia.value_schema\",\"version\":1,\"for\":\"draoi.weather_influence_kinds\",\"entries\":["
    "{\"key\":\"kinds[].pressure\",\"min\":-0.5,\"max\":0.5,\"default\":0.0},"
    "{\"key\":\"kinds[].temperature\",\"min\":-0.5,\"max\":0.5,\"default\":0.0},"
    "{\"key\":\"kinds[].moisture\",\"min\":-0.5,\"max\":0.5,\"default\":0.0},"
    "{\"key\":\"kinds[].water\",\"min\":-1.0,\"max\":1.0,\"default\":0.0}]}";

class CardTextSource : public CoW::Weather::IWeatherSidecarSource
{
public:
    explicit CardTextSource(const char* t) : mText(t) {}
    bool Read(std::string& out, std::string&) override { out = mText; return true; }
private:
    std::string mText;
};
}

TEST(WeatherDebugCardModule, BudgetComesFromTheParametersAndDeltasFollowTheCommittedWeek)
{
    DomainRig rig;
    Draoi::HexWorld::Weather::WeatherParameters p = WT::MakeTestParams();
    p.debugStepBudgetMs = 40.0f;
    rig.module.GetStage().SetParameters(p);
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    EXPECT_FALSE(rig.module.GetDebugDomain().Stats().committed);
    rig.Announce(5);
    rig.Step(0);

    const WeatherDebugStats first = rig.module.GetDebugDomain().Stats();
    EXPECT_TRUE(first.committed);
    EXPECT_DOUBLE_EQ(40.0, first.stepBudgetMs);
    ASSERT_EQ(1u, first.stepHistoryMs.size());
    EXPECT_DOUBLE_EQ(first.lastStepMs, first.stepHistoryMs.back());

    rig.module.RefreshDebugStats();   // a refresh without a new commit adds nothing
    EXPECT_EQ(1u, rig.module.GetDebugDomain().Stats().stepHistoryMs.size());

    rig.Step(7);
    const WeatherDebugStats second = rig.module.GetDebugDomain().Stats();
    EXPECT_TRUE(second.hasPrevious);
    EXPECT_DOUBLE_EQ(first.meanMoisture, second.prevMeanMoisture);
    EXPECT_DOUBLE_EQ(first.totalSnowPack, second.prevTotalSnowPack);
    EXPECT_EQ(first.rainingCells, second.prevRainingCells);
    EXPECT_EQ(2u, second.stepHistoryMs.size());

    for (int i = 0; i < 20; ++i) { rig.Step(14 + 7 * static_cast<uint64_t>(i)); }
    EXPECT_EQ(WeatherDebugStats::kStepHistory, rig.module.GetDebugDomain().Stats().stepHistoryMs.size());
    rig.module.CallStop();
}

TEST(WeatherDebugCardModule, CountsAndWorldNameReplaceTheStaleRegistrationFlags)
{
    DomainRig rig;
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    rig.Step(0);
    EXPECT_EQ(0u, rig.module.GetDebugDomain().Stats().layerCount);     // no registry, no view
    EXPECT_EQ(0u, rig.module.GetDebugDomain().Stats().commandCount);   // no command host
    rig.module.SetViewHosted(true);
    rig.module.SetDebugWorldName("coast_range");
    rig.module.RefreshDebugStats();
    EXPECT_EQ(CoW::WeatherDebug::WeatherLayerRegistration::kLayerCount, rig.module.GetDebugDomain().Stats().layerCount);
    EXPECT_EQ("coast_range", rig.module.GetDebugDomain().Stats().worldBundle);
    rig.module.CallStop();
}

TEST(WeatherDebugCardModule, ActiveInfluencesAndTheDeepestLowWithItsG2BoostReachTheCard)
{
    DomainRig rig;
    CardTextSource kinds(kCardKindsData);
    CardTextSource kindsSidecar(kCardKindsSidecar);
    rig.module.SetInfluenceKindSources(&kinds, &kindsSidecar);
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    rig.Step(0);
    ASSERT_TRUE(rig.module.AddInfluence(WT::MakeCircleDesc("storm", 21, 1, 1.0f, 3,
                                                           Draoi::HexWorld::Weather::InfluenceFalloff::Smooth, "debug")).Ok());
    rig.Step(7);
    rig.Step(14);

    const WeatherDebugStats s = rig.module.GetDebugDomain().Stats();
    ASSERT_EQ(1u, s.influences.size());
    EXPECT_EQ("storm", s.influences[0].kind);
    EXPECT_EQ("debug", s.influences[0].source);
    EXPECT_FLOAT_EQ(1.0f, s.influences[0].strength);

    const Draoi::HexWorld::Weather::WeatherFields& f = rig.module.GetStage().CommittedSim()->Fields();
    uint32_t minCell = 0;
    for (uint32_t c = 1; c < f.pressureAnomaly.Size(); ++c) { if (f.pressureAnomaly[c] < f.pressureAnomaly[minCell]) minCell = c; }
    ASSERT_LT(f.pressureAnomaly[minCell], 0.0f) << "the storm seeded a low";
    ASSERT_TRUE(s.lowKnown);
    EXPECT_EQ(minCell, s.lowCell);
    EXPECT_FLOAT_EQ(f.pressureAnomaly[minCell], s.lowAnomaly);
    Draoi::HexWorld::Weather::WeatherParameters p;
    rig.module.GetStage().SnapshotParameters(p);
    const float depth = p.stormRainThreshold - s.lowAnomaly;
    EXPECT_FLOAT_EQ(1.0f + (depth > 0.0f ? depth : 0.0f) * p.stormRainGain, s.lowRainBoost);

    // The influence metrics are process-wide gauges: leave cow.weather.influences_active at 0 for later tests.
    ASSERT_TRUE(rig.module.RemoveInfluence(s.influences[0].id));
    rig.Step(21);
    EXPECT_TRUE(rig.module.GetDebugDomain().Stats().influences.empty());
    rig.module.CallStop();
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
