// A4 weather-influence Tasks 20 and 22a: the `cow.weather.influence` handler (ACs 47, 48, 49, 51) and `cow.weather.force`
// action `storm` as a thin AddInfluence call (AC 50, weather-debug AC 13 storm half and AC 13a). Registration in the
// capturing host (AC 47, the 8-name count) is asserted in TestWeatherCommandHandlers.cpp, which owns that host.
#include <gtest/gtest.h>

#include <set>
#include <string>

#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorld/BiomeRegistry.h>
#include <DraoiHexWorldWeather/Testing/InfluenceTestHelpers.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>
#include <Modules/Weather/WeatherInfluenceCommands.h>
#include <Modules/WeatherDebug/WeatherCommands.h>
#include <Shared/Weather/WeatherStage.h>

#include "WeatherTestWorld.h"

namespace
{
using CoW::Weather::WeatherStage;
using CoW::WeatherDebug::WeatherCommands;
using Draoi::HexWorld::Weather::InfluenceDesc;
using Draoi::HexWorld::Weather::InfluenceFalloff;
using Draoi::HexWorld::Weather::InfluenceInfo;
using Draoi::HexWorld::Weather::InfluenceState;
using Draoi::HexWorld::Weather::WeatherTerrain;
namespace WT = Draoi::HexWorld::Weather::Testing;

constexpr uint32_t kSpinUpWeeks = 6;
constexpr uint32_t kCellCount = 48;   // 8 x 6

class FakeWorldSource : public CoW::Weather::IWeatherWorldSource
{
public:
    bool GetWorld(CoW::WorldStep::WorldView& view, WeatherTerrain& terrain) override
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

class TextSource : public CoW::Weather::IWeatherSidecarSource
{
public:
    explicit TextSource(const std::string& t) : text(t) {}
    bool Read(std::string& out, std::string&) override { out = text; return true; }
    std::string text;
};

const char* kKindsData =
    "{\"format\":\"draoi.weather_influence_kinds\",\"version\":1,\"kinds\":["
    "{\"id\":\"storm\",\"name\":\"Storm\",\"mode\":\"impulse\",\"pressure\":-0.3,\"moisture\":0.2},"
    "{\"id\":\"warmer\",\"name\":\"Warmer\",\"mode\":\"sustained\",\"temperature\":0.1},"
    "{\"id\":\"wetter\",\"name\":\"Wetter\",\"mode\":\"sustained\",\"moisture\":0.15,\"water\":1.0}]}";
const char* kKindsSixData =
    "{\"format\":\"draoi.weather_influence_kinds\",\"version\":1,\"kinds\":["
    "{\"id\":\"storm\",\"name\":\"Storm\",\"mode\":\"impulse\",\"pressure\":-0.3,\"moisture\":0.2},"
    "{\"id\":\"warmer\",\"name\":\"Warmer\",\"mode\":\"sustained\",\"temperature\":0.1},"
    "{\"id\":\"wetter\",\"name\":\"Wetter\",\"mode\":\"sustained\",\"moisture\":0.15,\"water\":1.0},"
    "{\"id\":\"heat_wave\",\"name\":\"Heat wave\",\"mode\":\"sustained\",\"temperature\":0.4,\"moisture\":-0.2}]}";
const char* kKindsBadData =
    "{\"format\":\"draoi.weather_influence_kinds\",\"version\":1,\"kinds\":["
    "{\"id\":\"storm\",\"name\":\"Storm\",\"mode\":\"sideways\",\"pressure\":-0.3}]}";
const char* kKindsNoWarmerData =
    "{\"format\":\"draoi.weather_influence_kinds\",\"version\":1,\"kinds\":["
    "{\"id\":\"storm\",\"name\":\"Storm\",\"mode\":\"impulse\",\"pressure\":-0.3,\"moisture\":0.2},"
    "{\"id\":\"wetter\",\"name\":\"Wetter\",\"mode\":\"sustained\",\"moisture\":0.15,\"water\":1.0}]}";
const char* kKindsNoWetterData =
    "{\"format\":\"draoi.weather_influence_kinds\",\"version\":1,\"kinds\":["
    "{\"id\":\"storm\",\"name\":\"Storm\",\"mode\":\"impulse\",\"pressure\":-0.3,\"moisture\":0.2},"
    "{\"id\":\"warmer\",\"name\":\"Warmer\",\"mode\":\"sustained\",\"temperature\":0.4}]}";
const char* kKindsSidecar =
    "{\"format\":\"dia.value_schema\",\"version\":1,\"for\":\"draoi.weather_influence_kinds\",\"entries\":["
    "{\"key\":\"kinds[].pressure\",\"min\":-0.5,\"max\":0.5,\"default\":0.0},"
    "{\"key\":\"kinds[].temperature\",\"min\":-0.5,\"max\":0.5,\"default\":0.0},"
    "{\"key\":\"kinds[].moisture\",\"min\":-0.5,\"max\":0.5,\"default\":0.0},"
    "{\"key\":\"kinds[].water\",\"min\":-1.0,\"max\":1.0,\"default\":0.0}]}";

Json::Value Args(const char* text) { return WT::ParseJsonText(text); }

using Infos = Dia::Core::Containers::DynamicArray<InfluenceInfo>;

struct Rig
{
    explicit Rig(bool spinUp = true)
        : cmds(stage)
    {
        stage.SetWorldSource(&source);
        stage.SetRegistry(&WT::TestRegistry());
        stage.SetParameters(WT::MakeTestParams());
        stage.SetSpinupWeeks(kSpinUpWeeks);
        stage.SetGenerationHold(&hold);
        stage.SetLaunchMode(WeatherStage::LaunchMode::kManual);
        loaded = stage.LoadInfluenceKinds(kindsData, kindsSidecar, "influence_kinds.json");
        stage.Start();
        if (spinUp)
        {
            stage.OnWorldComplete(1);
            while (stage.RunNextJob()) {}
            stage.Update();
        }
    }
    ~Rig() { stage.Stop(); }
    void Step(uint64_t day)
    {
        stage.Capture(static_cast<Dia::DeferredStep::StepKey>(day));
        stage.Run(exec);
        stage.Commit();
    }
    void List(Infos& out) const { stage.ListInfluences(out); }
    uint32_t Count() const { Infos list; stage.ListInfluences(list); return list.Size(); }
    Json::Value Influence(const char* text) { return cmds.Influence(Args(text)); }
    Json::Value Force(const char* text) { return cmds.Force(Args(text)); }
    float AnomalyAt(uint32_t cell) const { return stage.GetSnapshot().fields->pressureAnomaly[cell]; }
    float MoistureAt(uint32_t cell) const { return stage.GetSnapshot().fields->moisture[cell]; }
    uint32_t StormCount() { return cmds.Find(Args(R"({"what":"storms"})"))["count"].asUInt(); }

    Json::Value Records(const char* text) { return cmds.Records(Args(text)); }

    TextSource kindsData{kKindsData};   // the files a reload re-reads; tests edit .text; declared before the stage
    TextSource kindsSidecar{kKindsSidecar};
    FakeWorldSource source;
    FakeHold hold;
    WeatherStage stage;
    Dia::ParallelExecutor::SerialExecutor exec;
    WeatherCommands cmds;
    bool loaded = false;
};

// A refused request: success false, `field` named in the field member and the message, nothing changed in the book.
void ExpectRejected(Rig& rig, const char* request, const char* field)
{
    const uint32_t countBefore = rig.Count();
    const uint32_t revisionBefore = rig.stage.GetInfluenceRevision();
    const uint32_t nextIdBefore = rig.stage.GetInfluenceBook().NextId();
    const Json::Value r = rig.Influence(request);
    ASSERT_TRUE(r.isObject()) << request;
    EXPECT_FALSE(r["success"].asBool()) << request << " -> " << r.toStyledString();
    EXPECT_EQ(std::string(field), r["field"].asString()) << request << " -> " << r.toStyledString();
    EXPECT_NE(std::string::npos, r["error"].asString().find(field)) << request << " -> " << r.toStyledString();
    EXPECT_EQ(countBefore, rig.Count()) << request;
    EXPECT_EQ(revisionBefore, rig.stage.GetInfluenceRevision()) << request;
    EXPECT_EQ(nextIdBefore, rig.stage.GetInfluenceBook().NextId()) << request;
    EXPECT_EQ(0u, rig.stage.QueueCount()) << request;
}

bool SameInfo(const InfluenceInfo& a, const InfluenceInfo& b)
{
    if (a.id != b.id || !(a.desc.kind == b.desc.kind) || !(a.desc.source.system == b.desc.source.system) ||
        a.desc.source.entity != b.desc.source.entity || a.desc.strength != b.desc.strength ||
        a.desc.lifetimeWeeks != b.desc.lifetimeWeeks || a.desc.falloff != b.desc.falloff ||
        a.desc.region.isCircle != b.desc.region.isCircle || a.desc.region.centre != b.desc.region.centre ||
        a.desc.region.radius != b.desc.region.radius || a.desc.region.cells.Size() != b.desc.region.cells.Size() ||
        a.addedDay != b.addedDay || a.weeksApplied != b.weeksApplied || a.weeksRemaining != b.weeksRemaining || a.state != b.state)
    {
        return false;
    }
    for (uint32_t i = 0; i < a.desc.region.cells.Size(); ++i)
    {
        if (a.desc.region.cells[i] != b.desc.region.cells[i]) { return false; }
    }
    return true;
}
}  // namespace

// ---- AC 48: add ------------------------------------------------------------------------------------------------------

TEST(WeatherInfluenceCommands, AddCircleRepliesWithTheIdAndTheNextWeeklyStepWording)
{
    Rig rig;
    ASSERT_TRUE(rig.loaded);
    const Json::Value r = rig.Influence(R"({"action":"add","kind":"warmer","strength":0.5,"weeks":3,"centre":20,"radius":2})");
    EXPECT_TRUE(r["success"].asBool()) << r.toStyledString();
    EXPECT_EQ(1u, r["id"].asUInt());
    EXPECT_NE(std::string::npos, r["message"].asString().find("next weekly step")) << r.toStyledString();
    EXPECT_NE(std::string::npos, r["message"].asString().find("1")) << "names the id";
    Infos list; rig.List(list);
    ASSERT_EQ(1u, list.Size());
    EXPECT_EQ(InfluenceState::Pending, list[0].state);
    EXPECT_TRUE(list[0].desc.kind == Dia::Core::StringCRC("warmer"));
    EXPECT_TRUE(list[0].desc.source.system == Dia::Core::StringCRC("debug"));   // default source name
    EXPECT_TRUE(list[0].desc.region.isCircle);
    EXPECT_EQ(20u, list[0].desc.region.centre);
    EXPECT_EQ(2u, list[0].desc.region.radius);
    EXPECT_FLOAT_EQ(0.5f, list[0].desc.strength);
    EXPECT_EQ(3u, list[0].desc.lifetimeWeeks);
    // The falloff defaults to the kind row's default_falloff.
    const auto* row = rig.stage.GetInfluenceCatalogue().Find(Dia::Core::StringCRC("warmer"));
    ASSERT_NE(nullptr, row);
    EXPECT_EQ(row->defaultFalloff, list[0].desc.falloff);
    EXPECT_EQ(0u, rig.stage.QueueCount());
}

TEST(WeatherInfluenceCommands, AddHonoursAnExplicitSourceAndFalloffAndACellSetRegion)
{
    Rig rig;
    ASSERT_TRUE(rig.Influence(R"({"action":"add","kind":"wetter","source":"quest7","strength":0.4,"weeks":2,"centre":10,"radius":1,"falloff":"linear"})")["success"].asBool());
    ASSERT_TRUE(rig.Influence(R"({"action":"add","kind":"wetter","strength":0.4,"weeks":2,"cells":[9,3,5],"falloff":"none"})")["success"].asBool());
    Infos list; rig.List(list);
    ASSERT_EQ(2u, list.Size());
    EXPECT_TRUE(list[0].desc.source.system == Dia::Core::StringCRC("quest7"));
    EXPECT_EQ(InfluenceFalloff::Linear, list[0].desc.falloff);
    EXPECT_FALSE(list[1].desc.region.isCircle);
    ASSERT_EQ(3u, list[1].desc.region.cells.Size());
    EXPECT_EQ(3u, list[1].desc.region.cells[0]);   // stored sorted by the book
    EXPECT_EQ(InfluenceFalloff::None, list[1].desc.falloff);
}

TEST(WeatherInfluenceCommands, AddCellSetWithNoFalloffFieldDefaultsToNoFalloff)
{
    Rig rig;
    const Json::Value r = rig.Influence(R"({"action":"add","kind":"warmer","strength":0.4,"weeks":2,"cells":[1,2]})");
    EXPECT_TRUE(r["success"].asBool()) << r.toStyledString();
}

TEST(WeatherInfluenceCommands, BadFieldsNameTheFieldAndChangeNothing)
{
    Rig rig;
    ASSERT_TRUE(rig.Influence(R"({"action":"add","kind":"warmer","strength":0.5,"weeks":3,"centre":20,"radius":2})")["success"].asBool());
    ExpectRejected(rig, R"({})", "action");
    ExpectRejected(rig, R"({"action":"bogus"})", "action");
    ExpectRejected(rig, R"({"action":7})", "action");
    ExpectRejected(rig, R"({"action":"add","strength":0.5,"weeks":3,"centre":20,"radius":2})", "kind");
    ExpectRejected(rig, R"({"action":"add","kind":"nonesuch","strength":0.5,"weeks":3,"centre":20,"radius":2})", "kind");
    ExpectRejected(rig, R"({"action":"add","kind":3,"strength":0.5,"weeks":3,"centre":20,"radius":2})", "kind");
    ExpectRejected(rig, R"({"action":"add","kind":"warmer","weeks":3,"centre":20,"radius":2})", "strength");
    ExpectRejected(rig, R"({"action":"add","kind":"warmer","strength":"hot","weeks":3,"centre":20,"radius":2})", "strength");
    ExpectRejected(rig, R"({"action":"add","kind":"warmer","strength":0.5,"centre":20,"radius":2})", "weeks");
    ExpectRejected(rig, R"({"action":"add","kind":"warmer","strength":0.5,"weeks":0,"centre":20,"radius":2})", "weeks");
    ExpectRejected(rig, R"({"action":"add","kind":"warmer","strength":0.5,"weeks":70000,"centre":20,"radius":2})", "weeks");
    ExpectRejected(rig, R"({"action":"add","kind":"warmer","strength":0.5,"weeks":3})", "region");
    ExpectRejected(rig, R"({"action":"add","kind":"warmer","strength":0.5,"weeks":3,"cells":[1],"centre":2,"radius":1})", "region");
    ExpectRejected(rig, R"({"action":"add","kind":"warmer","strength":0.5,"weeks":3,"centre":20})", "radius");
    ExpectRejected(rig, R"({"action":"add","kind":"warmer","strength":0.5,"weeks":3,"radius":2})", "centre");
    ExpectRejected(rig, R"({"action":"add","kind":"warmer","strength":0.5,"weeks":3,"centre":-1,"radius":2})", "centre");
    ExpectRejected(rig, R"({"action":"add","kind":"warmer","strength":0.5,"weeks":3,"centre":20,"radius":"big"})", "radius");
    ExpectRejected(rig, R"({"action":"add","kind":"warmer","strength":0.5,"weeks":3,"cells":[]})", "cells");
    ExpectRejected(rig, R"({"action":"add","kind":"warmer","strength":0.5,"weeks":3,"cells":[1,"x"]})", "cells");
    ExpectRejected(rig, R"({"action":"add","kind":"warmer","strength":0.5,"weeks":3,"cells":5})", "cells");
    ExpectRejected(rig, R"({"action":"add","kind":"warmer","strength":0.5,"weeks":3,"centre":20,"radius":2,"falloff":"bogus"})", "falloff");
    ExpectRejected(rig, R"({"action":"add","kind":"warmer","strength":0.5,"weeks":3,"centre":20,"radius":2,"source":4})", "source");
    ExpectRejected(rig, R"({"action":"remove"})", "id");
    ExpectRejected(rig, R"({"action":"remove","id":"x"})", "id");
    ExpectRejected(rig, R"({"action":"remove","id":99})", "id");
    ExpectRejected(rig, R"({"action":"clear","source":5})", "source");
    EXPECT_EQ(1u, rig.Count());   // the first add survived every refusal
}

TEST(WeatherInfluenceCommands, ANonObjectRequestNamesTheActionField)
{
    Rig rig;
    const Json::Value r = rig.cmds.Influence(Json::Value(5));
    EXPECT_FALSE(r["success"].asBool());
    EXPECT_EQ("action", r["field"].asString());
}

TEST(WeatherInfluenceCommands, ARejectionFromTheBookNamesTheReasonAndTheField)
{
    Rig rig;
    Json::Value r = rig.Influence(R"({"action":"add","kind":"warmer","strength":50,"weeks":3,"centre":20,"radius":2})");
    EXPECT_FALSE(r["success"].asBool());
    EXPECT_NE(std::string::npos, r["error"].asString().find("BadStrength")) << r.toStyledString();
    EXPECT_EQ("strength", r["field"].asString());
    r = rig.Influence(R"({"action":"add","kind":"warmer","strength":0.5,"weeks":3,"centre":9999,"radius":2})");
    EXPECT_NE(std::string::npos, r["error"].asString().find("CellOutOfRange")) << r.toStyledString();
    r = rig.Influence(R"({"action":"add","kind":"warmer","strength":0.5,"weeks":500,"centre":20,"radius":2})");
    EXPECT_NE(std::string::npos, r["error"].asString().find("BadLifetime")) << r.toStyledString();
    r = rig.Influence(R"({"action":"add","kind":"warmer","strength":0.5,"weeks":3,"cells":[1],"falloff":"linear"})");
    EXPECT_NE(std::string::npos, r["error"].asString().find("FalloffOnCellSet")) << r.toStyledString();
    EXPECT_EQ(0u, rig.Count());
    EXPECT_EQ(0u, rig.stage.GetInfluenceRevision());
}

TEST(WeatherInfluenceCommands, AddBeforeAWorldIsRefusedNamingNotReady)
{
    Rig rig(false);
    const Json::Value r = rig.Influence(R"({"action":"add","kind":"warmer","strength":0.5,"weeks":3,"centre":2,"radius":1})");
    EXPECT_FALSE(r["success"].asBool());
    EXPECT_NE(std::string::npos, r["error"].asString().find("NotReady")) << r.toStyledString();
    EXPECT_EQ(0u, rig.Count());
}

// ---- remove, list, clear ---------------------------------------------------------------------------------------------

TEST(WeatherInfluenceCommands, RemoveDeletesTheInfluenceAndAnUnknownIdIsAnError)
{
    Rig rig;
    ASSERT_TRUE(rig.Influence(R"({"action":"add","kind":"warmer","strength":0.5,"weeks":3,"centre":20,"radius":2})")["success"].asBool());
    ASSERT_TRUE(rig.Influence(R"({"action":"add","kind":"wetter","strength":0.5,"weeks":3,"centre":21,"radius":2})")["success"].asBool());
    const Json::Value r = rig.Influence(R"({"action":"remove","id":1})");
    EXPECT_TRUE(r["success"].asBool()) << r.toStyledString();
    EXPECT_EQ(1u, r["id"].asUInt());
    Infos list; rig.List(list);
    ASSERT_EQ(1u, list.Size());
    EXPECT_EQ(2u, list[0].id);
    ExpectRejected(rig, R"({"action":"remove","id":1})", "id");   // already gone
}

TEST(WeatherInfluenceCommands, ListReturnsEveryInfluenceAndTheCatalogueKinds)
{
    Rig rig;
    Json::Value r = rig.Influence(R"({"action":"list"})");
    EXPECT_TRUE(r["success"].asBool()) << r.toStyledString();
    EXPECT_EQ(0u, r["count"].asUInt());
    ASSERT_TRUE(rig.Influence(R"({"action":"add","kind":"warmer","source":"a","strength":0.5,"weeks":3,"centre":20,"radius":2})")["success"].asBool());
    ASSERT_TRUE(rig.Influence(R"({"action":"add","kind":"wetter","strength":0.25,"weeks":4,"cells":[1,2]})")["success"].asBool());
    r = rig.Influence(R"({"action":"list"})");
    ASSERT_EQ(2u, r["count"].asUInt());
    ASSERT_EQ(2u, r["influences"].size());
    EXPECT_EQ(1u, r["influences"][0u]["id"].asUInt());
    EXPECT_EQ("warmer", r["influences"][0u]["kind"].asString());
    EXPECT_EQ("a", r["influences"][0u]["source"].asString());
    EXPECT_EQ("pending", r["influences"][0u]["state"].asString());
    EXPECT_EQ(3u, r["influences"][0u]["weeks"].asUInt());
    EXPECT_EQ(20u, r["influences"][0u]["centre"].asUInt());
    EXPECT_EQ(2u, r["influences"][0u]["radius"].asUInt());
    EXPECT_EQ(2u, r["influences"][1u]["id"].asUInt());
    EXPECT_EQ(2u, r["influences"][1u]["cells"].size());
    EXPECT_TRUE(r["rejected_by_source"].isObject());
    EXPECT_EQ(0u, r["rejected_by_source"].size());
    EXPECT_FALSE(rig.stage.AddInfluence(WT::MakeCircleDesc("nokind", 20, 2, 0.5f, 3, Draoi::HexWorld::Weather::InfluenceFalloff::Smooth, "badsrc", 1)).Ok());
    r = rig.Influence(R"({"action":"list"})");
    EXPECT_EQ(1u, r["rejected_by_source"]["badsrc"].asUInt());
    // The kinds listing equals the catalogue.
    const auto& catalogue = rig.stage.GetInfluenceCatalogue();
    ASSERT_EQ(catalogue.Count(), r["kinds"].size());
    for (uint32_t i = 0; i < catalogue.Count(); ++i) { EXPECT_EQ(std::string(catalogue.At(i).idText.AsCStr()), r["kinds"][i].asString()); }
    EXPECT_EQ(0u, rig.stage.QueueCount());
}

TEST(WeatherInfluenceCommands, ClearWithASourceRemovesOnlyThatSource)
{
    Rig rig;
    ASSERT_TRUE(rig.Influence(R"({"action":"add","kind":"warmer","source":"a","strength":0.5,"weeks":3,"centre":20,"radius":2})")["success"].asBool());
    ASSERT_TRUE(rig.Influence(R"({"action":"add","kind":"warmer","source":"b","strength":0.5,"weeks":3,"centre":21,"radius":2})")["success"].asBool());
    ASSERT_TRUE(rig.Influence(R"({"action":"add","kind":"wetter","source":"a","strength":0.5,"weeks":3,"centre":22,"radius":2})")["success"].asBool());
    const Json::Value r = rig.Influence(R"({"action":"clear","source":"a"})");
    EXPECT_TRUE(r["success"].asBool()) << r.toStyledString();
    EXPECT_EQ(2u, r["removed"].asUInt());
    Infos list; rig.List(list);
    ASSERT_EQ(1u, list.Size());
    EXPECT_TRUE(list[0].desc.source.system == Dia::Core::StringCRC("b"));
    const Json::Value none = rig.Influence(R"({"action":"clear","source":"nobody"})");
    EXPECT_TRUE(none["success"].asBool());
    EXPECT_EQ(0u, none["removed"].asUInt());
    EXPECT_EQ(1u, rig.Count());
}

TEST(WeatherInfluenceCommands, ClearWithNoSourceRemovesEverything)
{
    Rig rig;
    ASSERT_TRUE(rig.Influence(R"({"action":"add","kind":"warmer","source":"a","strength":0.5,"weeks":3,"centre":20,"radius":2})")["success"].asBool());
    ASSERT_TRUE(rig.Influence(R"({"action":"add","kind":"warmer","source":"b","strength":0.5,"weeks":3,"centre":21,"radius":2})")["success"].asBool());
    const Json::Value r = rig.Influence(R"({"action":"clear"})");
    EXPECT_TRUE(r["success"].asBool()) << r.toStyledString();
    EXPECT_EQ(2u, r["removed"].asUInt());
    EXPECT_EQ(0u, rig.Count());
    EXPECT_TRUE(rig.Influence(R"({"action":"clear"})")["success"].asBool());   // empty book: still success
}

// ---- AC 51: one execution path ---------------------------------------------------------------------------------------

TEST(WeatherInfluenceCommands, ACommandAndTheDirectApiCallGiveIdenticalBookContents)
{
    Rig viaCommand;
    Rig viaApi;
    // Circle with an explicit falloff and source.
    ASSERT_TRUE(viaCommand.Influence(R"({"action":"add","kind":"wetter","source":"quest7","strength":0.4,"weeks":5,"centre":18,"radius":2,"falloff":"linear"})")["success"].asBool());
    InfluenceDesc circle = WT::MakeCircleDesc("wetter", 18, 2, 0.4f, 5, InfluenceFalloff::Linear, "quest7");
    ASSERT_TRUE(viaApi.stage.AddInfluence(circle).Ok());
    // Circle with the default falloff (the kind row's) and the default source.
    ASSERT_TRUE(viaCommand.Influence(R"({"action":"add","kind":"warmer","strength":0.25,"weeks":2,"centre":30,"radius":3})")["success"].asBool());
    const auto* row = viaApi.stage.GetInfluenceCatalogue().Find(Dia::Core::StringCRC("warmer"));
    ASSERT_NE(nullptr, row);
    ASSERT_TRUE(viaApi.stage.AddInfluence(WT::MakeCircleDesc("warmer", 30, 3, 0.25f, 2, row->defaultFalloff, "debug")).Ok());
    // Cell set.
    ASSERT_TRUE(viaCommand.Influence(R"({"action":"add","kind":"warmer","strength":0.3,"weeks":4,"cells":[7,3,11]})")["success"].asBool());
    ASSERT_TRUE(viaApi.stage.AddInfluence(WT::MakeSetDesc("warmer", { 7, 3, 11 }, 0.3f, 4, "debug")).Ok());
    // Remove, then compare.
    ASSERT_TRUE(viaCommand.Influence(R"({"action":"remove","id":2})")["success"].asBool());
    ASSERT_TRUE(viaApi.stage.RemoveInfluence(2));

    Infos a; viaCommand.List(a);
    Infos b; viaApi.List(b);
    ASSERT_EQ(b.Size(), a.Size());
    ASSERT_EQ(2u, a.Size());
    for (uint32_t i = 0; i < a.Size(); ++i) { EXPECT_TRUE(SameInfo(a[i], b[i])) << "entry " << i; }
    EXPECT_EQ(viaApi.stage.GetInfluenceRevision(), viaCommand.stage.GetInfluenceRevision());
    EXPECT_EQ(viaApi.stage.GetInfluenceBook().NextId(), viaCommand.stage.GetInfluenceBook().NextId());
    // A rejected request leaves both sides alike too.
    EXPECT_FALSE(viaCommand.Influence(R"({"action":"add","kind":"warmer","strength":9,"weeks":4,"centre":3,"radius":1})")["success"].asBool());
    EXPECT_EQ(Draoi::HexWorld::Weather::InfluenceRejectReason::BadStrength,
              viaApi.stage.AddInfluence(WT::MakeCircleDesc("warmer", 3, 1, 9.0f, 4, row->defaultFalloff, "debug")).reason);
    EXPECT_EQ(viaApi.stage.GetInfluenceRevision(), viaCommand.stage.GetInfluenceRevision());
}

// ---- AC 50 / weather-debug AC 13 storm half: force storm is a thin AddInfluence call --------------------------------

TEST(WeatherInfluenceCommands, ForceStormAddsAStormInfluenceAndQueuesNoHold)
{
    Rig rig;
    const float maxStrength = rig.stage.GetInfluenceRules().maxStrength;
    ASSERT_GT(maxStrength, 0.0f);
    const Json::Value r = rig.Force(R"({"action":"storm","cell":10,"intensity":0.8,"weeks":6})");
    EXPECT_TRUE(r["success"].asBool()) << r.toStyledString();
    EXPECT_EQ(1u, r["id"].asUInt());
    EXPECT_NE(std::string::npos, r["message"].asString().find("next weekly step")) << r.toStyledString();
    EXPECT_FALSE(r["queued"].asBool()) << "nothing is queued: it is a book entry";
    EXPECT_EQ(0u, rig.stage.QueueCount());   // no PressureHold or MoistureHold queued
    Infos list; rig.List(list);
    ASSERT_EQ(1u, list.Size());
    EXPECT_TRUE(list[0].desc.kind == Dia::Core::StringCRC("storm"));
    EXPECT_TRUE(list[0].desc.source.system == Dia::Core::StringCRC("debug.force"));
    EXPECT_TRUE(list[0].desc.region.isCircle);
    EXPECT_EQ(10u, list[0].desc.region.centre);
    EXPECT_EQ(3u, list[0].desc.region.radius);   // default radius
    EXPECT_FLOAT_EQ(0.8f * maxStrength, list[0].desc.strength);
    EXPECT_EQ(6u, list[0].desc.lifetimeWeeks);
    rig.Step(0);
    ASSERT_NE(nullptr, rig.stage.ReadableSim());
    EXPECT_EQ(0u, rig.stage.ReadableSim()->ForcingCount()) << "the storm no longer writes a hold";
}

TEST(WeatherInfluenceCommands, ForceStormTakesAnOptionalRadiusAndDefaultsTheLifetimeToFourWeeks)
{
    Rig rig;
    ASSERT_TRUE(rig.Force(R"({"action":"storm","cell":10,"intensity":1,"radius":5})")["success"].asBool());
    Infos list; rig.List(list);
    ASSERT_EQ(1u, list.Size());
    EXPECT_EQ(5u, list[0].desc.region.radius);
    EXPECT_EQ(4u, list[0].desc.lifetimeWeeks);
}

TEST(WeatherInfluenceCommands, ForceStormRejectionComesBackAsAnErrorNamingTheReason)
{
    Rig rig;
    Json::Value r = rig.Force(R"({"action":"storm","cell":10,"intensity":0,"weeks":4})");   // strength 0
    EXPECT_FALSE(r["success"].asBool());
    EXPECT_NE(std::string::npos, r["error"].asString().find("BadStrength")) << r.toStyledString();
    r = rig.Force(R"({"action":"storm","cell":10,"intensity":0.5,"weeks":4,"radius":900})");
    EXPECT_FALSE(r["success"].asBool());
    EXPECT_NE(std::string::npos, r["error"].asString().find("RadiusTooLarge")) << r.toStyledString();
    EXPECT_EQ(0u, rig.Count());
    EXPECT_EQ(0u, rig.stage.QueueCount());
    Rig early(false);
    r = early.Force(R"({"action":"storm","cell":0,"intensity":0.5,"weeks":4})");
    EXPECT_FALSE(r["success"].asBool());   // no world yet: the parser refuses the cell or the book says NotReady
    EXPECT_EQ(0u, early.Count());
}

TEST(WeatherInfluenceCommands, ForceStormBadFieldsStillNameTheFieldAndAddNothing)
{
    Rig rig;
    for (const char* bad : { R"({"action":"storm","intensity":0.5,"weeks":3})", R"({"action":"storm","cell":48,"intensity":0.5})",
                             R"({"action":"storm","cell":1,"intensity":2})", R"({"action":"storm","cell":1})",
                             R"({"action":"storm","cell":1,"intensity":0.5,"weeks":14})" })
    {
        const Json::Value r = rig.Force(bad);
        EXPECT_FALSE(r["success"].asBool()) << bad;
        EXPECT_FALSE(r["field"].asString().empty()) << bad << " " << r.toStyledString();
    }
    EXPECT_EQ(0u, rig.Count());
}

TEST(WeatherInfluenceCommands, ForceHighPressureAndRainStillUseTheQueuedHooks)
{
    Rig rig;
    EXPECT_TRUE(rig.Force(R"({"action":"high_pressure","cell":3,"intensity":1,"weeks":6})")["queued"].asBool());
    EXPECT_TRUE(rig.Force(R"({"action":"rain","cell":4,"amount":0.5})")["queued"].asBool());
    EXPECT_EQ(3u, rig.stage.QueueCount());
    EXPECT_EQ(0u, rig.Count());
}

// ---- weather-debug AC 13a: a planted storm seeds the anomaly and moisture once, and the low persists -----------------

TEST(WeatherInfluenceCommands, APlantedStormSeedsTheAnomalyOnceAndFindStormsStillSeesTheLowForMoreThanAWeek)
{
    Rig a;
    Rig b;   // untouched control
    ASSERT_TRUE(a.Force(R"({"action":"storm","cell":20,"intensity":1,"weeks":4})")["success"].asBool());
    a.Step(0);
    b.Step(0);
    // Weight at the centre is 1 for every falloff: -0.3 x strength 1 (max_strength) is seeded into the carried anomaly. The same
    // step then transports and decays it, so the committed centre value is a little shallower than the seed.
    const float dip = a.AnomalyAt(20) - b.AnomalyAt(20);
    EXPECT_LT(dip, -0.2f);
    EXPECT_GT(dip, -0.3f - 1e-4f);
    EXPECT_GT(a.MoistureAt(20), b.MoistureAt(20));   // the impulse's moisture, once
    const float seeded = a.AnomalyAt(20);
    EXPECT_GE(a.StormCount(), 1u) << "the low shows right after the first step";
    a.Step(7);
    b.Step(7);
    // Not re-seeded: the carried low is no deeper than after step one.
    EXPECT_GE(a.AnomalyAt(20), seeded - 1e-4f);
    EXPECT_GE(a.StormCount(), 1u) << "still reported a week later: the carried anomaly keeps the low (more than one week)";
}

// ---- Task 2c: cow.weather.records {list|reload} for the influence kinds file (AC 54-56) -------------------------------

namespace
{
using Dia::Observation::Health::HealthStatus;

bool SameCommitted(const Rig& x, const Rig& y)
{
    const CoW::Weather::WeatherSnapshot a = x.stage.GetSnapshot();
    const CoW::Weather::WeatherSnapshot b = y.stage.GetSnapshot();
    return a.fields != nullptr && b.fields != nullptr && WT::SameFields(*a.fields, *b.fields);
}
}  // namespace

TEST(WeatherInfluenceRecords, ListReturnsEveryKindId)
{
    Rig rig;
    ASSERT_TRUE(rig.loaded);
    const Json::Value r = rig.Records(R"({"action":"list"})");
    ASSERT_TRUE(r["success"].asBool()) << r.toStyledString();
    ASSERT_EQ(3u, r["records"].size());
    std::set<std::string> ids;
    for (const Json::Value& v : r["records"]) { ids.insert(v.asString()); }
    EXPECT_EQ((std::set<std::string>{ "storm", "warmer", "wetter" }), ids);
}

TEST(WeatherInfluenceRecords, ReloadIsQueuedAndAppliedAtTheNextCapture)
{
    Rig rig;
    rig.kindsData.text = kKindsSixData;
    const Json::Value r = rig.Records(R"({"action":"reload"})");
    ASSERT_TRUE(r["success"].asBool()) << r.toStyledString();
    EXPECT_TRUE(r["queued"].asBool());
    EXPECT_EQ(1u, rig.stage.QueueCount());
    EXPECT_EQ(3u, rig.stage.GetInfluenceCatalogue().Count()) << "nothing applies before Capture";
    rig.Step(0);
    EXPECT_EQ(0u, rig.stage.QueueCount());
    EXPECT_EQ(4u, rig.stage.GetInfluenceCatalogue().Count());
    EXPECT_NE(HealthStatus::kFailing, rig.stage.GetHealth().status);   // Degraded (fallback baseline) is the rig norm
}

TEST(WeatherInfluenceRecords, ANewKindInTheFileIsDataOnlyAddSucceedsAndEvaluates)
{
    Rig a;
    Rig b;
    ASSERT_TRUE(SameCommitted(a, b));
    EXPECT_FALSE(a.stage.AddInfluence(WT::MakeCircleDesc("heat_wave", 20, 3, 0.9f, 4)).Ok()) << "unknown before the reload";
    a.kindsData.text = kKindsSixData;
    ASSERT_TRUE(a.Records(R"({"action":"reload"})")["success"].asBool());
    a.Step(0);
    b.Step(0);
    ASSERT_TRUE(SameCommitted(a, b));
    ASSERT_TRUE(a.stage.AddInfluence(WT::MakeCircleDesc("heat_wave", 20, 3, 0.9f, 4)).Ok());
    for (uint64_t day = 1; day <= 3; ++day) { a.Step(day); b.Step(day); }
    Infos list;
    a.List(list);
    ASSERT_EQ(1u, list.Size());
    EXPECT_GE(list[0].weeksApplied, 1u);
    EXPECT_FALSE(SameCommitted(a, b)) << "the new kind changed the committed weather, with no code change";
}

TEST(WeatherInfluenceRecords, ABadReloadKeepsTheOldCatalogueFailsNamingFileRecordFieldAndAGoodReloadRecovers)
{
    Rig rig;
    rig.kindsData.text = kKindsBadData;
    ASSERT_TRUE(rig.Records(R"({"action":"reload"})")["success"].asBool());
    rig.Step(0);
    EXPECT_EQ(HealthStatus::kFailing, rig.stage.GetHealth().status);
    EXPECT_FALSE(rig.stage.IsReady());
    EXPECT_EQ(3u, rig.stage.GetInfluenceCatalogue().Count()) << "the old catalogue is kept";
    EXPECT_NE(nullptr, rig.stage.GetInfluenceCatalogue().Find(Dia::Core::StringCRC("warmer")));
    const std::string text = rig.stage.LastInfluenceKindsError();
    EXPECT_NE(std::string::npos, text.find("influence_kinds.json")) << text;
    EXPECT_NE(std::string::npos, text.find("storm")) << text;
    EXPECT_NE(std::string::npos, text.find("mode")) << text;
    EXPECT_FALSE(rig.stage.AddInfluence(WT::MakeCircleDesc("warmer", 20, 3)).Ok()) << "not ready while Failing";

    rig.kindsData.text = kKindsData;   // fix the file; a good reload recovers
    ASSERT_TRUE(rig.Records(R"({"action":"reload"})")["success"].asBool()) << "a reload is accepted while Failing";
    rig.Step(1);
    EXPECT_NE(HealthStatus::kFailing, rig.stage.GetHealth().status);   // Degraded (fallback baseline) is the rig norm
    EXPECT_TRUE(rig.stage.IsReady());
    EXPECT_TRUE(rig.stage.AddInfluence(WT::MakeCircleDesc("warmer", 20, 3)).Ok());
    EXPECT_STREQ("", rig.stage.LastInfluenceKindsError().c_str());
}

TEST(WeatherInfluenceRecords, AReloadRemovingAKindInUseFailsNamingKindAndIdsAndKeepsTheCatalogue)
{
    Rig rig;
    const auto first = rig.stage.AddInfluence(WT::MakeCircleDesc("warmer", 20, 3, 0.5f, 6));
    const auto second = rig.stage.AddInfluence(WT::MakeCircleDesc("warmer", 30, 3, 0.5f, 6));
    ASSERT_TRUE(first.Ok() && second.Ok());
    rig.kindsData.text = kKindsNoWarmerData;
    ASSERT_TRUE(rig.Records(R"({"action":"reload"})")["success"].asBool());
    rig.Step(0);
    EXPECT_EQ(HealthStatus::kFailing, rig.stage.GetHealth().status);
    EXPECT_FALSE(rig.stage.IsReady());
    EXPECT_EQ(3u, rig.stage.GetInfluenceCatalogue().Count());
    EXPECT_NE(nullptr, rig.stage.GetInfluenceCatalogue().Find(Dia::Core::StringCRC("warmer")));
    EXPECT_EQ(2u, rig.Count()) << "the live influences are untouched";
    const std::string text = rig.stage.LastInfluenceKindsError();
    EXPECT_NE(std::string::npos, text.find("warmer")) << text;
    EXPECT_NE(std::string::npos, text.find(std::to_string(first.id))) << text;
    EXPECT_NE(std::string::npos, text.find(std::to_string(second.id))) << text;
    // Restoring the file recovers, and the influences keep evaluating.
    rig.kindsData.text = kKindsData;
    ASSERT_TRUE(rig.Records(R"({"action":"reload"})")["success"].asBool());
    rig.Step(1);
    EXPECT_NE(HealthStatus::kFailing, rig.stage.GetHealth().status);   // Degraded (fallback baseline) is the rig norm
    EXPECT_EQ(2u, rig.Count());
}

TEST(WeatherInfluenceRecords, AReloadOfUnusedKindsRejectsNewAddsOfARemovedKindAndLiveEntriesKeepTheirLatchedRows)
{
    Rig a;
    Rig b;   // control: never reloads
    ASSERT_TRUE(a.stage.AddInfluence(WT::MakeCircleDesc("warmer", 20, 3, 0.9f, 6)).Ok());
    ASSERT_TRUE(b.stage.AddInfluence(WT::MakeCircleDesc("warmer", 20, 3, 0.9f, 6)).Ok());
    // wetter is removed (unused) and the warmer row changes (0.1 to 0.4): the live warmer keeps its latched 0.1.
    a.kindsData.text = kKindsNoWetterData;
    ASSERT_TRUE(a.Records(R"({"action":"reload"})")["success"].asBool());
    for (uint64_t day = 0; day < 3; ++day) { a.Step(day); b.Step(day); }
    EXPECT_NE(HealthStatus::kFailing, a.stage.GetHealth().status);
    EXPECT_EQ(2u, a.stage.GetInfluenceCatalogue().Count());
    EXPECT_FALSE(a.stage.AddInfluence(WT::MakeCircleDesc("wetter", 20, 3)).Ok()) << "a removed kind is refused";
    EXPECT_TRUE(SameCommitted(a, b)) << "the live entry evaluates from its latched numbers, not the reloaded row";
}

TEST(WeatherInfluenceRecords, AnUnknownActionIsAnErrorReply)
{
    Rig rig;
    EXPECT_FALSE(rig.Records(R"({"action":"bogus"})")["success"].asBool());
}
