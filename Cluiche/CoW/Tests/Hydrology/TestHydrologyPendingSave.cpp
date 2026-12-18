// Hydrology save, Task 16: the stage's pending (in-flight step) blob writer. ACs 20 (writer half), 22 and 24 (writer half),
// through the real HydrologyStage, the real HydrologySaveParticipant and real JSON text. The blob is written inside a nested
// stage_0 object, the way WorldStepModule does it.
#include <gtest/gtest.h>

#include <direct.h>
#include <filesystem>
#include <map>
#include <fstream>
#include <sstream>
#include <string>

#include <DiaSaveGame/LoadContext.h>
#include <DiaSaveGame/SaveContext.h>
#include <DiaValueSchema/ValueSchemaLoader.h>
#include <DiaValueSchema/ValueSchemaRegistry.h>
#include <World/Hydrology/HydrologySaveParticipant.h>

#include "HydrologyStageTestFixture.h"
#include "../WorldStep/WorldStepSaveRig.h"

namespace
{
const char* kPendingSidecarPath = "Cluiche/Assets/CoW/Global/Hydrology/hydro_state.schema.json";

std::string ReadPendingSidecar()
{
    std::error_code ec;
    std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
    while (!dir.empty())
    {
        const std::filesystem::path candidate = dir / kPendingSidecarPath;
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
    ADD_FAILURE() << "sidecar not found: " << kPendingSidecarPath;
    return std::string();
}

void ScriptPendingWeek(FakeView& view, uint32_t week)
{
    for (uint32_t i = 0; i < kN; ++i)
    {
        view.water[i] = 0.05f + 0.04f * static_cast<float>((week + i) % 9);
        view.temp[i] = 0.2f + 0.05f * static_cast<float>((week / 4 + i) % 12);
    }
}

// One hydrology stage with its participant (no module, no SaveManager).
struct PendWorld
{
    PendWorld() : participant(stage)
    {
        stage.SetWorldSource(&source);
        stage.SetRegistry(&T::ShippedBiomeRegistry());
        stage.SetParametersForTest(params);
        stage.SetGenerationHold(&hold);
        stage.SetLaunchMode(HydrologyStage::LaunchMode::kSynchronous);
        stage.SetWeatherView(&view);
        stage.SetPublishSeam([this](uint64_t week) { published.push_back(week); });
        Dia::ValueSchema::LoadResult r = Dia::ValueSchema::ValueSchemaLoader::LoadFromText(ReadPendingSidecar().c_str(), "fixture.json");
        EXPECT_TRUE(r.mOk);
        for (unsigned i = 0; i < r.mEntries.Size(); ++i)
        {
            EXPECT_EQ(Dia::ValueSchema::RegisterResult::Ok, schema.Register(r.mEntries[i]));
        }
        schema.Publish();
        Draoi::HexWorld::SaveError err;
        EXPECT_TRUE(participant.ConfigureSchema(schema, err)) << err.field.AsCStr();
        stage.Start();
        stage.NotifySubscribed();
    }
    ~PendWorld() { stage.Stop(); }

    void Announce(uint32_t revision)
    {
        stage.OnWorldComplete(revision);
        stage.Update();
    }
    void CommitWeeks(uint32_t firstWeek, uint32_t count)
    {
        Dia::ParallelExecutor::SerialExecutor executor;
        for (uint32_t i = 0; i < count; ++i)
        {
            ScriptPendingWeek(view, firstWeek + i);
            stage.Capture(static_cast<Dia::DeferredStep::StepKey>((firstWeek + i) * 7));
            stage.Run(executor);
            stage.Commit();
        }
    }
    // Capture and Run, no Commit: a step result in flight.
    void RunInFlight(uint32_t week)
    {
        Dia::ParallelExecutor::SerialExecutor executor;
        ScriptPendingWeek(view, week);
        stage.Capture(static_cast<Dia::DeferredStep::StepKey>(week * 7));
        stage.Run(executor);
    }

    static Json::Value Reparse(const Json::Value& value)
    {
        const std::string text = Draoi::HexWorld::Serialize(value);
        Json::Value parsed;
        Json::Reader reader;
        EXPECT_TRUE(reader.parse(text, parsed));
        return parsed;
    }
    Json::Value CommittedRecord()
    {
        Dia::SaveGame::SaveContext ctx;
        participant.Serialize(ctx);
        return Reparse(ctx.Root());
    }
    // The whole pending save as the coordinator writes it: { stage_0 : blob }. Real text.
    Json::Value PendingSave()
    {
        Dia::SaveGame::SaveContext ctx;
        ctx.BeginObject(Dia::Core::StringCRC("stage_0"));
        stage.SerializePending(ctx);
        ctx.EndObject();
        return Reparse(ctx.Root());
    }
    bool ValidatePending(const Json::Value& save)
    {
        Dia::SaveGame::LoadContext ctx(save);
        if (!ctx.BeginObject(Dia::Core::StringCRC("stage_0"))) { return false; }
        const bool ok = stage.ValidatePending(ctx);
        ctx.EndObject();
        return ok;
    }
    // The committed record's Validate, as SaveManager runs it before ValidatePending (notes the record for decoding).
    bool NoteCommitted(const Json::Value& record)
    {
        Dia::SaveGame::LoadContext validateCtx(record);
        return participant.Validate(validateCtx);
    }

    // The committed record's Validate + Deserialize, as SaveManager runs them before the pending blob.
    bool LoadCommitted(const Json::Value& record)
    {
        Dia::SaveGame::LoadContext validateCtx(record);
        if (!participant.Validate(validateCtx)) { return false; }
        Dia::SaveGame::LoadContext ctx(record);
        participant.Deserialize(ctx);
        return true;
    }
    void DeserializePending(const Json::Value& save)
    {
        Dia::SaveGame::LoadContext ctx(save);
        ASSERT_TRUE(ctx.BeginObject(Dia::Core::StringCRC("stage_0")));
        stage.DeserializePending(ctx);
        ctx.EndObject();
    }

    FakeWorldSource source;
    FakeHold hold;
    FakeView view;
    std::vector<uint64_t> published;
    HydrologyParameters params = Draoi::HexWorld::Hydrology::MakeTestParameters(T::ShippedBiomeRegistry());
    Dia::ValueSchema::ValueSchemaRegistry schema;
    HydrologyStage stage;
    CoW::Hydrology::HydrologySaveParticipant participant;
};

// The committed fields, basins and week as one value: the full record text (every saved array, bitwise at 17 digits).
std::string CommittedText(PendWorld& w)
{
    const HydrologySimulation* sim = w.stage.ReadableSim();
    EXPECT_NE(nullptr, sim);
    Json::Value rec(Json::objectValue);
    EXPECT_TRUE(CoW::Hydrology::EncodeRecord(*sim, 0u, 0u, T::ShippedBiomeRegistry(), rec));
    return Draoi::HexWorld::Serialize(rec) + "|" + std::to_string(sim->CommittedWeek());
}

bool DecodeBlob(PendWorld& w, const Json::Value& save, const Json::Value& committedRecord, CoW::Hydrology::HydrologyPending& out)
{
    Draoi::HexWorld::SaveError err;
    const bool ok = CoW::Hydrology::DecodePending(save["stage_0"], &committedRecord, *w.participant.Spec(), out, err);
    EXPECT_TRUE(ok) << err.field.AsCStr() << ": " << err.reason.AsCStr();
    return ok;
}

// The saved cell arrays only (openWater and passability are derived and not in the blob), compared as raw bytes.
bool SameSaved(const Draoi::HexWorld::Hydrology::HydrologyFields& a, const Draoi::HexWorld::Hydrology::HydrologyFields& b)
{
    return SameArray(a.surfaceWater, b.surfaceWater) && SameArray(a.soilMoisture, b.soilMoisture)
        && SameArray(a.groundWater, b.groundWater) && SameArray(a.riverStore, b.riverStore)
        && SameArray(a.riverFlow, b.riverFlow) && SameArray(a.meanFlow, b.meanFlow) && SameArray(a.ice, b.ice)
        && SameArray(a.glacier, b.glacier) && SameArray(a.inundatedWeeks, b.inundatedWeeks)
        && SameArray(a.exposedWeeks, b.exposedWeeks) && SameArray(a.snowYears, b.snowYears)
        && SameArray(a.lowFlowWeeks, b.lowFlowWeeks) && SameArray(a.glacierWeeks, b.glacierWeeks)
        && SameArray(a.glacierFreeWeeks, b.glacierFreeWeeks) && SameArray(a.glacierEligible, b.glacierEligible)
        && SameArray(a.flooded, b.flooded);
}

bool SameBasins(const Draoi::HexWorld::Hydrology::BasinState& a, const Draoi::HexWorld::Hydrology::BasinState& b)
{
    return SameArray(a.volume, b.volume) && SameArray(a.iceFraction, b.iceFraction);
}
}

// ---- AC 22 ---------------------------------------------------------------------------------------------------------

TEST(HydrologyPendingSave, WorkingSetIsWrittenAfterTheStepHasRunAndTheCommittedSetIsUnchanged)
{
    PendWorld w;
    w.Announce(5);
    w.CommitWeeks(1, 2);
    const Json::Value committedRecord = w.CommittedRecord();
    const std::string committedBefore = CommittedText(w);
    w.RunInFlight(3);

    const HydrologySimulation& sim = *w.stage.ReadableSim();
    ASSERT_FALSE(SameFields(sim.Fields(), sim.WorkingFields())) << "the step has run: the working set moved";

    const Json::Value save = w.PendingSave();
    ASSERT_TRUE(save.isMember("stage_0"));
    EXPECT_FALSE(save.isMember("pending_version"));   // nothing leaks into the enclosing object
    const Json::Value& blob = save["stage_0"];
    ASSERT_TRUE(blob["valid"].asBool());
    EXPECT_EQ(3u * 7u, blob["step_day"].asUInt());
    ASSERT_EQ(kN, blob["cell_count"].asUInt());

    EXPECT_EQ(committedBefore, CommittedText(w)) << "the write must not touch the committed set";
    ASSERT_TRUE(w.NoteCommitted(committedRecord));
    ASSERT_TRUE(w.ValidatePending(save));

    CoW::Hydrology::HydrologyPending decoded;
    ASSERT_TRUE(DecodeBlob(w, save, committedRecord, decoded));
    EXPECT_TRUE(SameSaved(decoded.fields, sim.WorkingFields()));
    EXPECT_TRUE(SameBasins(decoded.basins, sim.GetWorkingBasinState()));
    EXPECT_FALSE(blob.isMember("biome"));
    EXPECT_EQ(committedBefore, CommittedText(w));
}

// ---- AC 24, writer half --------------------------------------------------------------------------------------------

TEST(HydrologyPendingSave, WithNoValidCompletedStepTheBlobIsValidFalseOnlyAndValidatePendingAcceptsIt)
{
    PendWorld w;
    w.Announce(5);
    const Json::Value committedRecord = w.CommittedRecord();
    const Json::Value save = w.PendingSave();   // no step captured at all
    const Json::Value& blob = save["stage_0"];
    ASSERT_TRUE(blob["pending_version"].isUInt());
    EXPECT_EQ(1u, blob["pending_version"].asUInt());
    ASSERT_TRUE(blob["valid"].isBool());
    EXPECT_FALSE(blob["valid"].asBool());
    EXPECT_EQ(2u, blob.size());   // pending_version and valid, nothing else
    ASSERT_TRUE(w.NoteCommitted(committedRecord));
    EXPECT_TRUE(w.ValidatePending(save));
}

TEST(HydrologyPendingSave, AStepWhoseWorldChangedUnderItWritesValidFalse)
{
    PendWorld w;
    w.Announce(5);
    w.CommitWeeks(1, 2);
    const Json::Value committedRecord = w.CommittedRecord();
    w.RunInFlight(3);
    w.stage.OnWorldComplete(6);   // the world changed under the in-flight step
    const Json::Value save = w.PendingSave();
    EXPECT_FALSE(save["stage_0"]["valid"].asBool());
    EXPECT_EQ(2u, save["stage_0"].size());
    ASSERT_TRUE(w.NoteCommitted(committedRecord));
    EXPECT_TRUE(w.ValidatePending(save));
}

// ---- AC 20, writer half --------------------------------------------------------------------------------------------

TEST(HydrologyPendingSave, TheBlobEqualsWhatCommitSwapsIn)
{
    PendWorld w;
    w.Announce(5);
    w.CommitWeeks(1, 2);
    const Json::Value committedRecord = w.CommittedRecord();
    w.RunInFlight(3);
    const Json::Value save = w.PendingSave();
    CoW::Hydrology::HydrologyPending decoded;
    ASSERT_TRUE(w.NoteCommitted(committedRecord));
    ASSERT_TRUE(DecodeBlob(w, save, committedRecord, decoded));
    ASSERT_TRUE(decoded.valid);

    w.stage.Commit();
    const HydrologySimulation& sim = *w.stage.ReadableSim();
    EXPECT_TRUE(SameSaved(decoded.fields, sim.Fields())) << "committed fields equal the blob's arrays, bitwise";
    EXPECT_TRUE(SameBasins(decoded.basins, sim.Basins()));
    EXPECT_EQ(3u, sim.CommittedWeek());
}

// ---- AC 21, AC 26: apply ---------------------------------------------------------------------------------------------

namespace
{
// A sink provider that bends the step, so a blob from a step latched with it differs from one without.
class DrawProvider : public CoW::Hydrology::IWaterSinkProvider
{
public:
    void AddSinks(uint64_t, const CoW::Hydrology::WaterSinkBuffers& b) override
    {
        for (uint32_t i = 0; i < b.cellCount; ++i) { b.draw[i] += 0.002f; b.etMultiplier[i] *= 0.8f; }
    }
};
}

TEST(HydrologyPendingSave, ARestoredStepPublishesTheWeekOfItsOwnStepDayFromTheBlobNotTheLiveState)
{
    const uint32_t week = 20;   // well away from the restored committed week 2
    PendWorld a;
    a.Announce(5);
    a.CommitWeeks(1, 2);
    const Json::Value committedRecord = a.CommittedRecord();
    a.RunInFlight(week);
    const Json::Value save = a.PendingSave();
    a.stage.Commit();   // the uninterrupted run
    ASSERT_EQ(3u, a.published.size());
    const std::string reference = CommittedText(a);

    PendWorld b;
    b.Announce(5);
    b.CommitWeeks(30, 3);   // live state that differs from a's, in fields and week
    ASSERT_NE(reference, CommittedText(b));
    ASSERT_TRUE(b.LoadCommitted(committedRecord));
    ASSERT_TRUE(b.ValidatePending(save));
    b.DeserializePending(save);
    ASSERT_TRUE(b.stage.IsReady());
    b.published.clear();
    b.stage.Commit();

    ASSERT_EQ(1u, b.published.size());
    EXPECT_EQ(CoW::WeekOf(week * 7u), b.published[0]);
    EXPECT_EQ(static_cast<uint64_t>(week), b.stage.ReadableSim()->CommittedWeek());
    EXPECT_EQ(reference, CommittedText(b));

    CoW::Hydrology::HydrologyPending decoded;
    ASSERT_TRUE(DecodeBlob(b, save, committedRecord, decoded));
    const HydrologySimulation& sim = *b.stage.ReadableSim();
    EXPECT_TRUE(SameSaved(decoded.fields, sim.Fields())) << "committed fields equal the blob's, not the live state's";
    EXPECT_TRUE(SameBasins(decoded.basins, sim.Basins()));
}

TEST(HydrologyPendingSave, ABlobFromAStepLatchedWithSinksAppliesTheSameWithNoProviderPresentAtLoad)
{
    DrawProvider provider;
    PendWorld a;
    ASSERT_TRUE(a.stage.RegisterSinkProvider(Dia::Core::StringCRC("draw"), &provider));
    a.Announce(5);
    a.CommitWeeks(1, 2);
    const Json::Value committedRecord = a.CommittedRecord();
    a.RunInFlight(3);
    const Json::Value save = a.PendingSave();
    a.stage.Commit();
    const std::string reference = CommittedText(a);

    PendWorld bare;   // the same run with no provider: the step differs, so the blob really carries the sinks
    bare.Announce(5);
    bare.CommitWeeks(1, 2);
    bare.RunInFlight(3);
    bare.stage.Commit();
    ASSERT_NE(reference, CommittedText(bare));

    PendWorld b;   // no provider, no source, no influence
    ASSERT_EQ(0u, b.stage.Sinks().ProviderCount());
    b.Announce(5);
    ASSERT_TRUE(b.LoadCommitted(committedRecord));
    ASSERT_TRUE(b.ValidatePending(save));
    b.DeserializePending(save);
    ASSERT_TRUE(b.stage.IsReady());
    b.stage.Commit();
    EXPECT_EQ(reference, CommittedText(b));
}

// ---- AC 23, stage half -----------------------------------------------------------------------------------------------

TEST(HydrologyPendingSave, AMalformedBlobFailsValidatePendingAndChangesNothing)
{
    PendWorld a;
    a.Announce(5);
    a.CommitWeeks(1, 2);
    const Json::Value committedRecord = a.CommittedRecord();
    a.RunInFlight(3);
    const Json::Value good = a.PendingSave();

    PendWorld b;
    b.Announce(5);
    ASSERT_TRUE(b.LoadCommitted(committedRecord));
    ASSERT_TRUE(b.ValidatePending(good));

    std::vector<std::pair<std::string, Json::Value>> defects;
    auto defect = [&](const char* name, auto mutate) { Json::Value bad = good; mutate(bad["stage_0"]); defects.emplace_back(name, bad); };
    defect("wrong cell_count", [](Json::Value& blob) { blob["cell_count"] = static_cast<Json::UInt>(kN + 1); });
    defect("non-finite cell value", [](Json::Value& blob) { blob["surface_water"][0u] = std::numeric_limits<double>::quiet_NaN(); });
    defect("bad index in a cell array", [](Json::Value& blob) { blob["inundated_weeks"][0u] = -1; });
    defect("basin array of the wrong length", [](Json::Value& blob) { blob["volume"].append(0.0); });
    defect("missing step_day", [](Json::Value& blob) { blob.removeMember("step_day"); });
    defect("fractional step_day", [](Json::Value& blob) { blob["step_day"] = 1.5; });
    defect("non-finite total", [](Json::Value& blob) { blob["totals"]["in"] = std::numeric_limits<double>::infinity(); });
    defect("missing totals", [](Json::Value& blob) { blob.removeMember("totals"); });
    defect("counter total not an integer", [](Json::Value& blob) { blob["totals"]["flooded_cells"] = -3; });

    const std::string before = CommittedText(b);
    for (const auto& d : defects)
    {
        SCOPED_TRACE(d.first);
        EXPECT_FALSE(b.ValidatePending(d.second));
        EXPECT_EQ(before, CommittedText(b));
        EXPECT_TRUE(b.stage.IsReady());
    }
}

// ---- Task 18: stage-level DFS-005 and the discard paths (AC 20 stage half, AC 24 stage half, AC 25) -----------------------

TEST(HydrologyPendingSave, StageLevelSaveAfterRunAndBeforeCommitAppliesAtTheOriginalKeyBitIdentically)
{
    const uint32_t week = 3;
    PendWorld a;
    a.Announce(5);
    a.CommitWeeks(1, 2);
    const Json::Value committedRecord = a.CommittedRecord();
    a.RunInFlight(week);
    const Json::Value save = a.PendingSave();
    ASSERT_TRUE(save["stage_0"]["valid"].asBool());
    a.stage.Commit();
    std::vector<std::string> ref;
    ref.push_back(CommittedText(a));   // after the apply
    a.CommitWeeks(4, 1);
    ref.push_back(CommittedText(a));   // N = 1
    a.CommitWeeks(5, 12);
    ref.push_back(CommittedText(a));   // N = 13

    PendWorld b;
    b.Announce(5);
    ASSERT_TRUE(b.LoadCommitted(committedRecord));
    ASSERT_TRUE(b.ValidatePending(save));
    b.DeserializePending(save);
    ASSERT_TRUE(b.stage.IsReady());
    b.published.clear();
    b.stage.Commit();
    ASSERT_EQ(1u, b.published.size());
    EXPECT_EQ(CoW::WeekOf(week * 7u), b.published[0]);   // the original key
    EXPECT_EQ(ref[0], CommittedText(b)) << "after the apply";
    b.CommitWeeks(4, 1);
    EXPECT_EQ(ref[1], CommittedText(b)) << "one week later";
    b.CommitWeeks(5, 12);
    EXPECT_EQ(ref[2], CommittedText(b)) << "thirteen weeks later";
}

TEST(HydrologyPendingSave, AValidFalseBlobThenApplyIsALoggedNoOpWithNoHydrologyUpdatedAndTheNextKickWorks)
{
    PendWorld a;
    a.Announce(5);
    a.CommitWeeks(1, 2);
    const Json::Value committedRecord = a.CommittedRecord();
    a.RunInFlight(3);
    a.stage.OnWorldComplete(6);   // the world changed under the in-flight step
    const Json::Value save = a.PendingSave();
    ASSERT_FALSE(save["stage_0"]["valid"].asBool());

    PendWorld b;
    b.Announce(5);
    ASSERT_TRUE(b.LoadCommitted(committedRecord));
    ASSERT_TRUE(b.ValidatePending(save));
    b.DeserializePending(save);
    const std::string before = CommittedText(b);
    b.published.clear();
    Dia::CellLayers::Testing::LogCapture logs("HYD");
    b.stage.Commit();   // the later Apply
    EXPECT_TRUE(b.published.empty());
    EXPECT_EQ(1u, logs.Count(Dia::CellLayers::Testing::LogCapture::Level::kInfo, "step discarded"));
    EXPECT_EQ(before, CommittedText(b));

    b.CommitWeeks(3, 1);   // the next kick
    EXPECT_EQ(1u, b.published.size());
    EXPECT_NE(before, CommittedText(b));
}

TEST(HydrologyPendingSave, WithNoActiveSimTheRestoredPendingBlobIsNotReadyWithAnErrorAndTheLaterApplyIsALoggedNoOp)
{
    PendWorld a;
    a.Announce(5);
    a.CommitWeeks(1, 2);
    const Json::Value committedRecord = a.CommittedRecord();
    a.RunInFlight(3);
    const Json::Value save = a.PendingSave();
    ASSERT_TRUE(save["stage_0"]["valid"].asBool());

    PendWorld b;
    b.Announce(5);
    Json::Value mismatched = committedRecord;
    mismatched["width"] = static_cast<Json::UInt>(kW + 1);   // the saved world does not fit the announced one
    {   // SaveManager order: every Validate first, then the Deserializes
        ASSERT_TRUE(b.NoteCommitted(committedRecord));
        ASSERT_TRUE(b.ValidatePending(save));
        Dia::SaveGame::LoadContext ctx(mismatched);
        b.participant.Deserialize(ctx);   // the committed restore is discarded: no active sim
    }
    Dia::CellLayers::Testing::LogCapture logs("HYD");
    b.DeserializePending(save);
    EXPECT_FALSE(b.stage.IsReady());
    EXPECT_GE(logs.Errors(), 1u);

    logs.Clear();
    b.published.clear();
    b.stage.Commit();   // the later Apply
    EXPECT_TRUE(b.published.empty());
    EXPECT_EQ(1u, logs.Count(Dia::CellLayers::Testing::LogCapture::Level::kInfo, "step discarded"));
    EXPECT_FALSE(b.stage.IsReady());

    b.stage.ForgetIngestedRevisionForTest();   // the world is announced again and spins up: the next kick works
    b.Announce(5);
    ASSERT_TRUE(b.stage.IsReady());
    b.CommitWeeks(1, 1);
    EXPECT_EQ(1u, b.published.size());
}

TEST(HydrologyPendingSave, ABlobWhoseCountsDoNotFitTheActiveSimIsNotReadyWithAnErrorAndTheLaterApplyIsALoggedNoOp)
{
    PendWorld a;
    a.Announce(5);
    a.CommitWeeks(1, 2);
    const Json::Value committedRecord = a.CommittedRecord();
    a.RunInFlight(3);
    Json::Value save = a.PendingSave();
    save["stage_0"]["surface_water"].append(0.0);   // one cell too many; ValidatePending is skipped on purpose

    PendWorld b;
    b.Announce(5);
    ASSERT_TRUE(b.LoadCommitted(committedRecord));
    ASSERT_TRUE(b.stage.IsReady());
    Dia::CellLayers::Testing::LogCapture logs("HYD");
    b.DeserializePending(save);
    EXPECT_FALSE(b.stage.IsReady());
    EXPECT_GE(logs.Errors(), 1u);

    logs.Clear();
    b.published.clear();
    b.stage.Commit();
    EXPECT_TRUE(b.published.empty());
    EXPECT_EQ(1u, logs.Count(Dia::CellLayers::Testing::LogCapture::Level::kInfo, "step discarded"));
}

// ---- Task 18a: AC 35, the accepted pending-biome edge case -------------------------------------------------------------

TEST(HydrologyPendingSave, BiomeEdgeAChangePendingAtAMidStepSaveIsNotInTheBlobAndIsInEffectOnceTheWorldSuppliesItAgain)
{
    const uint32_t cell = 5;
    const Draoi::HexWorld::BiomeIndex grass = T::B("Biome.Grassland");
    const Draoi::HexWorld::BiomeIndex desert = T::B("Biome.Desert");
    ASSERT_NE(grass, desert);

    PendWorld a;
    a.Announce(5);
    a.CommitWeeks(1, 2);
    const Json::Value committedRecord = a.CommittedRecord();
    ASSERT_TRUE(a.stage.QueueBiomeChange(cell, desert));
    a.RunInFlight(3);   // Capture applies the edit to the working biome; it is pending until Commit
    ASSERT_EQ(grass, a.stage.ReadableSim()->Terrain().biome[cell]);
    const Json::Value save = a.PendingSave();
    ASSERT_TRUE(save["stage_0"]["valid"].asBool());
    EXPECT_FALSE(save["stage_0"].isMember("biome")) << "the pending biome is not in the blob";
    a.stage.Commit();
    ASSERT_EQ(desert, a.stage.ReadableSim()->Terrain().biome[cell]);
    const Draoi::HexWorld::Hydrology::HydrologyFields appliedFields = a.stage.ReadableSim()->Fields();
    a.CommitWeeks(4, 1);
    const std::string refNext = CommittedText(a);

    PendWorld b;
    b.Announce(5);
    ASSERT_TRUE(b.LoadCommitted(committedRecord));
    ASSERT_TRUE(b.ValidatePending(save));
    b.DeserializePending(save);
    ASSERT_TRUE(b.stage.IsReady());
    b.stage.Commit();
    EXPECT_TRUE(SameSaved(appliedFields, b.stage.ReadableSim()->Fields())) << "the rest restores as AC 20";
    EXPECT_EQ(grass, b.stage.ReadableSim()->Terrain().biome[cell]) << "the pending change did not ride in the save";

    ASSERT_TRUE(b.stage.QueueBiomeChange(cell, desert));   // the world supplies the change again
    b.CommitWeeks(4, 1);
    EXPECT_EQ(desert, b.stage.ReadableSim()->Terrain().biome[cell]) << "the change is in effect for the next step";
    EXPECT_EQ(refNext, CommittedText(b));
}

// ---- Task 19: through the real coordinator (AC 20 coordinator half, AC 24 end to end, AC 27) --------------------------------

namespace
{
// The fake "weather" stage: scripts the hydrology stage's weather view from the step key at Capture (it runs before hydrology).
class ViewDriverStage final : public Dia::DeferredStep::IStepStage
{
public:
    explicit ViewDriverStage(FakeView& v) : mView(v) {}
    bool IsReady() const override { return true; }
    void Capture(Dia::DeferredStep::StepKey key) override { ScriptPendingWeek(mView, static_cast<uint32_t>(key / 7u)); }
    void Run(Dia::ParallelExecutor::IParallelExecutor&) override {}
    void Commit() override {}
    void SerializePending(Dia::SaveGame::SaveContext&) const override {}
    void DeserializePending(Dia::SaveGame::LoadContext&) override {}
    bool ValidatePending(Dia::SaveGame::LoadContext&) const override { return true; }
private:
    FakeView& mView;
};

// order: weather (view driver), hydro, ecology (fake). The hydro committed participant registers first (the contract), then the
// real DeferredStepSaveParticipant. hydroInOrder = false leaves hydro registered but out of the configured order.
struct HydroCoordWorld
{
    HydroCoordWorld(const std::string& slot, bool hydroInOrder)
        : slotId(slot.c_str())
        , saveConfig{ "temp/worldstep_save_tests/", "slot_{id}.sav", 0, Dia::SaveGame::SaveFormat::Json }
        , harness(WsTest::Config(hydroInOrder ? "weather,hydro,ecology" : "weather,ecology", 7, true))
        , scheduleParticipant(harness.scheduler)
        , driver(world.view)
    {
        _mkdir("temp");
        _mkdir("temp/worldstep_save_tests");
        EXPECT_TRUE(harness.module.RegisterStage(Dia::Core::StringCRC("weather"), driver));
        EXPECT_TRUE(harness.module.RegisterStage(Dia::Core::StringCRC("hydro"), world.stage));
        EXPECT_TRUE(harness.module.RegisterStage(Dia::Core::StringCRC("ecology"), ecology));
        manager.Init(saveConfig, registry);
        harness.module.ObserveLoads(manager);
        registry.Register(Dia::Core::StringCRC("CowHydro"), &world.participant);
        scheduleParticipant.Attach(registry, manager);
    }
    ~HydroCoordWorld()
    {
        harness.module.StopObservingLoads();
        registry.Unregister(Dia::Core::StringCRC("CowHydro"));
        harness.module.UnregisterStage(Dia::Core::StringCRC("weather"));
        harness.module.UnregisterStage(Dia::Core::StringCRC("hydro"));
        harness.module.UnregisterStage(Dia::Core::StringCRC("ecology"));
    }
    void Days(uint64_t first, uint64_t last)
    {
        for (uint64_t d = first; d <= last; ++d) { harness.StepDay(d); }
    }

    PendWorld world;
    Dia::DeferredStep::Testing::CallLog log;
    Dia::DeferredStep::Testing::FakeStepStage ecology{ Dia::Core::StringCRC("ecology"), log };
    Dia::Core::StringCRC slotId;
    Dia::SaveGame::SaveConfig saveConfig;
    Dia::SaveGame::SaveRegistry registry;
    Dia::SaveGame::SaveManager manager;
    WsTest::Harness harness;
    Dia::DeferredStep::DeferredStepSaveParticipant scheduleParticipant;
    ViewDriverStage driver;
};

std::string SlotText(const std::string& slot)
{
    std::ifstream in("temp/worldstep_save_tests/slot_" + slot + ".sav", std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}
// The pending blob of the stage with the given id in a saved slot (null when the slot has none).
Json::Value PendingBlobOf(const std::string& slot, const std::string& idText)
{
    Json::Value root;
    Json::Reader reader;
    if (!reader.parse(SlotText(slot), root)) { return Json::Value(); }
    std::vector<const Json::Value*> stack{ &root };
    while (!stack.empty())
    {
        const Json::Value* node = stack.back();
        stack.pop_back();
        if (!node->isObject()) { continue; }
        for (const std::string& name : node->getMemberNames())
        {
            const Json::Value& child = (*node)[name];
            if (name.compare(0, 6, "stage_") == 0 && child.isObject() && child.isMember("id") && child["id"].asString() == idText)
            {
                return child;
            }
            stack.push_back(&child);
        }
    }
    return Json::Value();
}
std::string HydroIdText() { return std::to_string(static_cast<int64_t>(Dia::Core::StringCRC("hydro").Value())); }
}

TEST(HydrologyCoordinatorSave, MidStepSaveBetweenWeatherAndEcologyLoadsAndAppliesBitIdenticallyToTheUninterruptedRun)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    std::map<uint64_t, std::string> ref;
    {
        HydroCoordWorld r(slot + "r", true);
        r.world.Announce(5);
        for (uint64_t d = 1; d <= 112; ++d)
        {
            r.harness.StepDay(d);
            if (d == 21 || d == 28 || d == 112) { ref[d] = CommittedText(r.world); }
        }
        ASSERT_GE(r.world.published.size(), 10u);
    }
    {
        HydroCoordWorld a(slot, true);
        a.world.Announce(5);
        a.Days(1, 17);   // the week-14 step has run and applies at 21
        ASSERT_EQ(Dia::DeferredStep::ChainPhase::Ran, a.harness.module.GetChain().Phase());
        ASSERT_TRUE(a.manager.Save(a.slotId).Ok());
    }
    const std::string text = SlotText(slot);
    EXPECT_NE(std::string::npos, text.find("\"stage_2\"")) << "weather, hydro, ecology each have a blob";
    EXPECT_NE(std::string::npos, text.find(HydroIdText())) << "hydro's blob sits in the order";

    HydroCoordWorld b(slot, true);
    b.world.Announce(5);
    ASSERT_TRUE(b.manager.Load(b.slotId).Ok());
    EXPECT_EQ(Dia::DeferredStep::ChainPhase::Ran, b.harness.module.GetChain().Phase());
    EXPECT_TRUE(b.world.stage.IsReady());
    EXPECT_TRUE(b.world.published.empty());   // loading raises nothing
    for (uint64_t d = 18; d <= 112; ++d)
    {
        b.harness.StepDay(d);
        if (d == 21 || d == 28 || d == 112)
        {
            SCOPED_TRACE(d);
            EXPECT_EQ(ref[d], CommittedText(b.world));
        }
    }
}

TEST(HydrologyCoordinatorSave, ASaveWithNoValidCompletedHydrologyStepWritesValidFalseAndPassesTheMissingBlobCheck)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    {
        HydroCoordWorld a(slot, true);
        a.world.Announce(5);
        a.Days(1, 17);
        ASSERT_EQ(Dia::DeferredStep::ChainPhase::Ran, a.harness.module.GetChain().Phase());
        a.world.Announce(6);   // the world changed under the step in flight: no valid completed step
        ASSERT_TRUE(a.manager.Save(a.slotId).Ok());
    }
    const Json::Value blob = PendingBlobOf(slot, HydroIdText());
    ASSERT_TRUE(blob.isObject()) << "hydro wrote a blob, not nothing";
    ASSERT_TRUE(blob["valid"].isBool());
    EXPECT_FALSE(blob["valid"].asBool());
    HydroCoordWorld b(slot, true);
    b.world.Announce(5);
    Dia::DeferredStep::Testing::LogCapture logs("WST");
    const Dia::SaveGame::LoadResult loaded = b.manager.Load(b.slotId);
    EXPECT_TRUE(loaded.Ok()) << "the missing-blob check passes: valid:false is a blob";
    EXPECT_EQ(0u, logs.Count(Dia::DeferredStep::Testing::LogCapture::Level::kError));
    EXPECT_EQ(Dia::DeferredStep::ChainPhase::Ran, b.harness.module.GetChain().Phase());
}

TEST(HydrologyCoordinatorSave, HydroNotInOrderWritesNoBlobAndASaveLoadedWhereItIsNotInOrderSkipsItWithOneWarning)
{
    const std::string slot = WsTest::UniqueSlot();
    const std::string slotNo = slot + "n";
    WsTest::SlotFile file(slot);
    WsTest::SlotFile fileNo(slotNo);
    {   // hydro registered but not in order: no blob for it
        HydroCoordWorld n(slotNo, false);
        n.world.Announce(5);
        n.Days(1, 17);
        ASSERT_EQ(Dia::DeferredStep::ChainPhase::Ran, n.harness.module.GetChain().Phase());
        ASSERT_TRUE(n.manager.Save(n.slotId).Ok());
    }
    const std::string noText = SlotText(slotNo);
    ASSERT_FALSE(noText.empty());
    EXPECT_EQ(std::string::npos, noText.find(HydroIdText())) << "no blob for a stage that is not in the order";
    EXPECT_EQ(std::string::npos, noText.find("\"stage_2\""));
    EXPECT_NE(std::string::npos, noText.find("\"stage_1\""));
    {
        HydroCoordWorld a(slot, true);
        a.world.Announce(5);
        a.Days(1, 17);
        ASSERT_TRUE(a.manager.Save(a.slotId).Ok());
    }
    ASSERT_NE(std::string::npos, SlotText(slot).find(HydroIdText()));

    HydroCoordWorld b(slot, false);   // hydro loaded (stage and participant) but not in this world's order
    b.world.Announce(5);
    Dia::DeferredStep::Testing::LogCapture logs("WST");
    ASSERT_TRUE(b.manager.Load(b.slotId).Ok());
    EXPECT_EQ(1u, logs.Warnings());
    EXPECT_EQ(1u, logs.Warnings("skipped"));
    EXPECT_EQ(0u, logs.Count(Dia::DeferredStep::Testing::LogCapture::Level::kError));
    EXPECT_EQ(Dia::DeferredStep::ChainPhase::Ran, b.harness.module.GetChain().Phase());
}

// ---- Hydrology save, plan task 21: pending-blob edge cases (suite HydrologySaveEdges) ------------------------------------------

TEST(HydrologySaveEdges, AValidTrueBlobWithNoCommittedRecordIsRejectedAndNothingChanges)
{
    PendWorld a;
    a.Announce(5);
    a.CommitWeeks(1, 2);
    a.RunInFlight(3);
    const Json::Value save = a.PendingSave();
    ASSERT_TRUE(save["stage_0"]["valid"].asBool());

    PendWorld b;   // its participant never saw a committed record
    b.Announce(5);
    b.CommitWeeks(1, 1);
    const std::string before = CommittedText(b);
    Dia::CellLayers::Testing::LogCapture logs("HYD");
    EXPECT_FALSE(b.ValidatePending(save));
    EXPECT_EQ(1u, logs.Warnings("pending blob rejected")) << "the rejection is logged once";
    EXPECT_EQ(before, CommittedText(b));
    EXPECT_TRUE(b.stage.IsReady());
    b.published.clear();
    b.CommitWeeks(2, 1);   // the run carries on
    EXPECT_EQ(1u, b.published.size());
}

TEST(HydrologySaveEdges, AReadyFalseCommittedRecordTakesAValidFalseBlobAsANoOpAndRejectsAValidTrueOne)
{
    PendWorld empty;   // saved before any world: {ready:false} and a valid:false blob
    const Json::Value notReady = empty.CommittedRecord();
    ASSERT_EQ(1u, notReady.size());
    ASSERT_FALSE(notReady["ready"].asBool());
    const Json::Value emptySave = empty.PendingSave();
    ASSERT_FALSE(emptySave["stage_0"]["valid"].asBool());

    PendWorld a;   // a real in-flight step, as the valid:true blob
    a.Announce(5);
    a.CommitWeeks(1, 2);
    a.RunInFlight(3);
    const Json::Value stepSave = a.PendingSave();
    ASSERT_TRUE(stepSave["stage_0"]["valid"].asBool());

    PendWorld b;
    b.Announce(5);
    b.CommitWeeks(1, 2);
    const std::string before = CommittedText(b);
    ASSERT_TRUE(b.NoteCommitted(notReady));
    EXPECT_TRUE(b.ValidatePending(emptySave));
    EXPECT_FALSE(b.ValidatePending(stepSave)) << "a step in flight needs a committed record to decode against";
    EXPECT_EQ(before, CommittedText(b));

    // The whole load: the ready:false record restarts the spin-up and the valid:false blob leaves the next Apply a logged no-op.
    ASSERT_TRUE(b.LoadCommitted(notReady));
    b.DeserializePending(emptySave);
    EXPECT_TRUE(b.stage.IsReady());
    Dia::CellLayers::Testing::LogCapture logs("HYD");
    b.published.clear();
    b.stage.Commit();
    EXPECT_TRUE(b.published.empty());
    EXPECT_EQ(1u, logs.Count(Dia::CellLayers::Testing::LogCapture::Level::kInfo, "step discarded"));
    EXPECT_EQ(0u, logs.Errors());
    b.stage.Update();
    b.CommitWeeks(4, 1);   // the next kick works
    EXPECT_EQ(1u, b.published.size());
}

TEST(HydrologySaveEdges, StepDayZeroRoundTripsThroughThePendingBlobAndPublishesWeekZero)
{
    PendWorld a;
    a.Announce(5);
    const Json::Value committedRecord = a.CommittedRecord();
    a.RunInFlight(0);   // key 0
    const Json::Value save = a.PendingSave();
    ASSERT_TRUE(save["stage_0"]["valid"].asBool());
    ASSERT_TRUE(save["stage_0"].isMember("step_day")) << "a step day of 0 is written, not omitted";
    EXPECT_EQ(0u, save["stage_0"]["step_day"].asUInt());
    const std::string beforeApply = CommittedText(a);
    a.stage.Commit();
    const std::string reference = CommittedText(a);
    ASSERT_NE(beforeApply, reference) << "control: the step changed the committed set";
    ASSERT_EQ(1u, a.published.size());
    EXPECT_EQ(0u, a.published[0]);

    PendWorld b;
    b.Announce(5);
    ASSERT_TRUE(b.LoadCommitted(committedRecord));
    ASSERT_TRUE(b.ValidatePending(save));
    b.DeserializePending(save);
    ASSERT_TRUE(b.stage.IsReady());
    b.published.clear();
    b.stage.Commit();
    ASSERT_EQ(1u, b.published.size());
    EXPECT_EQ(CoW::WeekOf(0u), b.published[0]);
    EXPECT_EQ(0u, b.stage.ReadableSim()->CommittedWeek());
    EXPECT_EQ(reference, CommittedText(b));
}

TEST(HydrologySaveEdges, AVeryLargeStepDayRoundTripsThroughThePendingBlobAndPublishesItsWeek)
{
    const uint32_t week = 306783377u;   // * 7 = 2147483639, the last whole week whose step day fits int32
    PendWorld a;
    a.Announce(5);
    a.CommitWeeks(1, 2);
    const Json::Value committedRecord = a.CommittedRecord();
    a.RunInFlight(week);
    const Json::Value save = a.PendingSave();
    ASSERT_TRUE(save["stage_0"]["valid"].asBool());
    EXPECT_EQ(static_cast<Json::UInt64>(week) * 7u, save["stage_0"]["step_day"].asUInt64());
    a.stage.Commit();
    const std::string reference = CommittedText(a);

    PendWorld b;
    b.Announce(5);
    ASSERT_TRUE(b.LoadCommitted(committedRecord));
    ASSERT_TRUE(b.ValidatePending(save));
    b.DeserializePending(save);
    ASSERT_TRUE(b.stage.IsReady());
    b.published.clear();
    b.stage.Commit();
    ASSERT_EQ(1u, b.published.size());
    EXPECT_EQ(static_cast<uint64_t>(week), b.published[0]);
    EXPECT_EQ(static_cast<uint64_t>(week), b.stage.ReadableSim()->CommittedWeek());
    EXPECT_EQ(reference, CommittedText(b));
}

TEST(HydrologySaveEdges, APendingStepDayIsAcceptedAtZeroAndInt32MaxAndRejectedAbove)
{
    PendWorld a;
    a.Announce(5);
    a.CommitWeeks(1, 2);
    const Json::Value committedRecord = a.CommittedRecord();
    a.RunInFlight(3);
    const Json::Value good = a.PendingSave();

    PendWorld b;
    b.Announce(5);
    ASSERT_TRUE(b.NoteCommitted(committedRecord));
    const std::string before = CommittedText(b);
    const struct { Json::Value day; bool accepted; const char* what; } cases[] = {
        { Json::Value(0), true, "0" },
        { Json::Value(static_cast<Json::UInt>(2147483647u)), true, "INT32_MAX" },
        { Json::Value(static_cast<Json::UInt>(2147483648u)), false, "INT32_MAX + 1" },
        { Json::Value(static_cast<Json::UInt>(4294967295u)), false, "UINT32_MAX" },
        { Json::Value(-1), false, "-1" },
    };
    for (const auto& c : cases)
    {
        SCOPED_TRACE(c.what);
        Json::Value save = good;
        save["stage_0"]["step_day"] = c.day;
        Dia::CellLayers::Testing::LogCapture logs("HYD");
        EXPECT_EQ(c.accepted, b.ValidatePending(save));
        EXPECT_EQ(c.accepted ? 0u : 1u, logs.Warnings("step_day")) << "a refusal names the field";
        EXPECT_EQ(before, CommittedText(b));
    }
}

TEST(HydrologySaveEdges, DenormalsInAPendingBlobAreBitExactAndMinusZeroIsCommittedAsPlusZero)
{
    namespace HY = Draoi::HexWorld::Hydrology;
    struct FloatArray { const char* name; Dia::Core::Containers::DynamicArray<float> HY::HydrologyFields::* member; };
    struct BasinArray { const char* name; Dia::Core::Containers::DynamicArray<float> HY::BasinState::* member; };
    const FloatArray cellArrays[] = {
        { "surface_water", &HY::HydrologyFields::surfaceWater }, { "soil_moisture", &HY::HydrologyFields::soilMoisture },
        { "ground_water", &HY::HydrologyFields::groundWater },   { "river_store", &HY::HydrologyFields::riverStore },
        { "river_flow", &HY::HydrologyFields::riverFlow },       { "mean_flow", &HY::HydrologyFields::meanFlow },
        { "ice", &HY::HydrologyFields::ice },                    { "glacier", &HY::HydrologyFields::glacier },
    };
    const BasinArray basinArrays[] = { { "volume", &HY::BasinState::volume }, { "ice_fraction", &HY::BasinState::iceFraction } };
    const float denormals[3] = { 0.0f, 1.0e-45f, 1.17549421e-38f };
    auto bits = [](float v) { uint32_t u; std::memcpy(&u, &v, sizeof(u)); return u; };

    PendWorld a;
    a.Announce(5);
    a.CommitWeeks(1, 2);
    const Json::Value committedRecord = a.CommittedRecord();
    a.RunInFlight(3);
    Json::Value save = a.PendingSave();
    Json::Value& blob = save["stage_0"];
    auto poison = [&](const char* name) {
        ASSERT_GE(blob[name].size(), 3u) << name;
        blob[name][0u] = Json::Value(-0.0);
        blob[name][1u] = static_cast<double>(denormals[1]);
        blob[name][2u] = static_cast<double>(denormals[2]);
    };
    for (const FloatArray& f : cellArrays) { poison(f.name); }
    for (const BasinArray& f : basinArrays) { poison(f.name); }
    Json::Value parsed;   // through real text
    Json::Reader reader;
    ASSERT_TRUE(reader.parse(Draoi::HexWorld::Serialize(save), parsed));

    PendWorld b;
    b.Announce(5);
    ASSERT_TRUE(b.LoadCommitted(committedRecord));
    ASSERT_TRUE(b.ValidatePending(parsed));
    CoW::Hydrology::HydrologyPending decoded;
    ASSERT_TRUE(DecodeBlob(b, parsed, committedRecord, decoded));
    for (const FloatArray& f : cellArrays)
    {
        SCOPED_TRACE(f.name);
        const auto& arr = decoded.fields.*(f.member);
        EXPECT_EQ(0.0f, arr[0]);
        EXPECT_EQ(bits(denormals[1]), bits(arr[1]));
        EXPECT_EQ(bits(denormals[2]), bits(arr[2]));
    }
    for (const BasinArray& f : basinArrays)
    {
        SCOPED_TRACE(f.name);
        const auto& arr = decoded.basins.*(f.member);
        EXPECT_EQ(0.0f, arr[0]);
        EXPECT_EQ(bits(denormals[1]), bits(arr[1]));
        EXPECT_EQ(bits(denormals[2]), bits(arr[2]));
    }

    b.DeserializePending(parsed);
    ASSERT_TRUE(b.stage.IsReady());
    b.stage.Commit();
    const HydrologySimulation& sim = *b.stage.ReadableSim();
    for (const FloatArray& f : cellArrays)
    {
        SCOPED_TRACE(f.name);
        const auto& arr = sim.Fields().*(f.member);
        EXPECT_EQ(0.0f, arr[0]);
        EXPECT_EQ(bits(denormals[1]), bits(arr[1]));
        EXPECT_EQ(bits(denormals[2]), bits(arr[2]));
    }
    // The committed record written from it has the zero as +0, never -0.
    Json::Value rec(Json::objectValue);
    ASSERT_TRUE(CoW::Hydrology::EncodeRecord(sim, 0u, 0u, T::ShippedBiomeRegistry(), rec));
    const std::string text = Draoi::HexWorld::Serialize(rec);
    for (const FloatArray& f : cellArrays)
    {
        const std::string key = std::string("\"") + f.name + "\":[";
        const size_t at = text.find(key);
        ASSERT_NE(std::string::npos, at) << f.name;
        EXPECT_EQ('0', text[at + key.size()]) << f.name;
        EXPECT_NE('-', text[at + key.size()]) << f.name << ": -0.0 must be written as +0.0";
    }
}
