// A4 weather-save row 16a / climate-cycles AC 34-36: the climate block in the weather save, through the real WeatherStage and the
// real WeatherSaveParticipant with real JSON text. Cycle phases are written at Capture time, validated before anything mutates,
// and applied when the stage next binds its ClimateCycles (a restored sim re-initialises them, so the load stashes the block).
#include <gtest/gtest.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

#include <DiaCellLayers/Testing/LogCapture.h>
#include <DiaParallelExecutor/SerialExecutor.h>
#include <DiaSaveGame/LoadContext.h>
#include <DiaSaveGame/SaveContext.h>
#include <DiaValueSchema/ValueSchemaLoader.h>
#include <DiaValueSchema/ValueSchemaRegistry.h>
#include <DraoiHexWorldWeather/ClimateCycleFile.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>
#include <Modules/Weather/WeatherSaveParticipant.h>
#include <Shared/Weather/WeatherPreset.h>
#include <Shared/Weather/WeatherSaveFields.h>
#include <Shared/Weather/WeatherStage.h>

#include "WeatherParamTestKit.h"
#include "WeatherTestWorld.h"

namespace
{
namespace WT = Draoi::HexWorld::Weather::Testing;
using namespace Draoi::HexWorld::Weather;
using CoW::Weather::CycleChange;
using CoW::Weather::CycleChangeKind;
using Dia::Core::StringCRC;
using WeatherParamKit::DumpJson;
using WeatherParamKit::ParseJson;
typedef Dia::CellLayers::Testing::LogCapture Log;

constexpr uint64_t kSeed = 42;

std::string ReadShipped(const char* rel)
{
    std::error_code ec;
    std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
    while (!dir.empty())
    {
        const std::filesystem::path candidate = dir / rel;
        if (std::filesystem::is_regular_file(candidate, ec))
        {
            std::ifstream in(candidate, std::ios::binary);
            std::stringstream ss;
            ss << in.rdbuf();
            return ss.str();
        }
        const std::filesystem::path parent = dir.parent_path();
        if (parent == dir) { break; }
        dir = parent;
    }
    ADD_FAILURE() << "not found: " << rel;
    return std::string();
}

const std::string& ClimateData()
{
    static const std::string t = ReadShipped("Cluiche/Assets/CoW/Global/Weather/climate_cycles.json");
    return t;
}
const std::string& ClimateSidecar()
{
    static const std::string t = ReadShipped("Cluiche/Assets/CoW/Global/Weather/climate_cycles.schema.json");
    return t;
}
std::string Mutated(const std::function<void(Json::Value&)>& edit)
{
    Json::Value d = ParseJson(ClimateData());
    edit(d);
    return DumpJson(d);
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
    bool GetWorld(CoW::WorldStep::WorldView& view, WeatherTerrain& terrain) override
    {
        WT::HexTerrainOptions o;
        o.waterColumns = 2;
        o.latitudeRamp = true;
        WeatherTestWorld::CopyTerrain(WT::MakeHexTerrain(8, 6, o), terrain);
        view.present = true;
        view.width = 8;
        view.height = 6;
        view.seed = kSeed;
        return true;
    }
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

// One weather stage + participant. `seeded` picks the start spec: a different start on each side proves the load, not the
// start spec, supplies the phases.
struct Rig
{
    explicit Rig(bool seeded, const std::string& data = ClimateData()) : cycleData(data), cycleSidecar(ClimateSidecar()), participant(stage)
    {
        EXPECT_TRUE(PublishSidecar(layers, ReadShipped("Cluiche/Assets/CoW/Global/Weather/weather_layers.schema.json")));
        Draoi::HexWorld::SaveError err;
        EXPECT_TRUE(participant.ConfigureSchema(layers, err)) << err.field.AsCStr();
        stage.SetWorldSource(&source);
        stage.SetRegistry(&WT::TestRegistry());
        stage.SetParameters(WT::MakeTestParams());
        stage.SetSpinupWeeks(4);
        stage.SetLaunchMode(CoW::Weather::WeatherStage::LaunchMode::kSynchronous);
        stage.SetGenerationHold(&hold);
        EXPECT_EQ(ClimateCycleLoadStatus::Loaded, stage.LoadClimateCycles(cycleData, cycleSidecar, "climate_cycles.json"));
        if (seeded)
        {
            ClimateConfig config;
            ClimateCycleError cerr;
            EXPECT_TRUE(ParseClimateConfig(ParseJson("{\"file\":\"c.json\",\"start\":\"seeded\"}"), config, cerr));
            stage.SetClimateConfig(config);
        }
        stage.Start();
        stage.NotifySubscribed();
    }
    ~Rig() { stage.Stop(); }

    void Announce(uint32_t revision) { stage.OnWorldComplete(revision); stage.Update(); }
    void Capture(uint32_t week) { stage.Capture(static_cast<Dia::DeferredStep::StepKey>(week * 7)); }
    void Step(uint32_t week) { Capture(week); stage.Run(exec); stage.Commit(); }
    void RunInFlight(uint32_t week) { Capture(week); stage.Run(exec); }
    void Pin(const char* id, uint32_t value)
    {
        CycleChange c;
        c.kind = CycleChangeKind::Pin;
        c.id = StringCRC(id);
        c.value = value;
        EXPECT_TRUE(stage.QueueCycleChange(c));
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
        ctx.BeginObject(StringCRC("stage_0"));
        stage.SerializePending(ctx);
        ctx.EndObject();
        return Reparse(ctx.Root());
    }
    bool Validate(const Json::Value& record)
    {
        Dia::SaveGame::LoadContext ctx(record);
        return participant.Validate(ctx);
    }
    bool Load(const Json::Value& record)
    {
        if (!Validate(record)) { return false; }
        Dia::SaveGame::LoadContext ctx(record);
        participant.Deserialize(ctx);
        return true;
    }
    void LoadPending(const Json::Value& save)
    {
        Dia::SaveGame::LoadContext vctx(save);
        ASSERT_TRUE(vctx.BeginObject(StringCRC("stage_0")));
        ASSERT_TRUE(stage.ValidatePending(vctx));
        vctx.EndObject();
        Dia::SaveGame::LoadContext ctx(save);
        ASSERT_TRUE(ctx.BeginObject(StringCRC("stage_0")));
        stage.DeserializePending(ctx);
        ctx.EndObject();
    }
    ClimatePhaseState PhaseOf(const char* id) const
    {
        const ClimateCycles& c = stage.GetClimate();
        for (uint32_t i = 0; i < c.GetCycleCount(); ++i)
        {
            if (c.GetPhaseState(i).id == StringCRC(id)) { return c.GetPhaseState(i); }
        }
        ADD_FAILURE() << "no cycle " << id;
        return ClimatePhaseState();
    }

    World source;
    NullHold hold;
    Dia::ValueSchema::ValueSchemaRegistry layers;
    TextSource cycleData;
    TextSource cycleSidecar;
    CoW::Weather::WeatherStage stage;
    CoW::Weather::WeatherSaveParticipant participant;
    Dia::ParallelExecutor::SerialExecutor exec;
};

uint32_t BitsOf(float f) { uint32_t u; std::memcpy(&u, &f, sizeof(u)); return u; }

// The committed fields as bits.
std::vector<uint32_t> Take(Rig& r)
{
    std::vector<uint32_t> s;
    const WeatherSimulation* sim = r.stage.ReadableSim();
    const float* ptrs[CoW::Weather::kWeatherSaveFieldCount];
    CoW::Weather::WeatherFieldPointers(sim->Fields(), ptrs);
    for (uint32_t f = 0; f < CoW::Weather::kWeatherSaveFieldCount; ++f)
    {
        for (uint32_t c = 0; c < sim->Fields().CellCount(); ++c) { s.push_back(BitsOf(ptrs[f][c])); }
    }
    return s;
}

void Continue(Rig& r, uint32_t firstWeek, uint32_t weeks)
{
    for (uint32_t w = firstWeek; w < firstWeek + weeks; ++w) { r.Step(w); }
}

// Shared history: a seeded start, three steps, a pin queued for the fourth.
void BuildHistory(Rig& r)
{
    r.Announce(5);
    r.Step(1);
    r.Step(2);
    r.Step(3);
    r.Pin("oscillation_4y", 300);
    r.Step(4);
}

const uint32_t kContinueTo[] = { 1, 13, 52 };
}

// AC 23 / 34: the block carries the seeded phases and a pin through real JSON text; a stage with a different start continues bit-identically.
TEST(WeatherClimateSave, SeededStartAndPinRoundTripThroughTextAndTheContinuedRunIsBitIdentical)
{
    Rig a(true);
    BuildHistory(a);
    const Json::Value record = a.Record();
    ASSERT_TRUE(record.isMember("climate"));
    const Json::Value& block = record["climate"];
    EXPECT_FALSE(block.isMember("version"));
    ASSERT_EQ(2u, block["cycles"].size());
    EXPECT_EQ(a.stage.ClimateCyclesHash(), block["cycles_hash"].asUInt64());
    EXPECT_EQ(300u, block["cycles"][0]["pinned_phase_days"].asUInt());
    EXPECT_FALSE(block["cycles"][1].isMember("pinned_phase_days"));

    Rig b(false);   // the warm default start, not the seeded one
    b.Announce(5);
    {
        Log log("WTH");
        ASSERT_TRUE(b.Load(record));
        b.Step(5);   // the first Capture binds the climate and applies the saved block
        EXPECT_EQ(0u, log.Warnings());
        EXPECT_EQ(0u, log.Errors());
    }
    EXPECT_TRUE(b.PhaseOf("oscillation_4y").pinned);
    EXPECT_EQ(300u, b.PhaseOf("oscillation_4y").pinnedPhaseDays);
    EXPECT_EQ(a.PhaseOf("ice_age_40y").phaseDays, b.PhaseOf("ice_age_40y").phaseDays);
    EXPECT_NE(0u, a.PhaseOf("ice_age_40y").phaseDays) << "the seeded start must differ from the warm one for this test to bite";

    a.Step(5);
    EXPECT_TRUE(Take(a) == Take(b));
    uint32_t done = 0;
    for (uint32_t target : kContinueTo)
    {
        Continue(a, 6 + done, target - done);
        Continue(b, 6 + done, target - done);
        done = target;
        EXPECT_TRUE(Take(a) == Take(b)) << "after " << target << " weeks";
    }
}

// A load with no Capture since, saved again, carries the same block (the stash is the truth until the climate binds).
TEST(WeatherClimateSave, ALoadedBlockIsSavedAgainUnchangedBeforeTheFirstCapture)
{
    Rig a(true);
    BuildHistory(a);
    const Json::Value record = a.Record();
    Rig b(false);
    b.Announce(5);
    ASSERT_TRUE(b.Load(record));
    EXPECT_EQ(DumpJson(record["climate"]), DumpJson(b.Record()["climate"]));
}

// AC 35: a hash mismatch warns once and keeps the saved phases.
TEST(WeatherClimateSave, ACyclesHashMismatchLogsOneWarningAndKeepsTheSavedPhases)
{
    Rig a(true);
    BuildHistory(a);
    const Json::Value record = a.Record();

    Rig b(false, Mutated([](Json::Value& d) { d["climate_cycles"][0]["amplitude"]["temperature"] = 0.05; }));
    b.Announce(5);
    Log log("WTH");
    ASSERT_TRUE(b.Load(record));
    b.Step(5);
    EXPECT_EQ(1u, log.Warnings("cycles_hash"));
    EXPECT_EQ(1u, log.Warnings());
    EXPECT_EQ(300u, b.PhaseOf("oscillation_4y").pinnedPhaseDays);
    EXPECT_EQ(a.PhaseOf("ice_age_40y").phaseDays, b.PhaseOf("ice_age_40y").phaseDays);
}

// AC 35: a saved id missing from the file is dropped and counted; the other cycle keeps its saved phase.
TEST(WeatherClimateSave, ASavedIdMissingFromTheFileIsDroppedWithOneCountedWarning)
{
    Rig a(true);
    BuildHistory(a);
    const Json::Value record = a.Record();

    Rig b(false, Mutated([](Json::Value& d) {
        Json::Value kept(Json::arrayValue);
        kept.append(d["climate_cycles"][1]);
        d["climate_cycles"] = kept;
    }));
    b.Announce(5);
    Log log("WTH");
    ASSERT_TRUE(b.Load(record));
    b.Step(5);
    EXPECT_EQ(1u, log.Warnings("dropped 1 cycle id"));
    EXPECT_EQ(1u, b.stage.GetClimate().GetCycleCount());
    EXPECT_EQ(a.PhaseOf("ice_age_40y").phaseDays, b.PhaseOf("ice_age_40y").phaseDays);
}

// AC 35: a file cycle missing from the save keeps its start-spec phase.
TEST(WeatherClimateSave, AFileCycleMissingFromTheSaveKeepsItsStartSpecPhase)
{
    Rig a(true, Mutated([](Json::Value& d) {
        Json::Value kept(Json::arrayValue);
        kept.append(d["climate_cycles"][0]);
        d["climate_cycles"] = kept;
    }));
    BuildHistory(a);
    const Json::Value record = a.Record();
    ASSERT_EQ(1u, record["climate"]["cycles"].size());

    Rig b(false);   // two cycles; the warm start puts ice_age_40y at phase 0
    b.Announce(5);
    ASSERT_TRUE(b.Load(record));
    b.Step(5);
    EXPECT_EQ(300u, b.PhaseOf("oscillation_4y").pinnedPhaseDays);
    EXPECT_EQ(0u, b.PhaseOf("ice_age_40y").phaseDays);
    EXPECT_TRUE(b.PhaseOf("ice_age_40y").enabled);
}

// An absent block restores as no active cycles, with no warning.
TEST(WeatherClimateSave, AnAbsentBlockRestoresAsNoActiveCyclesWithoutAWarning)
{
    Rig a(true);
    BuildHistory(a);
    Json::Value record = a.Record();
    record.removeMember("climate");
    Rig b(true);
    b.Announce(5);
    Log log("WTH");
    ASSERT_TRUE(b.Load(record));
    b.Step(5);
    EXPECT_EQ(0u, log.Warnings());
    EXPECT_FALSE(b.PhaseOf("oscillation_4y").enabled);
    EXPECT_FALSE(b.PhaseOf("ice_age_40y").enabled);
}

// A defective block is rejected by Validate, naming the key, before anything mutates.
TEST(WeatherClimateSave, ADefectiveBlockIsRejectedNamingTheKey)
{
    Rig a(true);
    BuildHistory(a);
    Json::Value record = a.Record();
    record["climate"]["cycles"][1]["phase_days"] = "soon";
    Rig b(true);
    b.Announce(5);
    Log log("WTH");
    EXPECT_FALSE(b.Validate(record));
    EXPECT_EQ(1u, log.Errors("climate.cycles[1].phase_days"));
}

// AC 36: a save with a step in flight restores and continues bit-identically to the uninterrupted run.
TEST(WeatherClimateSave, AMidStepSaveRestoresAndContinuesBitIdentically)
{
    Rig a(true);
    BuildHistory(a);
    a.RunInFlight(5);
    const Json::Value record = a.Record();
    const Json::Value pending = a.PendingSave();
    ASSERT_TRUE(pending["stage_0"]["valid"].asBool());
    a.stage.Commit();

    Rig b(false);
    b.Announce(5);
    ASSERT_TRUE(b.Load(record));
    b.LoadPending(pending);
    ASSERT_TRUE(b.stage.IsReady());
    b.stage.Commit();
    EXPECT_TRUE(Take(a) == Take(b)) << "the apply-time commit";
    uint32_t done = 0;
    for (uint32_t target : kContinueTo)
    {
        Continue(a, 6 + done, target - done);
        Continue(b, 6 + done, target - done);
        done = target;
        EXPECT_TRUE(Take(a) == Take(b)) << "after " << target << " weeks";
    }
}

// ---- Preset climate block (presets row 10a, climate-cycles AC 21/32/33), through the real stage queue ----
namespace
{
std::string PresetText(const std::string& climate)
{
    return std::string("{\"format\":\"draoi.weather_preset\",\"version\":1,\"name\":\"clim\",\"season\":\"Winter\","
                       "\"selectors\":{\"water\":{\"op\":\"!=\",\"slot\":\"terrain\",\"field\":\"water_source\",\"value\":0}},"
                       "\"fills\":[{\"field\":\"moisture\",\"value\":0.9,\"where\":\"water\"}],\"forcings\":[]")
           + (climate.empty() ? "" : ",\"climate\":" + climate) + "}";
}

void QueueClimatePreset(Rig& r, const std::string& climate)
{
    Json::Value json;
    Json::Reader reader;
    ASSERT_TRUE(reader.parse(PresetText(climate), json));
    CoW::Weather::WeatherPreset preset;
    Draoi::HexWorld::Weather::PresetError perr;
    ASSERT_TRUE(Draoi::HexWorld::Weather::LoadWeatherPreset(json, preset, perr)) << perr.key.AsCStr() << ": " << perr.reason.AsCStr();
    ASSERT_TRUE(r.stage.QueuePreset(std::move(preset)));
}
}

// AC 32: a preset without the block leaves every cycle disabled, whatever ran before (here a pin and the enabled defaults).
TEST(WeatherPresetClimate, PresetWithoutBlockDisablesEveryCycleAtTheNextCapture)
{
    Rig a(false);
    a.Announce(5);
    a.Step(1);
    a.Pin("oscillation_4y", 300);
    a.Step(2);
    ASSERT_TRUE(a.PhaseOf("oscillation_4y").enabled);
    ASSERT_TRUE(a.PhaseOf("oscillation_4y").pinned);
    ASSERT_TRUE(a.PhaseOf("ice_age_40y").enabled);

    QueueClimatePreset(a, "");
    EXPECT_TRUE(a.PhaseOf("ice_age_40y").enabled) << "queued, not yet applied";
    Log log("WTH");
    a.Step(3);
    EXPECT_EQ(1u, log.Count(Log::Level::kInfo, "preset 'clim' applied"));
    EXPECT_FALSE(a.PhaseOf("oscillation_4y").enabled);
    EXPECT_FALSE(a.PhaseOf("ice_age_40y").enabled);
}

// AC 33: the block disables one cycle and pins another; the pin beats the config start spec (seeded) and the phases stay the config's (AC 21).
TEST(WeatherPresetClimate, BlockDisablesAndPinsAndTheSeededConfigPhasesSurvive)
{
    Rig a(true);
    a.Announce(5);
    a.Step(1);
    const uint32_t seededPhase = a.PhaseOf("ice_age_40y").phaseDays;
    ASSERT_NE(0u, seededPhase);
    QueueClimatePreset(a, R"({"cycles":{"oscillation_4y":{"enabled":false},"ice_age_40y":{"pinned_phase_days":3640}}})");
    a.Step(2);
    EXPECT_FALSE(a.PhaseOf("oscillation_4y").enabled);
    EXPECT_TRUE(a.PhaseOf("ice_age_40y").enabled);
    EXPECT_TRUE(a.PhaseOf("ice_age_40y").pinned);
    EXPECT_EQ(3640u, a.PhaseOf("ice_age_40y").pinnedPhaseDays);
    EXPECT_EQ(seededPhase, a.PhaseOf("ice_age_40y").phaseDays);
}

// A preset queued before the first Capture still lands on a bound climate.
TEST(WeatherPresetClimate, PresetQueuedBeforeTheFirstCaptureBindsThenApplies)
{
    Rig a(false);
    a.Announce(5);
    QueueClimatePreset(a, R"({"cycles":{"ice_age_40y":{"pinned_phase_days":10}}})");
    a.Step(1);
    EXPECT_FALSE(a.PhaseOf("oscillation_4y").enabled);
    EXPECT_TRUE(a.PhaseOf("ice_age_40y").enabled);
    EXPECT_EQ(10u, a.PhaseOf("ice_age_40y").pinnedPhaseDays);
}

// An unknown cycle id rejects the whole preset: one Error, nothing changes (fields, cycles, book).
TEST(WeatherPresetClimate, UnknownCycleIdRejectsThePresetAndChangesNothing)
{
    Rig a(false);
    a.Announce(5);
    a.Step(1);
    a.Pin("oscillation_4y", 300);
    a.Step(2);
    const std::vector<uint32_t> before = Take(a);
    QueueClimatePreset(a, R"({"cycles":{"ice_age_40y":{"enabled":false},"not_a_cycle":{}}})");
    Log log("WTH");
    a.Capture(3);   // the preset applies at this Capture; stop before Run so the fields are the committed ones
    EXPECT_EQ(1u, log.Count(Log::Level::kError, "not_a_cycle"));
    EXPECT_EQ(0u, log.Count(Log::Level::kInfo, "preset 'clim' applied"));
    EXPECT_TRUE(a.PhaseOf("ice_age_40y").enabled);
    EXPECT_TRUE(a.PhaseOf("oscillation_4y").pinned);
    EXPECT_TRUE(before == Take(a));
    a.stage.Run(a.exec);
    a.stage.Commit();
}
