// A4 weather-influence Task 17b: the influence book in the weather save (ACs 39-43) and the preset-load clear (AC 32),
// through the real WeatherStage and the real WeatherSaveParticipant with real JSON text. The influence block rides in
// the committed record; a mid-step save restores in-flight entries as in flight and the pending blob needs nothing extra.
#include <gtest/gtest.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <DiaCellLayers/Testing/LogCapture.h>
#include <DiaParallelExecutor/SerialExecutor.h>
#include <DiaSaveGame/LoadContext.h>
#include <DiaSaveGame/SaveContext.h>
#include <DiaValueSchema/ValueSchemaLoader.h>
#include <DiaValueSchema/ValueSchemaRegistry.h>
#include <DraoiHexWorldWeather/Testing/InfluenceTestHelpers.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>
#include <DraoiHexWorldWeather/WeatherPreset.h>
#include <Modules/Weather/WeatherSaveParticipant.h>
#include <Shared/CoWCalendar.h>
#include <Shared/Weather/WeatherSaveFields.h>
#include <Shared/Weather/WeatherStage.h>

#include "WeatherTestWorld.h"

namespace
{
namespace WT = Draoi::HexWorld::Weather::Testing;
using Draoi::HexWorld::Weather::InfluenceInfo;
using Draoi::HexWorld::Weather::InfluenceState;
typedef Dia::CellLayers::Testing::LogCapture Log;

const char* kLayersSidecarPath = "Cluiche/Assets/CoW/Global/Weather/weather_layers.schema.json";

std::string ReadShippedSidecar()
{
    std::error_code ec;
    std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
    while (!dir.empty())
    {
        const std::filesystem::path candidate = dir / kLayersSidecarPath;
        if (std::filesystem::is_regular_file(candidate, ec))
        {
            std::ifstream in(candidate, std::ios::binary);
            std::stringstream ss;
            ss << in.rdbuf();
            return ss.str();
        }
        const std::filesystem::path parent = dir.parent_path();
        if (parent == dir) break;
        dir = parent;
    }
    ADD_FAILURE() << "sidecar not found: " << kLayersSidecarPath;
    return std::string();
}

bool PublishSidecar(Dia::ValueSchema::ValueSchemaRegistry& reg, const std::string& text)
{
    Dia::ValueSchema::LoadResult r = Dia::ValueSchema::ValueSchemaLoader::LoadFromText(text.c_str(), "fixture.json");
    if (!r.mOk) { return false; }
    for (unsigned i = 0; i < r.mEntries.Size(); ++i)
    {
        if (reg.Register(r.mEntries[i]) != Dia::ValueSchema::RegisterResult::Ok) { return false; }
    }
    reg.Publish();
    return true;
}

class World : public CoW::Weather::IWeatherWorldSource
{
public:
    bool GetWorld(CoW::WorldStep::WorldView& view, Draoi::HexWorld::Weather::WeatherTerrain& terrain) override
    {
        WT::HexTerrainOptions o;
        o.waterColumns = 2;
        o.latitudeRamp = true;
        WeatherTestWorld::CopyTerrain(WT::MakeHexTerrain(columns, rows, o), terrain);
        view.present = true;
        view.width = columns;
        view.height = rows;
        return true;
    }
    uint32_t columns = 8;
    uint32_t rows = 6;
};

struct NullHold : public CoW::WorldStep::IGenerationHold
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
const char* kKindsSidecar =
    "{\"format\":\"dia.value_schema\",\"version\":1,\"for\":\"draoi.weather_influence_kinds\",\"entries\":["
    "{\"key\":\"kinds[].pressure\",\"min\":-0.5,\"max\":0.5,\"default\":0.0},"
    "{\"key\":\"kinds[].temperature\",\"min\":-0.5,\"max\":0.5,\"default\":0.0},"
    "{\"key\":\"kinds[].moisture\",\"min\":-0.5,\"max\":0.5,\"default\":0.0},"
    "{\"key\":\"kinds[].water\",\"min\":-1.0,\"max\":1.0,\"default\":0.0}]}";

// One weather stage + participant (no module, no SaveManager).
struct Rig
{
    explicit Rig(uint32_t columns = 8, uint32_t rows = 6) : participant(stage)
    {
        source.columns = columns;
        source.rows = rows;
        EXPECT_TRUE(PublishSidecar(layers, ReadShippedSidecar()));
        Draoi::HexWorld::SaveError err;
        EXPECT_TRUE(participant.ConfigureSchema(layers, err)) << err.field.AsCStr();
        stage.SetWorldSource(&source);
        stage.SetRegistry(&WT::TestRegistry());
        stage.SetParameters(WT::MakeTestParams());
        stage.SetSpinupWeeks(4);
        stage.SetLaunchMode(CoW::Weather::WeatherStage::LaunchMode::kSynchronous);
        stage.SetGenerationHold(&hold);
        TextSource data(kKindsData), sidecar(kKindsSidecar);
        EXPECT_TRUE(stage.LoadInfluenceKinds(data, sidecar, "influence_kinds.json"));
        stage.Start();
        stage.NotifySubscribed();
    }
    ~Rig() { stage.Stop(); }

    void Announce(uint32_t revision) { stage.OnWorldComplete(revision); stage.Update(); }
    void Capture(uint32_t week) { stage.Capture(static_cast<Dia::DeferredStep::StepKey>(week * 7)); }
    void Step(uint32_t week) { Capture(week); stage.Run(exec); stage.Commit(); }
    void RunInFlight(uint32_t week) { Capture(week); stage.Run(exec); }

    uint32_t Add(const char* kind, uint32_t centre, uint16_t radius, float strength, uint16_t lifetime)
    {
        const auto r = stage.AddInfluence(WT::MakeCircleDesc(kind, centre, radius, strength, lifetime));
        EXPECT_TRUE(r.Ok());
        return r.id;
    }

    static Json::Value Reparse(const Json::Value& value)
    {
        const std::string text = Draoi::HexWorld::Serialize(value);
        Json::Value parsed;
        Json::Reader reader;
        EXPECT_TRUE(reader.parse(text, parsed));
        return parsed;
    }
    Json::Value Record()
    {
        Dia::SaveGame::SaveContext ctx;
        participant.Serialize(ctx);
        return Reparse(ctx.Root());
    }
    Json::Value PendingSave()
    {
        Dia::SaveGame::SaveContext ctx;
        ctx.BeginObject(Dia::Core::StringCRC("stage_0"));
        stage.SerializePending(ctx);
        ctx.EndObject();
        return Reparse(ctx.Root());
    }
    bool Validate(const Json::Value& record)
    {
        Dia::SaveGame::LoadContext ctx(record);
        return participant.Validate(ctx);
    }
    void Deserialize(const Json::Value& record)
    {
        Dia::SaveGame::LoadContext ctx(record);
        participant.Deserialize(ctx);
    }
    bool Load(const Json::Value& record)
    {
        if (!Validate(record)) { return false; }
        Deserialize(record);
        return true;
    }
    void LoadPending(const Json::Value& save)
    {
        Dia::SaveGame::LoadContext vctx(save);
        ASSERT_TRUE(vctx.BeginObject(Dia::Core::StringCRC("stage_0")));
        ASSERT_TRUE(stage.ValidatePending(vctx));
        vctx.EndObject();
        Dia::SaveGame::LoadContext ctx(save);
        ASSERT_TRUE(ctx.BeginObject(Dia::Core::StringCRC("stage_0")));
        stage.DeserializePending(ctx);
        ctx.EndObject();
    }

    uint32_t Count() const { return stage.GetInfluenceBook().Count(); }

    World source;
    NullHold hold;
    Dia::ValueSchema::ValueSchemaRegistry layers;
    CoW::Weather::WeatherStage stage;
    CoW::Weather::WeatherSaveParticipant participant;
    Dia::ParallelExecutor::SerialExecutor exec;
};

uint32_t BitsOf(float f) { uint32_t u; std::memcpy(&u, &f, sizeof(u)); return u; }

// Everything that must match a never-saved run: committed fields, the book, the A5 hand-off weight.
struct State
{
    std::vector<uint32_t> fields;
    std::vector<uint32_t> book;
    std::vector<uint32_t> influenceWater;
    uint32_t nextId = 0;
    bool operator==(const State& o) const
    {
        return fields == o.fields && book == o.book && influenceWater == o.influenceWater && nextId == o.nextId;
    }
};

State Take(Rig& r)
{
    State s;
    const auto* sim = r.stage.ReadableSim();
    const float* ptrs[CoW::Weather::kWeatherSaveFieldCount];
    CoW::Weather::WeatherFieldPointers(sim->Fields(), ptrs);
    for (uint32_t f = 0; f < CoW::Weather::kWeatherSaveFieldCount; ++f)
    {
        for (uint32_t c = 0; c < sim->Fields().CellCount(); ++c) { s.fields.push_back(BitsOf(ptrs[f][c])); }
    }
    Dia::Core::Containers::DynamicArray<InfluenceInfo> list;
    r.stage.ListInfluences(list);
    for (uint32_t i = 0; i < list.Size(); ++i)
    {
        const InfluenceInfo& e = list[i];
        s.book.push_back(e.id);
        s.book.push_back(static_cast<uint32_t>(std::hash<Dia::Core::StringCRC>()(e.desc.kind)));
        s.book.push_back(e.desc.region.centre);
        s.book.push_back(e.desc.region.radius);
        s.book.push_back(BitsOf(e.desc.strength));
        s.book.push_back(e.desc.lifetimeWeeks);
        s.book.push_back(e.addedDay);
        s.book.push_back(e.weeksApplied);
        s.book.push_back(static_cast<uint32_t>(e.state));
    }
    const auto& water = sim->GetHandoff().influenceWater;
    for (uint32_t c = 0; c < water.Size(); ++c) { s.influenceWater.push_back(BitsOf(water[c])); }
    s.nextId = r.stage.GetInfluenceBook().NextId();
    return s;
}

// The same pre-save history on `r`: two entries applied twice, then a pending one added after the last step.
void BuildHistory(Rig& r)
{
    r.Announce(5);
    r.Add("warmer", 20, 3, 0.9f, 13);
    r.Add("storm", 8, 2, 0.6f, 3);
    r.Step(1);
    r.Step(2);
    r.Add("wetter", 30, 4, 0.7f, 9);   // pending at the save
}

// Adds a fresh influence every 10th week so the book is never empty across a long continuation.
void Continue(Rig& r, uint32_t firstWeek, uint32_t weeks)
{
    for (uint32_t w = firstWeek; w < firstWeek + weeks; ++w)
    {
        if (w % 10 == 0) { r.Add("warmer", 5 + w % 20, 2, 0.5f, 13); }
        r.Step(w);
    }
}

const uint32_t kContinueTo[] = { 1, 13, 52 };
}

// AC 39: committed save with active and pending entries, then load and continue, equals a never-saved run.
TEST(WeatherInfluenceSaveModule, SaveLoadContinueIsBitIdenticalToANeverSavedRunAtOneThirteenAndFiftyTwoWeeks)
{
    Rig a;
    BuildHistory(a);
    ASSERT_EQ(3u, a.Count());
    const Json::Value record = a.Record();
    ASSERT_TRUE(record.isMember("influences"));
    ASSERT_EQ(3u, record["influences"]["items"].size());
    ASSERT_EQ(4u, record["influences"]["next_id"].asUInt());

    Rig b;
    b.Announce(5);
    ASSERT_TRUE(b.Load(record));
    ASSERT_EQ(3u, b.Count());
    // influenceWater is not saved: every checkpoint below is after live steps, which recompute it.

    uint32_t done = 0;
    for (uint32_t target : kContinueTo)
    {
        Continue(a, 3 + done, target - done);
        Continue(b, 3 + done, target - done);
        done = target;
        EXPECT_TRUE(Take(a) == Take(b)) << "after " << target << " weeks";
    }
    EXPECT_FALSE(Take(a).influenceWater.empty());
}

// AC 40: a save taken after Run and before Commit restores in_flight entries as in flight; the apply-time Commit ages them.
TEST(WeatherInfluenceSaveModule, MidStepSaveRestoresInFlightEntriesAndTheApplyTimeCommitAgesThemLikeTheUninterruptedRun)
{
    Rig a;
    BuildHistory(a);   // 3 entries: two active, one pending
    a.RunInFlight(3);  // latches all three
    a.Add("storm", 12, 1, 0.4f, 2);   // pending during the flight
    const Json::Value record = a.Record();
    const Json::Value pending = a.PendingSave();
    ASSERT_TRUE(pending["stage_0"]["valid"].asBool());
    unsigned inFlightSaved = 0;
    for (const Json::Value& item : record["influences"]["items"]) { if (item["in_flight"].asBool()) { ++inFlightSaved; } }
    ASSERT_EQ(3u, inFlightSaved);
    ASSERT_EQ(4u, record["influences"]["items"].size());
    a.stage.Commit();
    const State afterApply = Take(a);

    Rig b;
    b.Announce(5);
    ASSERT_TRUE(b.Load(record));
    b.LoadPending(pending);
    ASSERT_TRUE(b.stage.IsReady());
    {
        Dia::Core::Containers::DynamicArray<InfluenceInfo> list;
        b.stage.ListInfluences(list);
        unsigned flying = 0;
        for (uint32_t i = 0; i < list.Size(); ++i) { if (list[i].state == InfluenceState::InFlight) { ++flying; } }
        EXPECT_EQ(3u, flying) << "in_flight entries are restored as in flight";
    }
    b.stage.Commit();
    State restored = Take(b);
    // influenceWater is not saved: the restored step has no hand-off until the next live step recomputes it.
    restored.influenceWater = afterApply.influenceWater;
    EXPECT_TRUE(afterApply == restored) << "the apply-time Commit ages them like the uninterrupted run";

    uint32_t done = 0;
    for (uint32_t target : kContinueTo)
    {
        Continue(a, 4 + done, target - done);
        Continue(b, 4 + done, target - done);
        done = target;
        EXPECT_TRUE(Take(a) == Take(b)) << "after " << target << " weeks";
    }
}

// AC 41: Validate rejects each defect, names the key and mutates nothing (spot checks through the participant).
TEST(WeatherInfluenceSaveModule, ADefectiveBlockIsRejectedNamingTheKeyAndLeavesTheStageAndBookUntouched)
{
    Rig a;
    BuildHistory(a);
    const Json::Value good = a.Record();

    Rig b;
    b.Announce(5);
    b.Add("warmer", 3, 1, 0.5f, 5);
    b.Step(1);
    const State before = Take(b);

    struct Defect { const char* name; void (*apply)(Json::Value&); const char* key; };
    const Defect defects[] = {
        { "id not below next_id", [](Json::Value& r) { r["influences"]["next_id"] = 2; }, "next_id" },
        { "unknown kind", [](Json::Value& r) { r["influences"]["items"][0u]["kind"] = "nonesuch"; }, "kind" },
        { "weeks_applied reaches lifetime", [](Json::Value& r) { r["influences"]["items"][0u]["weeks_applied"] = 13; }, "weeks_applied" },
        { "block is not an object", [](Json::Value& r) { r["influences"] = "x"; }, "influences" },
        { "centre out of range", [](Json::Value& r) { r["influences"]["items"][0u]["region"]["centre"] = 48; }, "centre" },
    };
    for (const Defect& d : defects)
    {
        Json::Value bad = good;
        d.apply(bad);
        Log log("WTH");
        EXPECT_FALSE(b.Validate(bad)) << d.name;
        EXPECT_GE(log.Errors("influences"), 1u) << d.name;
        EXPECT_GE(log.Errors(d.key), 1u) << d.name << ": the error names the key";
        EXPECT_TRUE(before == Take(b)) << d.name << ": nothing mutated";
        EXPECT_EQ(1u, b.Count()) << d.name;
    }
    EXPECT_TRUE(b.Validate(good));   // and the unmodified record is accepted
}

// AC 42: a dimension mismatch discards the influences with the rest of the weather state.
TEST(WeatherInfluenceSaveModule, ADimensionMismatchDiscardsTheSavedBookWithTheWeatherStateAndWarns)
{
    Rig a;
    BuildHistory(a);
    const Json::Value record = a.Record();
    ASSERT_EQ(3u, record["influences"]["items"].size());

    Rig b(6, 5);   // a different world
    b.Announce(5);
    b.Add("warmer", 3, 1, 0.5f, 5);   // a live influence on this world
    Log log("WTH");
    ASSERT_TRUE(b.Validate(record));
    b.Deserialize(record);
    EXPECT_GE(log.Warnings("do not match the world"), 1u);
    EXPECT_EQ(0u, b.Count()) << "neither the saved influences nor the stale live one survive a discarded load";
    EXPECT_EQ(1u, b.stage.GetInfluenceBook().NextId());
}

// AC 43: next_id is restored, so ids after a load continue the sequence (a removed id is not reused).
TEST(WeatherInfluenceSaveModule, NextIdIsRestoredSoIdsAfterALoadContinueTheSequence)
{
    Rig a;
    a.Announce(5);
    a.Add("warmer", 3, 1, 0.5f, 9);
    a.Add("wetter", 4, 1, 0.5f, 9);
    const uint32_t id3 = a.Add("storm", 5, 1, 0.5f, 9);
    ASSERT_TRUE(a.stage.RemoveInfluence(id3));
    a.Step(1);
    const Json::Value record = a.Record();
    ASSERT_EQ(4u, record["influences"]["next_id"].asUInt());

    Rig b;
    b.Announce(5);
    ASSERT_TRUE(b.Load(record));
    ASSERT_EQ(2u, b.Count());
    EXPECT_EQ(4u, b.stage.GetInfluenceBook().NextId());
    const uint32_t next = b.Add("warmer", 6, 1, 0.5f, 9);
    EXPECT_EQ(4u, next);
    EXPECT_EQ(a.Add("warmer", 6, 1, 0.5f, 9), next);
}

TEST(WeatherInfluenceSaveModule, AnOlderSaveWithNoInfluencesKeyLoadsWithAnEmptyBookAndNoWarnings)
{
    Rig a;
    a.Announce(5);
    a.Step(1);
    Json::Value record = a.Record();
    ASSERT_TRUE(record.isMember("influences"));   // an empty book still writes the block (it carries next_id)
    ASSERT_EQ(0u, record["influences"]["items"].size());
    record.removeMember("influences");

    Rig b;
    b.Announce(5);
    b.Add("warmer", 3, 1, 0.5f, 5);
    Log log("WTH");
    ASSERT_TRUE(b.Load(record));
    EXPECT_EQ(0u, b.Count());
    EXPECT_EQ(0u, log.Warnings());
    EXPECT_EQ(0u, log.Errors());
    EXPECT_TRUE(b.stage.IsReady());
}

// Restore sets the book revision to the current world, so the announce that follows a restore keeps the restored book.
TEST(WeatherInfluenceSaveModule, TheAnnounceAfterARestoreDoesNotClearTheRestoredBook)
{
    Rig a;
    BuildHistory(a);
    const Json::Value record = a.Record();

    Rig b;
    b.Announce(5);
    ASSERT_TRUE(b.Load(record));
    ASSERT_EQ(3u, b.Count());
    b.stage.OnWorldComplete(5);   // the same revision announced again
    EXPECT_EQ(3u, b.Count());

    // Stashed path: the record is loaded before any world exists, the first announce applies it and keeps the book.
    Rig c;
    ASSERT_TRUE(c.Load(record));
    c.Announce(5);
    EXPECT_EQ(3u, c.Count());
    EXPECT_TRUE(Take(c) == Take(a));
}

// AC 32: a preset load clears the book with one Info.
TEST(WeatherInfluenceSaveModule, PresetLoadClearsTheBookWithOneInfo)
{
    Rig a;
    a.Announce(5);
    a.Add("warmer", 3, 1, 0.5f, 9);
    a.Add("storm", 7, 1, 0.5f, 9);
    a.Step(1);
    ASSERT_EQ(2u, a.Count());
    const char* text =
        "{\"format\":\"draoi.weather_preset\",\"version\":1,\"name\":\"wet\",\"season\":\"Winter\","
        "\"selectors\":{\"water\":{\"op\":\"!=\",\"slot\":\"terrain\",\"field\":\"water_source\",\"value\":0}},"
        "\"fills\":[{\"field\":\"moisture\",\"value\":0.9,\"where\":\"water\"}],\"forcings\":[]}";
    Json::Value json;
    Json::Reader reader;
    ASSERT_TRUE(reader.parse(text, json));
    CoW::Weather::WeatherPreset preset;
    Draoi::HexWorld::Weather::PresetError perr;
    ASSERT_TRUE(Draoi::HexWorld::Weather::LoadWeatherPreset(json, preset, perr)) << perr.key.AsCStr() << ": " << perr.reason.AsCStr();
    ASSERT_TRUE(a.stage.QueuePreset(std::move(preset)));
    Log log("WTH");
    a.Step(2);
    EXPECT_EQ(1u, log.Count(Log::Level::kInfo, "preset 'wet' applied"));
    EXPECT_EQ(0u, a.Count());
    EXPECT_EQ(1u, log.Count(Log::Level::kInfo, "influence book cleared"));
}
