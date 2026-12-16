// Hydrology save, plan task 1: the real E1 load order, re-checked now that TerrainParticipant exists.
// Real SaveManager::Load, a real HydrologyStage (WorldStepStageBase) and a test-local ISaveable stub that stands in for the
// cow.hydro participant (task 8) by forwarding Deserialize to the base's Restore. A bus probe records every
// WorldGenerationComplete. Finding: TerrainParticipant is an asset-bundle participant (Apply/Capture); it is not ISaveable and
// nothing in WorldGenerationModule observes the SaveManager, so a load announces nothing: ZERO completions. The record is applied
// at once when the world is already announced, and stashed until the next completion when it is not.
#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "HydrologyStageTestFixture.h"
#include "../WorldStep/WorldStepSaveRig.h"
#include <DiaMessageBus/Bus.h>
#include <DiaValueSchema/ValueSchemaLoader.h>
#include <DiaValueSchema/ValueSchemaRegistry.h>
#include <DraoiHexWorldAssetBundle/WorldContentHash.h>
#include <DraoiHexWorldHydrology/HydrologySnapshot.h>
#include <World/Hydrology/HydrologyInputsProvider.h>
#include <World/Hydrology/HydrologySaveParticipant.h>
#include <World/WorldGen/WorldGenerationMessages.h>

namespace
{
std::string ReadHydroStateSidecar();   // defined with the participant tests below
bool PublishHydroSidecar(Dia::ValueSchema::ValueSchemaRegistry& reg, const std::string& text);

// Records every GetWorld answer so the test can see what the source says at Deserialize time.
class RecordingSource : public IHydrologyWorldSource
{
public:
    bool GetWorld(CoW::WorldStep::WorldView& view, HydrologyTerrain& terrain, Dia::Core::Containers::String256& err) override
    {
        ++calls;
        return inner.GetWorld(view, terrain, err);
    }
    FakeWorldSource inner;
    uint32_t calls = 0;
};

// Stand-in for the cow.hydro participant: the order of Validate / Deserialize is logged, and Deserialize is the base's Restore.
class OrderStub final : public Dia::SaveGame::ISaveable
{
public:
    OrderStub(HydrologyStage& stage, RecordingSource& source, std::vector<std::string>& log)
        : mStage(stage), mSource(source), mLog(log) {}

    // A real record of the stage's committed sim (the stage's restore hook decodes it), written through the same path as the
    // participant.
    void Serialize(Dia::SaveGame::SaveContext& ctx) const override
    {
        Json::Value record(Json::objectValue);
        const HydrologySimulation* sim = mStage.CommittedSim();
        if (sim == nullptr || !CoW::Hydrology::EncodeRecord(*sim, 0u, 0u, T::ShippedBiomeRegistry(), record))
        {
            ADD_FAILURE() << "the order stub has no committed sim to encode";
            return;
        }
        Json::Value& root = ctx.CurrentNode();
        const Json::Value::Members names = record.getMemberNames();
        for (const std::string& name : names) { root[name] = record[name]; }
    }
    bool Validate(Dia::SaveGame::LoadContext& ctx) const override
    {
        mLog.push_back("Validate");
        int32_t v = 0;
        return ctx.Read(Dia::Core::StringCRC("width"), v) && ctx.Read(Dia::Core::StringCRC("height"), v);
    }
    void Deserialize(Dia::SaveGame::LoadContext& ctx) override
    {
        int32_t w = 0;
        int32_t h = 0;
        bool ready = false;
        ctx.Read(Dia::Core::StringCRC("width"), w);
        ctx.Read(Dia::Core::StringCRC("height"), h);
        ctx.Read(Dia::Core::StringCRC("ready"), ready);

        CoW::WorldStep::WorldView probe;
        Draoi::HexWorld::Hydrology::HydrologyTerrain terrain;
        Dia::Core::Containers::String256 err;
        const bool sourceHasWorld = mSource.inner.GetWorld(probe, terrain, err) && probe.present;
        mLog.push_back(std::string("Deserialize(stageWorldPresent=") + (mStage.GetWorld().present ? "1" : "0")
                       + ",stageRevision=" + std::to_string(mStage.GetWorld().revision)
                       + ",sourceHasWorld=" + (sourceHasWorld ? "1" : "0") + ")");

        (void)ready; (void)w; (void)h;
        const CoW::WorldStep::RestoreResult r = mStage.Restore(ctx.Root());
        mLog.push_back(r == CoW::WorldStep::RestoreResult::kApplied ? "after:applied"
                       : (r == CoW::WorldStep::RestoreResult::kStashed ? "after:stashed" : "after:other"));
    }
    uint32_t GetVersion() const override { return 1; }

private:
    HydrologyStage& mStage;
    RecordingSource& mSource;
    std::vector<std::string>& mLog;
};

// A started stage on a hand-built lakes world, a real SaveManager whose registry holds the stub, and a bus probe.
struct LoadOrderWorld
{
    explicit LoadOrderWorld(const std::string& slotName)
        : slotId(slotName.c_str())
        , saveConfig{ "temp/worldstep_save_tests/", "slot_{id}.sav", 0, Dia::SaveGame::SaveFormat::Json }
        , stub(stage, source, log)
        , specHolder(stage)
    {
        // The stage's restore hook decodes against the participant's spec; the stub is only the order probe.
        EXPECT_TRUE(PublishHydroSidecar(schema, ReadHydroStateSidecar()));
        Draoi::HexWorld::SaveError specErr;
        EXPECT_TRUE(specHolder.ConfigureSchema(schema, specErr)) << specErr.field.AsCStr() << ": " << specErr.reason.AsCStr();
        _mkdir("temp");
        _mkdir("temp/worldstep_save_tests");
        bus.Initialize();
        bus.RegisterType<CoW::WorldGenerationComplete, 4>();
        stage.SetWorldSource(&source);
        stage.SetRegistry(&T::ShippedBiomeRegistry());
        stage.SetParametersForTest(params);
        stage.SetGenerationHold(&hold);
        stage.SetLaunchMode(HydrologyStage::LaunchMode::kSynchronous);
        stage.SetWeatherView(&view);
        manager.Init(saveConfig, registry);
        registry.Register(Dia::Core::StringCRC("cow.hydro"), &stub);
        stage.Start();
        completions = bus.Subscribe<CoW::WorldGenerationComplete>(
            Dia::Core::StringCRC("LoadOrderProbe"), [this](const CoW::WorldGenerationComplete& m) {
                log.push_back("WorldGenerationComplete(rev " + std::to_string(m.worldRevision) + ")");
                stage.OnWorldComplete(m.worldRevision);   // what the module's own subscription does
            });
    }
    ~LoadOrderWorld()
    {
        registry.Unregister(Dia::Core::StringCRC("cow.hydro"));
        stage.Stop();
    }

    void Announce(uint32_t revision)
    {
        CoW::WorldGenerationComplete msg;
        msg.worldRevision = revision;
        ASSERT_TRUE(bus.Broadcast(msg));
        bus.Update();
        stage.Update();
    }
    uint32_t Count(const std::string& prefix) const
    {
        uint32_t n = 0;
        for (const std::string& e : log) { if (e.rfind(prefix, 0) == 0) { ++n; } }
        return n;
    }

    Dia::CellLayers::Testing::LogCapture logCapture{ "HYD" };
    HydrologyParameters params = Draoi::HexWorld::Hydrology::MakeTestParameters(T::ShippedBiomeRegistry());
    RecordingSource source;
    FakeHold hold;
    FakeView view;
    HydrologyStage stage;
    Dia::MessageBus::Bus bus;
    std::vector<std::string> log;
    Dia::Core::StringCRC slotId;
    Dia::SaveGame::SaveConfig saveConfig;
    Dia::SaveGame::SaveRegistry registry;
    Dia::SaveGame::SaveManager manager;
    OrderStub stub;
    Dia::ValueSchema::ValueSchemaRegistry schema;
    CoW::Hydrology::HydrologySaveParticipant specHolder;
    decltype(std::declval<Dia::MessageBus::Bus&>().Subscribe<CoW::WorldGenerationComplete>(Dia::Core::StringCRC(), nullptr)) completions;
};

void SaveSlot(const std::string& slot)
{
    LoadOrderWorld a(slot);
    a.Announce(5);
    ASSERT_TRUE(a.manager.Save(a.slotId).Ok());
}
}

TEST(HydrologySaveLoadOrder, WorldAlreadyAnnouncedAtLoad_LoadCausesNoCompletion_RecordAppliedAtOnce_ReAnnounceDoesNotRespinUp)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    SaveSlot(slot);
    ASSERT_FALSE(::testing::Test::HasFailure());

    LoadOrderWorld b(slot);
    b.Announce(5);   // the world generation announced before the load (the in-game order)
    ASSERT_TRUE(b.stage.HasPending()) << "control: the announce spun a sim up";
    b.log.clear();

    ASSERT_TRUE(b.manager.Load(b.slotId).Ok());
    b.bus.Update();
    b.stage.Update();

    // Order: Validate, then Deserialize (world present, revision 5), applied inside Deserialize; nothing announced by the load.
    ASSERT_EQ(3u, b.log.size());
    EXPECT_EQ("Validate", b.log[0]);
    EXPECT_EQ("Deserialize(stageWorldPresent=1,stageRevision=5,sourceHasWorld=1)", b.log[1]);
    EXPECT_EQ("after:applied", b.log[2]);
    EXPECT_EQ(0u, b.Count("WorldGenerationComplete")) << "the load gained a completion: re-check restore step 7";
    EXPECT_FALSE(b.stage.HasStashedRecord());
    EXPECT_TRUE(b.stage.HasActive());
    EXPECT_FALSE(b.stage.HasPending());
    EXPECT_EQ(5u, b.stage.RestoredRevision());
    EXPECT_TRUE(b.stage.IsReadyForRevision(5));
    const HydrologySimulation* restored = b.stage.ReadableSim();
    ASSERT_NE(nullptr, restored);

    // Were a completion of the restored revision to arrive anyway, it is ignored: no spin-up, the restored sim stays.
    b.stage.ForgetIngestedRevisionForTest();   // so the announce reaches the base's step-7 rule, not the stage's own idempotence
    b.Announce(5);
    EXPECT_EQ(1u, b.Count("WorldGenerationComplete(rev 5)"));
    EXPECT_FALSE(b.stage.HasPending());
    EXPECT_FALSE(b.stage.SpinUpRunning());
    EXPECT_EQ(restored, b.stage.ReadableSim());
    EXPECT_TRUE(b.stage.IsReadyForRevision(5));
}

TEST(HydrologySaveLoadOrder, LoadBeforeAnyWorldIsAnnounced_RecordStashed_NextCompletionAppliesItWithoutSpinUp)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    SaveSlot(slot);
    ASSERT_FALSE(::testing::Test::HasFailure());

    LoadOrderWorld b(slot);
    ASSERT_TRUE(b.manager.Load(b.slotId).Ok());
    b.bus.Update();
    b.stage.Update();

    // The source can already answer, but the stage has not been told: the record is kept.
    ASSERT_EQ(3u, b.log.size());
    EXPECT_EQ("Validate", b.log[0]);
    EXPECT_EQ("Deserialize(stageWorldPresent=0,stageRevision=0,sourceHasWorld=1)", b.log[1]);
    EXPECT_EQ("after:stashed", b.log[2]);
    EXPECT_EQ(0u, b.Count("WorldGenerationComplete")) << "the load itself announces nothing";
    EXPECT_TRUE(b.stage.HasStashedRecord());
    EXPECT_FALSE(b.stage.IsReady());

    b.Announce(5);   // the first real completion
    EXPECT_EQ(1u, b.Count("WorldGenerationComplete(rev 5)"));
    EXPECT_FALSE(b.stage.HasStashedRecord());
    EXPECT_TRUE(b.stage.HasActive());
    EXPECT_FALSE(b.stage.HasPending()) << "the stash is applied at the completion, no spin-up";
    EXPECT_FALSE(b.stage.SpinUpRunning());
    EXPECT_EQ(5u, b.stage.RestoredRevision());
    EXPECT_TRUE(b.stage.IsReadyForRevision(5));

    // A re-announce of the restored revision does not re-spin-up either.
    const HydrologySimulation* restored = b.stage.ReadableSim();
    b.stage.ForgetIngestedRevisionForTest();
    b.Announce(5);
    EXPECT_FALSE(b.stage.HasPending());
    EXPECT_EQ(restored, b.stage.ReadableSim());
}

// ---- Task 8: the real cow.hydro participant against a real SaveManager on a temp slot --------------------------------
// AC 5 (ready:false), AC 8 (Validate rejects every defect and mutates nothing), AC 9 (a failed Validate aborts the load),
// version 1. Restoring the saved arrays into the sim is the stage's restore hooks (later tasks); here a load is checked for
// "applied, ready, nothing else touched" only.
namespace
{
const char* kHydroStateSidecarPath = "Cluiche/Assets/CoW/Global/Hydrology/hydro_state.schema.json";

std::string ReadHydroStateSidecar()
{
    std::error_code ec;
    std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
    while (!dir.empty())
    {
        const std::filesystem::path candidate = dir / kHydroStateSidecarPath;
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
    ADD_FAILURE() << "sidecar not found: " << kHydroStateSidecarPath;
    return std::string();
}

bool PublishHydroSidecar(Dia::ValueSchema::ValueSchemaRegistry& reg, const std::string& text)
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

std::string SlotPathOf(const std::string& slot) { return WsTest::TempDir() + "slot_" + slot + ".sav"; }

// One live hydrology world with a real SaveManager whose registry holds the participant under its save id.
struct HydroSaveWorld
{
    explicit HydroSaveWorld(const std::string& slotName)
        : slotId(slotName.c_str())
        , saveConfig{ "temp/worldstep_save_tests/", "slot_{id}.sav", 0, Dia::SaveGame::SaveFormat::Json }
        , participant(stage)
        , saveId(CoW::World::SaveId(CoW::World::kHydro).c_str())
    {
        _mkdir("temp");
        _mkdir("temp/worldstep_save_tests");
        stage.SetWorldSource(&source);
        stage.SetRegistry(&T::ShippedBiomeRegistry());
        stage.SetParametersForTest(params);
        stage.SetGenerationHold(&hold);
        stage.SetLaunchMode(HydrologyStage::LaunchMode::kSynchronous);
        stage.SetWeatherView(&view);
        EXPECT_TRUE(PublishHydroSidecar(schema, ReadHydroStateSidecar()));
        Draoi::HexWorld::SaveError err;
        EXPECT_TRUE(participant.ConfigureSchema(schema, err)) << err.field.AsCStr() << ": " << err.reason.AsCStr();
        manager.Init(saveConfig, registry);
        registry.Register(saveId, &participant);
        stage.Start();
    }
    ~HydroSaveWorld()
    {
        registry.Unregister(saveId);
        stage.Stop();
    }

    void Announce(uint32_t revision)
    {
        stage.OnWorldComplete(revision);
        stage.Update();
    }
    void StepWeeks(uint32_t firstWeek, uint32_t count)
    {
        Dia::ParallelExecutor::SerialExecutor executor;
        for (uint32_t i = 0; i < count; ++i)
        {
            stage.Capture(static_cast<Dia::DeferredStep::StepKey>((firstWeek + i) * 7));
            stage.Run(executor);
            stage.Commit();
        }
    }
    Dia::SaveGame::SaveResult Save() { return manager.Save(slotId); }
    Dia::SaveGame::LoadResult Load() { return manager.Load(slotId); }

    // The participant's own record, as a parsed value (through real JSON text).
    Json::Value Record()
    {
        Dia::SaveGame::SaveContext ctx;
        participant.Serialize(ctx);
        const std::string text = Draoi::HexWorld::Serialize(ctx.Root());
        Json::Value parsed;
        Json::Reader reader;
        EXPECT_TRUE(reader.parse(text, parsed));
        return parsed;
    }

    Dia::CellLayers::Testing::LogCapture logCapture{ "HYD" };
    HydrologyParameters params = Draoi::HexWorld::Hydrology::MakeTestParameters(T::ShippedBiomeRegistry());
    FakeWorldSource source;
    FakeHold hold;
    FakeView view;
    HydrologyStage stage;
    Dia::ValueSchema::ValueSchemaRegistry schema;
    Dia::Core::StringCRC slotId;
    Dia::SaveGame::SaveConfig saveConfig;
    Dia::SaveGame::SaveRegistry registry;
    Dia::SaveGame::SaveManager manager;
    CoW::Hydrology::HydrologySaveParticipant participant;
    Dia::Core::StringCRC saveId;
};

// A value snapshot of everything a failed Validate / load must leave alone: the committed sim's full record text, week,
// queue length, readiness, stash.
struct HydroSnap
{
    bool hasSim = false;
    bool ready = false;
    bool stashed = false;
    bool hasActive = false;
    uint64_t week = 0;
    uint32_t queue = 0;
    uint32_t revision = 0;
    std::string recordText;
    bool operator==(const HydroSnap& o) const
    {
        return hasSim == o.hasSim && ready == o.ready && stashed == o.stashed && hasActive == o.hasActive && week == o.week
            && queue == o.queue && revision == o.revision && recordText == o.recordText;
    }
};

HydroSnap Take(HydrologyStage& stage)
{
    HydroSnap s;
    s.ready = stage.IsReady();
    s.stashed = stage.HasStashedRecord();
    s.hasActive = stage.HasActive();
    s.queue = stage.QueueCount();
    s.revision = stage.TargetRevision();
    const HydrologySimulation* sim = stage.ReadableSim();
    if (sim == nullptr) { return s; }
    s.hasSim = true;
    s.week = sim->CommittedWeek();
    Json::Value rec(Json::objectValue);
    EXPECT_TRUE(CoW::Hydrology::EncodeRecord(*sim, 0u, 0u, T::ShippedBiomeRegistry(), rec));
    s.recordText = Draoi::HexWorld::Serialize(rec);
    return s;
}
}

TEST(HydrologySaveParticipant, IdIsCowHydroAndVersionIsOne)
{
    EXPECT_STREQ("cow.hydro", CoW::World::SaveId(CoW::World::kHydro).c_str());
    HydrologyStage stage;
    CoW::Hydrology::HydrologySaveParticipant participant(stage);
    EXPECT_EQ(CoW::Hydrology::HydrologySaveParticipant::kFormatVersion, participant.GetVersion());
    EXPECT_EQ(1u, participant.GetVersion());
    EXPECT_FALSE(participant.IsConfigured());
}

TEST(HydrologySaveParticipant, ConfigureSchemaHandsTheSpecToTheParticipant)
{
    HydroSaveWorld w(WsTest::UniqueSlot());
    ASSERT_TRUE(w.participant.IsConfigured());
    ASSERT_NE(nullptr, w.participant.Spec());
    EXPECT_EQ(CoW::Hydrology::kHydrologySaveFieldCount, w.participant.Spec()->fieldCount);
}

TEST(HydrologySaveParticipant, WithNoCommittedStateSerializeWritesReadyFalseOnly)
{
    HydroSaveWorld w(WsTest::UniqueSlot());
    const Json::Value record = w.Record();
    ASSERT_TRUE(record.isObject());
    EXPECT_EQ(1u, record.size());
    ASSERT_TRUE(record["ready"].isBool());
    EXPECT_FALSE(record["ready"].asBool());
}

TEST(HydrologySaveParticipant, ASteppedWorldSerializesAReadyRecordThatValidatesAgainstItsOwnSpec)
{
    HydroSaveWorld w(WsTest::UniqueSlot());
    w.Announce(5);
    w.StepWeeks(1, 2);
    const Json::Value record = w.Record();
    ASSERT_TRUE(record["ready"].asBool());
    EXPECT_EQ(static_cast<Json::UInt64>(2 * 7), record["step_day"].asUInt64());   // committed week 2
    EXPECT_EQ(static_cast<Json::UInt>(kW), record["width"].asUInt());
    EXPECT_EQ(static_cast<Json::UInt>(kH), record["height"].asUInt());
    Dia::SaveGame::LoadContext ctx(record);
    EXPECT_TRUE(w.participant.Validate(ctx));
}

TEST(HydrologySaveParticipant, ReadyFalseRecordLoadsAsANoOpAndTheNextCompletionSpinsUpNormally)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    {
        HydroSaveWorld a(slot);
        ASSERT_TRUE(a.Save().Ok());
    }
    HydroSaveWorld b(slot);
    const Dia::SaveGame::LoadResult result = b.Load();
    ASSERT_TRUE(result.Ok()) << static_cast<int>(result.code);
    EXPECT_FALSE(b.stage.IsReady());
    EXPECT_EQ(nullptr, b.stage.ReadableSim());
    EXPECT_FALSE(b.stage.HasStashedRecord());
    EXPECT_FALSE(b.stage.HasActive());
    b.Announce(5);
    EXPECT_TRUE(b.stage.HasPending() || b.stage.HasActive()) << "the completion spun a sim up";
    EXPECT_TRUE(b.stage.IsReadyForRevision(5));
    ASSERT_NE(nullptr, b.stage.ReadableSim());
    EXPECT_EQ(kN, b.stage.ReadableSim()->Fields().CellCount());
}

TEST(HydrologySaveParticipant, ReadyFalseRecordLoadedOverALiveSimLeavesTheStageReady)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    {
        HydroSaveWorld a(slot);
        ASSERT_TRUE(a.Save().Ok());
    }
    HydroSaveWorld b(slot);
    b.Announce(5);
    b.StepWeeks(1, 2);
    const HydroSnap before = Take(b.stage);
    ASSERT_TRUE(before.hasSim);
    ASSERT_EQ(2u, before.week);
    ASSERT_TRUE(b.Load().Ok());
    EXPECT_FALSE(b.stage.SpinUpRunning()) << "a ready:false record starts no spin-up over a live sim";
    EXPECT_EQ(before, Take(b.stage)) << "the live committed record, week and readiness are untouched";
    b.stage.Update();
    EXPECT_TRUE(b.stage.IsReadyForRevision(5));
    EXPECT_FALSE(b.stage.HasPending()) << "nothing was spun up to promote";
    EXPECT_EQ(before, Take(b.stage));
}

TEST(HydrologySaveParticipant, ValidateRejectsEveryDefectAndMutatesNothing)
{
    HydroSaveWorld w(WsTest::UniqueSlot());
    w.Announce(5);
    w.StepWeeks(1, 2);
    ASSERT_TRUE(w.stage.QueueBiomeChange(3, T::B("Biome.Grassland")));
    ASSERT_TRUE(w.stage.QueueBiomeChange(4, T::B("Biome.Grassland")));
    const HydroSnap before = Take(w.stage);
    ASSERT_EQ(2u, before.queue);
    ASSERT_EQ(2u, before.week);

    const Json::Value good = w.Record();
    {
        Dia::SaveGame::LoadContext ctx(good);
        EXPECT_TRUE(w.participant.Validate(ctx)) << "control: the unmodified record must validate";
        EXPECT_EQ(before, Take(w.stage));
    }

    const CoW::WorldStep::FieldDecl* decls = CoW::Hydrology::HydrologySaveFieldDecls();
    const char* cellField = decls[0].name;
    const char* basinField = decls[CoW::Hydrology::kHydrologySaveFieldCount - 1].name;
    ASSERT_GT(good["basin_count"].asUInt(), 0u);
    ASSERT_GT(good[basinField].size(), 0u);

    std::vector<std::pair<std::string, Json::Value>> defects;
    const Json::Value::Members names = good.getMemberNames();
    ASSERT_GT(names.size(), 10u);
    for (const std::string& name : names)
    {
        if (name == "biome_palette_hash") { continue; }   // optional: absent means no drift check
        Json::Value bad = good;
        bad.removeMember(name);
        defects.emplace_back("missing " + name, bad);
    }
    {
        Json::Value bad = good;
        bad[cellField][0u] = 1.0e9;
        defects.emplace_back("cell field out of range", bad);
    }
    {
        Json::Value bad = good;
        bad[cellField][0u] = -1.0;
        defects.emplace_back("cell field negative store", bad);
    }
    {
        Json::Value bad = good;
        bad[basinField][0u] = -1.0;
        defects.emplace_back("basin field negative store", bad);
    }
    {
        Json::Value bad = good;
        Json::Value shorter(Json::arrayValue);
        for (Json::ArrayIndex i = 0; i + 1 < bad[cellField].size(); ++i) { shorter.append(bad[cellField][i]); }
        bad[cellField] = shorter;
        defects.emplace_back("cell array wrong length", bad);
    }
    {
        Json::Value bad = good;
        bad[cellField][0u] = "not a number";
        defects.emplace_back("cell element not a number", bad);
    }
    {
        Json::Value bad = good;
        bad["biome"][0u] = 9999;
        defects.emplace_back("biome index past the palette", bad);
    }
    {
        Json::Value bad = good;
        bad["cell_count"] = static_cast<Json::UInt>(kN + 1);
        defects.emplace_back("cell_count disagrees with the arrays", bad);
    }
    {
        Json::Value bad = good;
        bad["basin_count"] = static_cast<Json::UInt>(good["basin_count"].asUInt() + 1);
        defects.emplace_back("basin_count disagrees with the basin arrays", bad);
    }
    defects.emplace_back("not an object", Json::Value(Json::arrayValue));
    {
        Json::Value bad = good;
        bad["ready"] = "yes";
        defects.emplace_back("ready not a bool", bad);
    }

    for (const auto& defect : defects)
    {
        SCOPED_TRACE(defect.first);
        Dia::SaveGame::LoadContext ctx(defect.second);
        EXPECT_FALSE(w.participant.Validate(ctx));
        EXPECT_EQ(before, Take(w.stage));
    }
}

TEST(HydrologySaveParticipant, AnUnconfiguredParticipantAcceptsOnlyAReadyFalseRecord)
{
    HydroSaveWorld w(WsTest::UniqueSlot());
    w.Announce(5);
    const Json::Value good = w.Record();
    HydrologyStage stage2;
    stage2.SetRegistry(&T::ShippedBiomeRegistry());
    CoW::Hydrology::HydrologySaveParticipant bare(stage2);
    {
        Dia::SaveGame::LoadContext ctx(good);
        EXPECT_FALSE(bare.Validate(ctx));
    }
    Json::Value notReady(Json::objectValue);
    Draoi::HexWorld::WriteNotReady(notReady);
    Dia::SaveGame::LoadContext ctx(notReady);
    EXPECT_TRUE(bare.Validate(ctx));
}

TEST(HydrologySaveParticipant, AFailedValidateAbortsTheRealLoadAndLiveStateIsUntouched)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    std::string cellField;
    {
        HydroSaveWorld a(slot);
        a.Announce(5);
        a.StepWeeks(1, 3);
        ASSERT_TRUE(a.Save().Ok());
        cellField = CoW::Hydrology::HydrologySaveFieldDecls()[0].name;
    }
    // Corrupt the participant's block in the slot file: one value out of its sidecar range.
    {
        std::ifstream in(SlotPathOf(slot), std::ios::binary);
        std::stringstream ss;
        ss << in.rdbuf();
        in.close();
        Json::Value root;
        Json::Reader reader;
        ASSERT_TRUE(reader.parse(ss.str(), root));
        ASSERT_TRUE(root.isMember("cow.hydro"));
        ASSERT_TRUE(root["cow.hydro"].isMember(cellField));
        root["cow.hydro"][cellField][0u] = 1.0e9;
        Json::FastWriter writer;
        std::ofstream out(SlotPathOf(slot), std::ios::binary | std::ios::trunc);
        out << writer.write(root);
    }
    HydroSaveWorld b(slot);
    b.Announce(5);
    b.StepWeeks(1, 1);
    const HydroSnap before = Take(b.stage);
    ASSERT_EQ(1u, before.week);
    const Dia::SaveGame::LoadResult result = b.Load();
    EXPECT_FALSE(result.Ok());
    EXPECT_EQ(Dia::SaveGame::LoadResultCode::DeserializeError, result.code);
    EXPECT_EQ(before, Take(b.stage));
}

TEST(HydrologySaveParticipant, AVersionOneRecordSavedByTheParticipantLoadsAndIsApplied)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    {
        HydroSaveWorld a(slot);
        a.Announce(5);
        a.StepWeeks(1, 3);
        ASSERT_EQ(1u, a.participant.GetVersion());
        ASSERT_TRUE(a.Save().Ok());
    }
    {
        std::ifstream in(SlotPathOf(slot), std::ios::binary);
        std::stringstream ss;
        ss << in.rdbuf();
        Json::Value root;
        Json::Reader reader;
        ASSERT_TRUE(reader.parse(ss.str(), root));
        ASSERT_TRUE(root.isMember("cow.hydro"));
        EXPECT_TRUE(root["cow.hydro"]["ready"].asBool());
    }
    HydroSaveWorld b(slot);
    b.Announce(5);
    const Dia::SaveGame::LoadResult result = b.Load();
    ASSERT_TRUE(result.Ok()) << static_cast<int>(result.code);
    EXPECT_TRUE(b.stage.HasActive());
    EXPECT_FALSE(b.stage.HasStashedRecord());
    EXPECT_EQ(5u, b.stage.RestoredRevision());
    EXPECT_TRUE(b.stage.IsReadyForRevision(5));
}

TEST(HydrologySaveParticipant, ALoadBeforeAnyWorldIsAnnouncedStashesTheRecordAndTheNextCompletionAppliesIt)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    {
        HydroSaveWorld a(slot);
        a.Announce(5);
        a.StepWeeks(1, 2);
        ASSERT_TRUE(a.Save().Ok());
    }
    HydroSaveWorld b(slot);
    ASSERT_TRUE(b.Load().Ok());
    EXPECT_TRUE(b.stage.HasStashedRecord());
    EXPECT_FALSE(b.stage.IsReady());
    b.Announce(5);
    EXPECT_FALSE(b.stage.HasStashedRecord());
    EXPECT_EQ(5u, b.stage.RestoredRevision());
    EXPECT_TRUE(b.stage.IsReadyForRevision(5));
}

// ---- Task 9: restore hooks, happy path (AC 6, 7, 15) ---------------------------------------------------------------------
// The base's seven steps, stash and re-announce are proved on FakeWorldStage; these tests prove hydrology's own hooks:
// DecodeRecord + HydrologySimulation::RestoreCommitted (no spin-up, no phase seed) and what follows from the restored state.
namespace
{
// Scripted Weather outputs: the water and temperature of each week, the same for every world that steps that week.
void ScriptWeek(FakeView& view, uint32_t week)
{
    for (uint32_t i = 0; i < kN; ++i)
    {
        view.water[i] = 0.05f + 0.04f * static_cast<float>((week + i) % 9);
        view.temp[i] = 0.2f + 0.05f * static_cast<float>((week / 4 + i) % 12);
    }
}

void StepScripted(HydroSaveWorld& w, uint32_t firstWeek, uint32_t count)
{
    Dia::ParallelExecutor::SerialExecutor executor;
    for (uint32_t i = 0; i < count; ++i)
    {
        ScriptWeek(w.view, firstWeek + i);
        w.stage.Capture(static_cast<Dia::DeferredStep::StepKey>((firstWeek + i) * 7));
        w.stage.Run(executor);
        w.stage.Commit();
    }
}

// Committed fields + basins as raw bytes, so equality is bitwise.
bool SameCommitted(const HydrologySimulation& a, const HydrologySimulation& b)
{
    const Draoi::HexWorld::Hydrology::HydrologyFields& fa = a.Fields();
    const Draoi::HexWorld::Hydrology::HydrologyFields& fb = b.Fields();
    return SameFields(fa, fb) && SameArray(a.Basins().volume, b.Basins().volume)
        && SameArray(a.Basins().iceFraction, b.Basins().iceFraction) && SameArray(a.Basins().level, b.Basins().level)
        && SameArray(a.Terrain().biome, b.Terrain().biome) && a.CommittedWeek() == b.CommittedWeek();
}

// Saves a world stepped for `savedWeeks`, then loads it into a fresh world and steps both `n` more weeks.
void ExpectRestoreMatchesUninterrupted(uint32_t savedWeeks, uint32_t n)
{
    SCOPED_TRACE("n=" + std::to_string(n));
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    HydroSaveWorld a(slot);
    a.Announce(5);
    StepScripted(a, 1, savedWeeks);
    ASSERT_TRUE(a.Save().Ok());
    const std::string savedText = Draoi::HexWorld::Serialize(a.Record());

    HydroSaveWorld b(slot);
    b.Announce(5);
    ASSERT_TRUE(b.Load().Ok());
    ASSERT_NE(nullptr, b.stage.ReadableSim());
    ASSERT_NE(nullptr, a.stage.ReadableSim());
    EXPECT_TRUE(SameCommitted(*a.stage.ReadableSim(), *b.stage.ReadableSim())) << "the restored state is the saved state";
    EXPECT_EQ(savedText, Draoi::HexWorld::Serialize(b.Record()));

    StepScripted(a, savedWeeks + 1, n);
    StepScripted(b, savedWeeks + 1, n);
    ASSERT_NE(nullptr, a.stage.ReadableSim());
    ASSERT_NE(nullptr, b.stage.ReadableSim());
    EXPECT_TRUE(SameCommitted(*a.stage.ReadableSim(), *b.stage.ReadableSim()))
        << "a restored run diverged from the uninterrupted one";
    EXPECT_EQ(static_cast<uint64_t>(savedWeeks + n), b.stage.ReadableSim()->CommittedWeek());
    EXPECT_EQ(Draoi::HexWorld::Serialize(a.Record()), Draoi::HexWorld::Serialize(b.Record()));
}
}

// The module's hydro.* cell-field reader holds a raw sim pointer and re-points it from the stage's sim-replaced seam. A restore
// replaces the active sim, so it must raise the seam too, with the restored sim already readable.
TEST(HydrologyRestoreHooks, ARestoreRaisesTheSimReplacedSeamWithTheRestoredSimReadable)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    HydroSaveWorld a(slot);
    a.Announce(5);
    StepScripted(a, 1, 3);
    ASSERT_TRUE(a.Save().Ok());

    HydroSaveWorld b(slot);
    b.Announce(5);
    uint32_t calls = 0;
    const HydrologySimulation* seen = nullptr;
    b.stage.SetSimReplacedSeam([&]() { ++calls; seen = b.stage.CommittedSim(); });
    ASSERT_TRUE(b.Load().Ok());
    ASSERT_NE(nullptr, b.stage.CommittedSim());
    EXPECT_GT(calls, 0u) << "Restore replaced the sim without telling the owner";
    EXPECT_EQ(b.stage.CommittedSim(), seen) << "the last notification saw a sim that is not the restored one";
}

TEST(HydrologyRestoreHooks, AfterRestoreOneWeekMatchesAnUninterruptedRun)  { ExpectRestoreMatchesUninterrupted(3, 1); }
TEST(HydrologyRestoreHooks, AfterRestoreThirteenWeeksMatchAnUninterruptedRun) { ExpectRestoreMatchesUninterrupted(3, 13); }
TEST(HydrologyRestoreHooks, AfterRestoreFiftyTwoWeeksMatchAnUninterruptedRun) { ExpectRestoreMatchesUninterrupted(3, 52); }

TEST(HydrologyRestoreHooks, TheRestoredStateIsNotTheFreshSpinUpState)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    HydroSaveWorld a(slot);
    a.Announce(5);
    StepScripted(a, 1, 6);
    ASSERT_TRUE(a.Save().Ok());
    HydroSaveWorld fresh(WsTest::UniqueSlot());
    fresh.Announce(5);
    HydroSaveWorld b(slot);
    b.Announce(5);
    ASSERT_TRUE(b.Load().Ok());
    ASSERT_NE(nullptr, b.stage.ReadableSim());
    ASSERT_NE(nullptr, fresh.stage.ReadableSim());
    EXPECT_FALSE(SameCommitted(*fresh.stage.ReadableSim(), *b.stage.ReadableSim())) << "control: the record changed something";
    EXPECT_EQ(6u, b.stage.ReadableSim()->CommittedWeek());
}

TEST(HydrologyRestoreHooks, RestoreStartsNoSpinUpAndIsReadyAtOnce)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    {
        HydroSaveWorld a(slot);
        a.Announce(5);
        StepScripted(a, 1, 3);
        ASSERT_TRUE(a.Save().Ok());
    }
    HydroSaveWorld b(slot);
    Draoi::HexWorld::Hydrology::FixedWaterInput fixed(kN);
    ASSERT_TRUE(fixed.SetConstant(0.3f, 0.6f));
    b.stage.SetFixedInput(&fixed);
    b.stage.SetSpinUpWeeks(6);
    uint32_t probeCalls = 0;
    b.stage.SetSpinUpCancelProbeForTest([&](uint32_t) { ++probeCalls; return false; });

    b.Announce(5);
    const uint32_t callsAfterAnnounce = probeCalls;
    ASSERT_GT(callsAfterAnnounce, 0u) << "control: the announce itself runs the spin-up";

    ASSERT_TRUE(b.Load().Ok());
    EXPECT_EQ(callsAfterAnnounce, probeCalls) << "the restore ran no spin-up weeks";
    EXPECT_FALSE(b.stage.SpinUpRunning());
    EXPECT_FALSE(b.stage.HasPending());
    EXPECT_TRUE(b.stage.IsReady());
    EXPECT_TRUE(b.stage.IsReadyForRevision(5));
    ASSERT_NE(nullptr, b.stage.ReadableSim());
    EXPECT_EQ(3u, b.stage.ReadableSim()->CommittedWeek()) << "the saved state, not a spun-up one";
}

TEST(HydrologyRestoreHooks, StashedRecordIsAppliedWithoutSpinUpAtTheNextCompletion)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    {
        HydroSaveWorld a(slot);
        a.Announce(5);
        StepScripted(a, 1, 3);
        ASSERT_TRUE(a.Save().Ok());
    }
    HydroSaveWorld b(slot);
    Draoi::HexWorld::Hydrology::FixedWaterInput fixed(kN);
    ASSERT_TRUE(fixed.SetConstant(0.3f, 0.6f));
    b.stage.SetFixedInput(&fixed);
    b.stage.SetSpinUpWeeks(6);
    uint32_t probeCalls = 0;
    b.stage.SetSpinUpCancelProbeForTest([&](uint32_t) { ++probeCalls; return false; });
    ASSERT_TRUE(b.Load().Ok());
    ASSERT_TRUE(b.stage.HasStashedRecord());
    b.Announce(5);
    EXPECT_EQ(0u, probeCalls);
    EXPECT_TRUE(b.stage.IsReadyForRevision(5));
    EXPECT_EQ(3u, b.stage.ReadableSim()->CommittedWeek());
}

TEST(HydrologyRestoreHooks, RestoredWeekEqualsSavedWeekAndTheFirstStepPublishesTheNextWeek)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    {
        HydroSaveWorld a(slot);
        a.Announce(5);
        StepScripted(a, 1, 9);
        ASSERT_TRUE(a.Save().Ok());
    }
    HydroSaveWorld b(slot);
    std::vector<uint64_t> published;
    b.stage.SetPublishSeam([&](uint64_t week) { published.push_back(week); });
    b.Announce(5);
    ASSERT_TRUE(b.Load().Ok());
    ASSERT_NE(nullptr, b.stage.ReadableSim());
    EXPECT_EQ(9u, b.stage.ReadableSim()->CommittedWeek()) << "restored week equals the saved week";
    EXPECT_TRUE(published.empty()) << "a restore publishes nothing";

    StepScripted(b, 10, 1);   // the step the driver issues next: day 70, WeekOf(70) = 10
    ASSERT_EQ(1u, published.size());
    EXPECT_EQ(static_cast<uint64_t>(CoW::WeekOf(70)), published[0]);
    EXPECT_EQ(10u, published[0]);
    EXPECT_EQ(10u, b.stage.ReadableSim()->CommittedWeek());
}

TEST(HydrologyRestoreHooks, BiomeFromTheRecordIsAuthoritativeOverTheWorldBiome)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    const Draoi::HexWorld::BiomeIndex forest = T::B("Biome.Desert");
    ASSERT_NE(forest, T::B("Biome.Grassland"));
    {
        HydroSaveWorld a(slot);
        a.Announce(5);
        StepScripted(a, 1, 2);
        ASSERT_TRUE(a.stage.QueueBiomeChange(3, forest));
        StepScripted(a, 3, 1);
        ASSERT_EQ(forest, a.stage.ReadableSim()->Terrain().biome[3]);
        ASSERT_TRUE(a.Save().Ok());
    }
    HydroSaveWorld b(slot);
    b.Announce(5);   // the world source says Grassland
    ASSERT_EQ(T::B("Biome.Grassland"), b.stage.ReadableSim()->Terrain().biome[3]);
    ASSERT_TRUE(b.Load().Ok());
    EXPECT_EQ(forest, b.stage.ReadableSim()->Terrain().biome[3]);
}

TEST(HydrologyRestoreHooks, ABasinCountBeyondTheWorldsBasinsDiscardsTheRestoreAndSpinsUpNormally)
{
    HydroSaveWorld w(WsTest::UniqueSlot());
    w.Announce(5);
    StepScripted(w, 1, 2);
    Json::Value record = w.Record();
    ASSERT_TRUE(record["ready"].asBool());
    record["basin_count"] = static_cast<Json::UInt>(record["basin_count"].asUInt() + 500);
    EXPECT_EQ(CoW::WorldStep::RestoreResult::kDiscarded, w.stage.Restore(record));
    EXPECT_FALSE(w.stage.HasActive());
    w.stage.Update();   // the synchronous spin-up's result is taken here
    EXPECT_TRUE(w.stage.HasPending()) << "a normal spin-up runs instead";
    EXPECT_TRUE(w.stage.IsReadyForRevision(5));
}

TEST(HydrologyRestoreHooks, ARecordTheSimCannotTakeDiscardsTheRestore)
{
    HydroSaveWorld w(WsTest::UniqueSlot());
    w.Announce(5);
    StepScripted(w, 1, 2);
    Json::Value record = w.Record();
    ASSERT_GT(record["basin_count"].asUInt(), 0u);
    // One basin fewer in every basin array and the count: valid for the kit, but not this world's working basin set.
    const CoW::WorldStep::FieldDecl* decls = CoW::Hydrology::HydrologySaveFieldDecls();
    const uint32_t basins = record["basin_count"].asUInt();
    for (uint32_t i = 0; i < CoW::Hydrology::kHydrologySaveFieldCount; ++i)
    {
        if (record[decls[i].name].size() != basins) { continue; }
        Json::Value shorter(Json::arrayValue);
        for (Json::ArrayIndex k = 0; k + 1 < record[decls[i].name].size(); ++k) { shorter.append(record[decls[i].name][k]); }
        record[decls[i].name] = shorter;
    }
    record["basin_count"] = static_cast<Json::UInt>(basins - 1);
    EXPECT_EQ(CoW::WorldStep::RestoreResult::kDiscarded, w.stage.Restore(record));
    EXPECT_FALSE(w.stage.HasActive());
    w.stage.Update();
    EXPECT_TRUE(w.stage.HasPending());
    EXPECT_TRUE(w.stage.IsReadyForRevision(5));
}

// ---- Task 10: reader equality after a restore, and the record's biome (AC 16, 17) -----------------------------------------
namespace
{
// Every snapshot reader (cells and basins) plus Weather's provider copy, as exact values.
void ExpectReadersEqual(HydrologyStage& a, HydrologyStage& b, const char* when)
{
    SCOPED_TRACE(when);
    const Draoi::HexWorld::Hydrology::HydrologySnapshot sa = a.GetSnapshot();
    const Draoi::HexWorld::Hydrology::HydrologySnapshot sb = b.GetSnapshot();
    ASSERT_EQ(kN, sa.GetCellCount());
    ASSERT_EQ(sa.GetCellCount(), sb.GetCellCount());
    ASSERT_EQ(sa.GetBasinCount(), sb.GetBasinCount());
    ASSERT_GT(sa.GetBasinCount(), 0u);
    EXPECT_EQ(sa.GetWeek(), sb.GetWeek());
    for (uint32_t c = 0; c < kN; ++c)
    {
        SCOPED_TRACE("cell " + std::to_string(c));
        EXPECT_EQ(sa.RiverFlow(c), sb.RiverFlow(c));
        EXPECT_EQ(sa.Flooded(c), sb.Flooded(c));
        EXPECT_EQ(sa.OpenWater(c), sb.OpenWater(c));
        EXPECT_EQ(sa.PassabilityAt(c), sb.PassabilityAt(c));
        EXPECT_EQ(sa.SoilMoisture(c), sb.SoilMoisture(c));
        EXPECT_EQ(sa.SurfaceWetness(c), sb.SurfaceWetness(c));
        EXPECT_EQ(sa.GlacierEligible(c), sb.GlacierEligible(c));
    }
    for (uint32_t i = 0; i < sa.GetBasinCount(); ++i)
    {
        EXPECT_EQ(sa.Level(i), sb.Level(i));
        EXPECT_EQ(sa.Volume(i), sb.Volume(i));
    }
    Draoi::HexWorld::Weather::HydrologyInputs ia;
    Draoi::HexWorld::Weather::HydrologyInputs ib;
    CoW::Hydrology::HydrologyInputsProvider pa(a);
    CoW::Hydrology::HydrologyInputsProvider pb(b);
    ASSERT_TRUE(pa.GetInputs(ia));
    ASSERT_TRUE(pb.GetInputs(ib));
    EXPECT_TRUE(ia.present && ib.present);
    EXPECT_TRUE(SameArray(ia.surfaceWetness, ib.surfaceWetness));
    EXPECT_TRUE(SameArray(ia.openWater, ib.openWater));
    EXPECT_TRUE(SameArray(ia.glacierEligible, ib.glacierEligible));
    EXPECT_EQ(ia.glacierCheckWeek, ib.glacierCheckWeek);
    EXPECT_EQ(ia.glacierSnowFloor, ib.glacierSnowFloor);
}
}

TEST(HydrologyRestoreReaders, SnapshotReadersAndWeatherProviderEqualTheUninterruptedRunAfterRestoreAndAfterOneStep)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    HydroSaveWorld a(slot);
    a.Announce(5);
    StepScripted(a, 1, 8);
    ASSERT_TRUE(a.Save().Ok());

    HydroSaveWorld b(slot);
    b.Announce(5);
    ASSERT_TRUE(b.Load().Ok());
    ASSERT_NE(nullptr, b.stage.CommittedSim());
    ExpectReadersEqual(a.stage, b.stage, "after restore, before any step");
    StepScripted(a, 9, 1);
    StepScripted(b, 9, 1);
    ExpectReadersEqual(a.stage, b.stage, "after one step");
}

TEST(HydrologyRestoreReaders, AStashedRestoreAlsoHasEqualReadersAtOnce)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    HydroSaveWorld a(slot);
    a.Announce(5);
    StepScripted(a, 1, 8);
    ASSERT_TRUE(a.Save().Ok());

    HydroSaveWorld b(slot);
    ASSERT_TRUE(b.Load().Ok());
    b.Announce(5);
    ExpectReadersEqual(a.stage, b.stage, "stashed record applied at the completion");
}

TEST(HydrologyRestoreReaders, ASuccessionWetlandCellLoadsWetlandAndTheNextStepUsesWetlandCapacities)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    const Draoi::HexWorld::BiomeIndex wetland = T::B("Biome.Wetland");
    const Draoi::HexWorld::BiomeIndex grass = T::B("Biome.Grassland");
    ASSERT_NE(wetland, grass);
    constexpr uint32_t kCell = 3;
    constexpr uint32_t kSaved = 4;
    constexpr uint32_t kMore = 26;

    HydroSaveWorld a(slot);   // the uninterrupted run with the Wetland cell
    a.Announce(5);
    ASSERT_TRUE(a.stage.QueueBiomeChange(kCell, wetland));
    StepScripted(a, 1, kSaved);
    ASSERT_EQ(wetland, a.stage.ReadableSim()->Terrain().biome[kCell]);
    ASSERT_TRUE(a.Save().Ok());

    HydroSaveWorld control(WsTest::UniqueSlot());   // the same weeks with the cell left Grassland
    control.Announce(5);
    StepScripted(control, 1, kSaved);
    ASSERT_EQ(grass, control.stage.ReadableSim()->Terrain().biome[kCell]);

    HydroSaveWorld b(slot);
    b.Announce(5);   // World Generation (the source) says Grassland
    ASSERT_EQ(grass, b.stage.ReadableSim()->Terrain().biome[kCell]);
    ASSERT_TRUE(b.Load().Ok());
    EXPECT_EQ(wetland, b.stage.ReadableSim()->Terrain().biome[kCell]) << "the record's biome is authoritative";

    StepScripted(a, kSaved + 1, kMore);
    StepScripted(b, kSaved + 1, kMore);
    StepScripted(control, kSaved + 1, kMore);
    EXPECT_EQ(wetland, b.stage.ReadableSim()->Terrain().biome[kCell]);
    EXPECT_TRUE(SameCommitted(*a.stage.ReadableSim(), *b.stage.ReadableSim())) << "restored run = uninterrupted Wetland run";
    EXPECT_FALSE(SameCommitted(*control.stage.ReadableSim(), *b.stage.ReadableSim()))
        << "control: a Grassland cell steps differently, so the Wetland capacities were really used";
}

// ---- Task 11: discard paths and the world hash (AC 10, 11) ---------------------------------------------------------------
// A mismatch in dimensions, basin count or (both present) content hash discards the saved state: ONE Warning naming both
// values, a fresh spin-up for the current revision, and the load still succeeds. Absent on either side skips the hash check.
namespace
{
constexpr uint64_t kHashA = 0x1111aaaa2222bbbbull;
constexpr uint64_t kHashB = 0x3333cccc4444ddddull;

// A saved slot of a world stepped `weeks`, built with the given content hash.
void SaveHashedSlot(const std::string& slot, uint64_t hash, uint32_t weeks)
{
    HydroSaveWorld a(slot);
    a.source.contentHash = hash;
    a.Announce(5);
    StepScripted(a, 1, weeks);
    ASSERT_TRUE(a.Save().Ok());
}

// The world source of AC 11: the right size, but its terrain is one Initialise rejects (a flow direction past 6).
class RejectedTerrainSource : public FakeWorldSource
{
public:
    bool GetWorld(CoW::WorldStep::WorldView& view, HydrologyTerrain& terrain, Dia::Core::Containers::String256& err) override
    {
        const bool ok = FakeWorldSource::GetWorld(view, terrain, err);
        terrain.flowDirection[0] = 9;
        return ok;
    }
};

void ExpectOneDiscardWarning(const Dia::CellLayers::Testing::LogCapture& log)
{
    EXPECT_EQ(1u, log.Warnings()) << "exactly one Warning for a discard";
    EXPECT_EQ(1u, log.Warnings("restore discarded"));
}
}

TEST(HydrologyRestoreDiscard, BothPresentContentHashesThatDifferDiscardTheRestoreWithOneWarningNamingBoth)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    SaveHashedSlot(slot, kHashA, 3);
    ASSERT_FALSE(::testing::Test::HasFailure());

    HydroSaveWorld b(slot);
    b.source.contentHash = kHashB;
    b.Announce(5);
    b.logCapture.Clear();
    ASSERT_TRUE(b.Load().Ok());
    b.stage.Update();
    ExpectOneDiscardWarning(b.logCapture);
    EXPECT_EQ(1u, b.logCapture.Warnings("1111aaaa2222bbbb")) << "names the saved hash";
    EXPECT_EQ(1u, b.logCapture.Warnings("3333cccc4444dddd")) << "names the current hash";
    EXPECT_NE(5u, b.stage.RestoredRevision()) << "nothing was restored";
    ASSERT_NE(nullptr, b.stage.ReadableSim());
    EXPECT_EQ(0u, b.stage.ReadableSim()->CommittedWeek()) << "a fresh spin-up, not the saved week 3";
    EXPECT_TRUE(b.stage.IsReadyForRevision(5));
}

TEST(HydrologyRestoreDiscard, AStashedRecordWithADifferentHashIsDiscardedAtTheCompletionAndSpinsUp)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    SaveHashedSlot(slot, kHashA, 3);
    ASSERT_FALSE(::testing::Test::HasFailure());

    HydroSaveWorld b(slot);
    b.source.contentHash = kHashB;
    ASSERT_TRUE(b.Load().Ok());
    ASSERT_TRUE(b.stage.HasStashedRecord());
    b.logCapture.Clear();
    b.Announce(5);
    ExpectOneDiscardWarning(b.logCapture);
    EXPECT_FALSE(b.stage.HasStashedRecord());
    ASSERT_NE(nullptr, b.stage.ReadableSim());
    EXPECT_EQ(0u, b.stage.ReadableSim()->CommittedWeek());
}

TEST(HydrologyRestoreDiscard, TheSameContentHashRestores)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    SaveHashedSlot(slot, kHashA, 3);
    ASSERT_FALSE(::testing::Test::HasFailure());

    HydroSaveWorld b(slot);
    b.source.contentHash = kHashA;
    b.Announce(5);
    b.logCapture.Clear();
    ASSERT_TRUE(b.Load().Ok());
    EXPECT_EQ(0u, b.logCapture.Warnings());
    EXPECT_EQ(5u, b.stage.RestoredRevision());
    EXPECT_EQ(3u, b.stage.ReadableSim()->CommittedWeek());
}

TEST(HydrologyRestoreDiscard, AHashAbsentOnTheSavedSideSkipsTheCheck)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    SaveHashedSlot(slot, 0, 3);
    ASSERT_FALSE(::testing::Test::HasFailure());

    HydroSaveWorld b(slot);
    b.source.contentHash = kHashB;
    b.Announce(5);
    b.logCapture.Clear();
    ASSERT_TRUE(b.Load().Ok());
    EXPECT_EQ(0u, b.logCapture.Warnings());
    EXPECT_EQ(5u, b.stage.RestoredRevision());
    EXPECT_EQ(3u, b.stage.ReadableSim()->CommittedWeek());
}

TEST(HydrologyRestoreDiscard, AHashAbsentOnTheCurrentSideSkipsTheCheck)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    SaveHashedSlot(slot, kHashA, 3);
    ASSERT_FALSE(::testing::Test::HasFailure());

    HydroSaveWorld b(slot);
    b.source.contentHash = 0;
    b.Announce(5);
    b.logCapture.Clear();
    ASSERT_TRUE(b.Load().Ok());
    EXPECT_EQ(0u, b.logCapture.Warnings());
    EXPECT_EQ(5u, b.stage.RestoredRevision());
    EXPECT_EQ(3u, b.stage.ReadableSim()->CommittedWeek());
}

TEST(HydrologyRestoreDiscard, SerializeWritesTheStagesContentHashIntoTheHeader)
{
    HydroSaveWorld w(WsTest::UniqueSlot());
    w.source.contentHash = kHashA;
    w.Announce(5);
    StepScripted(w, 1, 1);
    const Json::Value record = w.Record();
    ASSERT_TRUE(record["ready"].asBool());
    EXPECT_EQ(static_cast<Json::UInt64>(kHashA), record["world_hash"].asUInt64());
}

TEST(HydrologyRestoreDiscard, TheRealHexContentHashParsesToTheHeaderWorldHash)
{
    // The real formatting path: WorldContentHash of a small hand-built world document (16 lower-case hex digits), parsed the
    // way the world source parses GetWorldContentHash() (which returns exactly that function's text).
    Json::Value doc(Json::objectValue);
    doc["width"] = static_cast<Json::UInt>(kW);
    doc["height"] = static_cast<Json::UInt>(kH);
    doc["seed"] = 7;
    const std::string text = Draoi::HexWorld::AssetBundle::WorldContentHash(doc);
    ASSERT_EQ(16u, text.size());
    const uint64_t parsed = CoW::Hydrology::ParseWorldContentHash(text);
    ASSERT_NE(0u, parsed);

    HydroSaveWorld w(WsTest::UniqueSlot());
    w.source.contentHash = parsed;
    w.Announce(5);
    StepScripted(w, 1, 1);
    const Json::Value record = w.Record();
    char back[17];
    snprintf(back, sizeof(back), "%016llx", static_cast<unsigned long long>(record["world_hash"].asUInt64()));
    EXPECT_EQ(text, std::string(back)) << "the header holds exactly the parsed hash";
    EXPECT_EQ(static_cast<Json::UInt64>(parsed), record["world_hash"].asUInt64());
}

TEST(HydrologyRestoreDiscard, ParseWorldContentHashTakesOnlySixteenHexDigits)
{
    EXPECT_EQ(0x0123456789abcdefull, CoW::Hydrology::ParseWorldContentHash("0123456789abcdef"));
    EXPECT_EQ(0xffffffffffffffffull, CoW::Hydrology::ParseWorldContentHash("ffffffffffffffff"));
    EXPECT_EQ(0u, CoW::Hydrology::ParseWorldContentHash(""));
    EXPECT_EQ(0u, CoW::Hydrology::ParseWorldContentHash("0123456789abcde"));
    EXPECT_EQ(0u, CoW::Hydrology::ParseWorldContentHash("0123456789abcdef0"));
    EXPECT_EQ(0u, CoW::Hydrology::ParseWorldContentHash("0123456789abcdeg"));
    EXPECT_EQ(0u, CoW::Hydrology::ParseWorldContentHash("0000000000000000"));
}

TEST(HydrologyRestoreDiscard, ADimensionMismatchDiscardsWithOneWarningNamingBothSizes)
{
    HydroSaveWorld w(WsTest::UniqueSlot());
    w.Announce(5);
    StepScripted(w, 1, 2);
    Json::Value record = w.Record();
    ASSERT_TRUE(record["ready"].asBool());
    record["width"] = static_cast<Json::UInt>(kW + 2);
    w.logCapture.Clear();
    EXPECT_EQ(CoW::WorldStep::RestoreResult::kDiscarded, w.stage.Restore(record));
    ExpectOneDiscardWarning(w.logCapture);
    EXPECT_EQ(1u, w.logCapture.Warnings("12x8")) << "the saved size";
    EXPECT_EQ(1u, w.logCapture.Warnings("10x8")) << "the world size";
    EXPECT_FALSE(w.stage.HasActive());
    w.stage.Update();
    EXPECT_TRUE(w.stage.HasPending()) << "a fresh spin-up for the current revision";
    EXPECT_TRUE(w.stage.IsReadyForRevision(5));
}

TEST(HydrologyRestoreDiscard, ABasinCountMismatchDiscardsWithOneWarningNamingBothCounts)
{
    HydroSaveWorld w(WsTest::UniqueSlot());
    w.Announce(5);
    StepScripted(w, 1, 2);
    Json::Value record = w.Record();
    ASSERT_TRUE(record["ready"].asBool());
    const uint32_t worldBasins = record["basin_count"].asUInt();
    const uint32_t savedBasins = worldBasins + 500;
    record["basin_count"] = static_cast<Json::UInt>(savedBasins);
    w.logCapture.Clear();
    EXPECT_EQ(CoW::WorldStep::RestoreResult::kDiscarded, w.stage.Restore(record));
    ExpectOneDiscardWarning(w.logCapture);
    EXPECT_EQ(1u, w.logCapture.Warnings(std::to_string(savedBasins).c_str())) << "the saved count";
    EXPECT_EQ(1u, w.logCapture.Warnings(("world's " + std::to_string(worldBasins)).c_str())) << "the world's count";
    EXPECT_FALSE(w.stage.HasActive());
    w.stage.Update();
    EXPECT_TRUE(w.stage.HasPending());
    EXPECT_TRUE(w.stage.IsReadyForRevision(5));
}

TEST(HydrologyRestoreDiscard, AWorldWhoseTerrainInitialiseRejectsTakesTheDiscardPathWithoutACrash)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    SaveHashedSlot(slot, 0, 3);
    ASSERT_FALSE(::testing::Test::HasFailure());

    HydroSaveWorld b(slot);
    RejectedTerrainSource bad;
    b.stage.SetWorldSource(&bad);
    ASSERT_TRUE(b.Load().Ok());   // stashed: no world yet
    ASSERT_TRUE(b.stage.HasStashedRecord());
    b.Announce(5);                // the restore's Initialise rejects the terrain: discard, then the spin-up rejects it too
    EXPECT_FALSE(b.stage.HasStashedRecord());
    EXPECT_FALSE(b.stage.HasActive());
    EXPECT_EQ(nullptr, b.stage.CommittedSim()) << "no restored state";
    EXPECT_FALSE(b.stage.IsReadyForRevision(5));
    EXPECT_GE(b.logCapture.Warnings("restore discarded"), 1u);
}

// ---- Task 12: params_hash (AC 12, AC 32) ---------------------------------------------------------------------------------
// The saved params_hash is the hash of the parameters the committed state was computed under (the latched snapshot), not of
// a reload queued or applied for a step still in flight. A mismatch on load is one Warning + Degraded; the run continues
// under the current parameters and the stored water is not rescaled.
namespace
{
std::string ReadHydroParamsSidecar()
{
    std::error_code ec;
    std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
    while (!dir.empty())
    {
        const std::filesystem::path candidate = dir / "Cluiche/Assets/CoW/Global/Hydrology/hydro_parameters.schema.json";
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
    ADD_FAILURE() << "hydrology parameter sidecar not found";
    return std::string();
}

class ParamSidecarSource : public CoW::Hydrology::IHydrologySidecarSource
{
public:
    bool Read(std::string& out, std::string&) override
    {
        static const std::string text = ReadHydroParamsSidecar();
        out = text;
        return true;
    }
};

Json::Value FreezePack(double rate)
{
    Json::Value pack(Json::objectValue);
    pack["format"] = "draoi.hydro_params";
    pack["version"] = 1;
    pack["freeze.rate"] = rate;
    return pack;
}

// Loads the shipped sidecar (plus optional packs) into the world's stage, before the first announce.
bool LoadHydroParams(HydroSaveWorld& w, ParamSidecarSource& source, const std::vector<Json::Value>& packs = {})
{
    w.stage.SetSidecarSource(&source);
    w.stage.SetActivePacks(packs);
    CoW::Hydrology::ParamError err;
    const bool ok = w.stage.LoadParameters(err);
    EXPECT_TRUE(ok) << err.key << ": " << err.reason;
    return ok;
}

bool IsDegraded(HydroSaveWorld& w) { return w.stage.GetHealth().status == Dia::Observation::Health::HealthStatus::kDegraded; }

// Saves a world stepped under `packs`; returns the saved hash.
uint64_t SaveUnderHydroParams(const std::string& slot, const std::vector<Json::Value>& packs)
{
    ParamSidecarSource source;
    HydroSaveWorld a(slot);
    LoadHydroParams(a, source, packs);
    a.Announce(5);
    StepScripted(a, 1, 3);
    EXPECT_TRUE(a.Save().Ok());
    return a.Record()["params_hash"].asUInt64();
}
}

TEST(HydrologyParamsHash, SavedHashIsTheLatchedSnapshotsHashAndIgnoresAQueuedReloadOrASetAppliedForAStepInFlight)
{
    ParamSidecarSource source;
    HydroSaveWorld a(WsTest::UniqueSlot());
    ASSERT_TRUE(LoadHydroParams(a, source));
    a.Announce(5);
    StepScripted(a, 1, 2);
    const uint64_t committedHash = a.stage.ParametersHash();
    ASSERT_NE(0u, committedHash);
    EXPECT_EQ(committedHash, a.Record()["params_hash"].asUInt64());

    // A reload queued but not applied does not change the saved value.
    ASSERT_TRUE(a.stage.QueueReload());
    EXPECT_EQ(committedHash, a.Record()["params_hash"].asUInt64());

    // A queued set applied at Capture changes the live hash, but the committed state is still the previous step's.
    CoW::Hydrology::ParamError err;
    ASSERT_TRUE(a.stage.QueueParameterSet("freeze.rate", 0.9f, err));
    ScriptWeek(a.view, 3);
    a.stage.Capture(static_cast<Dia::DeferredStep::StepKey>(3 * 7));
    const uint64_t liveHash = a.stage.ParametersHash();
    ASSERT_NE(committedHash, liveHash);
    EXPECT_EQ(committedHash, a.Record()["params_hash"].asUInt64()) << "the step in flight is not committed yet";

    Dia::ParallelExecutor::SerialExecutor executor;
    a.stage.Run(executor);
    a.stage.Commit();
    EXPECT_EQ(liveHash, a.Record()["params_hash"].asUInt64()) << "the committed state now carries the latched snapshot's hash";
}

TEST(HydrologyParamsHash, LoadWithEqualParametersGivesNoWarningAndIsNotDegraded)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    SaveUnderHydroParams(slot, {});
    ASSERT_FALSE(::testing::Test::HasFailure());

    ParamSidecarSource source;
    HydroSaveWorld b(slot);
    ASSERT_TRUE(LoadHydroParams(b, source));
    b.Announce(5);
    b.logCapture.Clear();
    ASSERT_TRUE(b.Load().Ok());
    EXPECT_EQ(0u, b.logCapture.Warnings());
    EXPECT_FALSE(IsDegraded(b));
    EXPECT_EQ(5u, b.stage.RestoredRevision());
}

TEST(HydrologyParamsHash, LoadUnderDifferentParametersWarnsOnceDegradesKeepsTheStoredWaterAndRunsOnCurrentParameters)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    const uint64_t savedHash = SaveUnderHydroParams(slot, {});
    ASSERT_FALSE(::testing::Test::HasFailure());
    HydroSnap saved;
    {
        // The saved committed state, as a fresh world restoring it under the SAME parameters sees it.
        ParamSidecarSource source;
        HydroSaveWorld same(slot);
        ASSERT_TRUE(LoadHydroParams(same, source));
        same.Announce(5);
        ASSERT_TRUE(same.Load().Ok());
        saved = Take(same.stage);
    }

    ParamSidecarSource source;
    HydroSaveWorld b(slot);
    ASSERT_TRUE(LoadHydroParams(b, source, { FreezePack(0.9) }));
    ASSERT_NE(savedHash, b.stage.ParametersHash());
    b.Announce(5);
    b.logCapture.Clear();
    ASSERT_TRUE(b.Load().Ok());
    EXPECT_EQ(1u, b.logCapture.Warnings());
    EXPECT_EQ(1u, b.logCapture.Warnings("params_hash"));
    EXPECT_TRUE(IsDegraded(b));
    EXPECT_EQ(5u, b.stage.RestoredRevision());
    EXPECT_TRUE(saved == Take(b.stage)) << "the stored water is restored as saved, not rescaled";

    StepScripted(b, 4, 1);
    EXPECT_FLOAT_EQ(0.9f, b.stage.LastLatchedParameters().freezeRate) << "the run continues under the current parameters";
    EXPECT_EQ(4u, b.stage.ReadableSim()->CommittedWeek());
    EXPECT_TRUE(IsDegraded(b));
}

TEST(HydrologyParamsHash, AFollowingReloadOrPackApplyClearsDegraded)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    SaveUnderHydroParams(slot, {});
    ASSERT_FALSE(::testing::Test::HasFailure());

    for (int viaReload = 0; viaReload < 2; ++viaReload)
    {
        SCOPED_TRACE(viaReload);
        ParamSidecarSource source;
        HydroSaveWorld b(slot);
        ASSERT_TRUE(LoadHydroParams(b, source, { FreezePack(0.9) }));
        b.Announce(5);
        ASSERT_TRUE(b.Load().Ok());
        ASSERT_TRUE(IsDegraded(b));
        CoW::Hydrology::ParamError err;
        if (viaReload) { ASSERT_TRUE(b.stage.QueueReload()); }
        else { ASSERT_TRUE(b.stage.QueueParameterPack(FreezePack(0.8), err)); }
        StepScripted(b, 4, 1);
        EXPECT_FALSE(IsDegraded(b));
    }
}

TEST(HydrologyParamsHash, AResaveRightAfterARestoreWritesTheLoadedHashEvenUnderDifferentParameters)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    const uint64_t savedHash = SaveUnderHydroParams(slot, {});
    ASSERT_FALSE(::testing::Test::HasFailure());

    ParamSidecarSource source;
    HydroSaveWorld b(slot);
    ASSERT_TRUE(LoadHydroParams(b, source, { FreezePack(0.9) }));
    ASSERT_NE(savedHash, b.stage.ParametersHash());
    b.Announce(5);
    ASSERT_TRUE(b.Load().Ok());
    ASSERT_EQ(5u, b.stage.RestoredRevision());
    EXPECT_EQ(savedHash, b.Record()["params_hash"].asUInt64()) << "the restored state was computed under the saved parameters";
}

// ---- Task 13: idempotent re-announce (AC 13) -----------------------------------------------------------------------------
// The base rule (WorldStepStageBase step 7) and the stage's own ingested-revision guard are proved elsewhere; these tests
// assert hydrology's outcome: the restored revision announced again changes nothing, a greater revision spins up afresh.
namespace
{
void ExpectReannounceIgnoredThenGreaterRevisionSpinsUp(bool stashedFirst, bool forgetIngested)
{
    SCOPED_TRACE(std::string(stashedFirst ? "stashed" : "live") + (forgetIngested ? ",base-rule" : ",real-path"));
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    {
        HydroSaveWorld a(slot);
        a.Announce(5);
        StepScripted(a, 1, 3);
        ASSERT_TRUE(a.Save().Ok());
    }
    HydroSaveWorld b(slot);
    Draoi::HexWorld::Hydrology::FixedWaterInput fixed(kN);
    ASSERT_TRUE(fixed.SetConstant(0.3f, 0.6f));
    b.stage.SetFixedInput(&fixed);
    b.stage.SetSpinUpWeeks(6);
    uint32_t spinUpWeeks = 0;
    b.stage.SetSpinUpCancelProbeForTest([&](uint32_t) { ++spinUpWeeks; return false; });

    if (stashedFirst)
    {
        ASSERT_TRUE(b.Load().Ok());
        ASSERT_TRUE(b.stage.HasStashedRecord());
        b.Announce(5);   // applies the stash
    }
    else
    {
        b.Announce(5);
        ASSERT_GT(spinUpWeeks, 0u) << "control: the live announce spun up";
        ASSERT_TRUE(b.Load().Ok());
    }
    ASSERT_EQ(5u, b.stage.RestoredRevision());
    ASSERT_NE(nullptr, b.stage.ReadableSim());
    ASSERT_EQ(3u, b.stage.ReadableSim()->CommittedWeek());
    const HydrologySimulation* restoredSim = b.stage.ReadableSim();
    const HydroSnap afterRestore = Take(b.stage);
    const uint32_t spinUpAfterRestore = spinUpWeeks;
    const auto healthAfterRestore = b.stage.GetHealth().status;

    if (forgetIngested) { b.stage.ForgetIngestedRevisionForTest(); }   // reach the base's step-7 rule itself
    b.Announce(5);
    EXPECT_EQ(spinUpAfterRestore, spinUpWeeks) << "no spin-up job ran";
    EXPECT_FALSE(b.stage.SpinUpRunning());
    EXPECT_FALSE(b.stage.HasPending());
    EXPECT_EQ(restoredSim, b.stage.ReadableSim()) << "the restored sim object is untouched";
    EXPECT_TRUE(afterRestore == Take(b.stage)) << "committed state is bit-identical to right after the restore";
    EXPECT_EQ(3u, b.stage.ReadableSim()->CommittedWeek());
    EXPECT_EQ(healthAfterRestore, b.stage.GetHealth().status);
    EXPECT_TRUE(b.stage.IsReadyForRevision(5));

    b.Announce(6);
    EXPECT_GT(spinUpWeeks, spinUpAfterRestore) << "a fresh spin-up job ran";
    ASSERT_NE(nullptr, b.stage.ReadableSim());
    EXPECT_TRUE(b.stage.IsReadyForRevision(6));
    EXPECT_NE(3u, b.stage.ReadableSim()->CommittedWeek()) << "the state was replaced by the spun-up one, not the saved week 3";
    EXPECT_FALSE(afterRestore == Take(b.stage));
}
}

TEST(HydrologyReannounce, LiveRestoreThenSameRevisionIsIgnoredAndAGreaterRevisionSpinsUp)
{
    ExpectReannounceIgnoredThenGreaterRevisionSpinsUp(false, false);
}

TEST(HydrologyReannounce, StashedRestoreThenSameRevisionIsIgnoredAndAGreaterRevisionSpinsUp)
{
    ExpectReannounceIgnoredThenGreaterRevisionSpinsUp(true, false);
}

TEST(HydrologyReannounce, LiveRestoreSameRevisionReachingTheBaseRuleIsIgnoredAndAGreaterRevisionSpinsUp)
{
    ExpectReannounceIgnoredThenGreaterRevisionSpinsUp(false, true);
}

TEST(HydrologyReannounce, StashedRestoreSameRevisionReachingTheBaseRuleIsIgnoredAndAGreaterRevisionSpinsUp)
{
    ExpectReannounceIgnoredThenGreaterRevisionSpinsUp(true, true);
}

// ---- Hydrology save, plan task 21: edge cases through the real participant (suite HydrologySaveEdges) ------------------------
// Worlds of other sizes than the 10 x 8 fixture world: a terrain-driven source and a view of any cell count, otherwise the
// HydroSaveWorld wiring (real stage, real participant, real SaveManager, real JSON text).
namespace
{
class TerrainSource : public IHydrologyWorldSource
{
public:
    explicit TerrainSource(const HydrologyTerrain& t) : terrain(t) {}
    bool GetWorld(CoW::WorldStep::WorldView& view, HydrologyTerrain& out, Dia::Core::Containers::String256&) override
    {
        out = HydrologyTerrain(terrain);   // copy-construct then move: copy-assigning a terrain into a fresh one leaves its arrays empty
        view.present = true;
        view.width = terrain.width;
        view.height = terrain.height;
        view.contentHash = 0;
        return true;
    }
    HydrologyTerrain terrain;
};

class SizedView : public IWeatherWorkingView
{
public:
    explicit SizedView(uint32_t cells) : n(cells), water(cells, 0.3f), temp(cells, 0.6f), snow(cells, 0.0f), glacier(cells, 0.0f) {}
    bool GetWorkingOutput(WeatherWorkingPointers& out) const override
    {
        out.waterToGround = water.data();
        out.temperature = temp.data();
        out.snowPack = snow.data();
        out.glacierInput = glacier.data();
        out.cellCount = n;
        return true;
    }
    bool FillGroundWaterInfluence(Dia::Core::Containers::DynamicArray<float>&) const override { return false; }
    void Script(uint32_t week)
    {
        for (uint32_t i = 0; i < n; ++i)
        {
            water[i] = 0.05f + 0.04f * static_cast<float>((week + i) % 9);
            temp[i] = 0.2f + 0.05f * static_cast<float>((week / 4 + i) % 12);
        }
    }
    uint32_t n;
    std::vector<float> water, temp, snow, glacier;
};

struct EdgeWorld
{
    EdgeWorld(const std::string& slotName, const HydrologyTerrain& t)
        : slotId(slotName.c_str())
        , saveConfig{ "temp/worldstep_save_tests/", "slot_{id}.sav", 0, Dia::SaveGame::SaveFormat::Json }
        , source(t)
        , view(static_cast<uint32_t>(t.width) * t.height)
        , participant(stage)
        , saveId(CoW::World::SaveId(CoW::World::kHydro).c_str())
    {
        _mkdir("temp");
        _mkdir("temp/worldstep_save_tests");
        stage.SetWorldSource(&source);
        stage.SetRegistry(&T::ShippedBiomeRegistry());
        stage.SetParametersForTest(params);
        stage.SetGenerationHold(&hold);
        stage.SetLaunchMode(HydrologyStage::LaunchMode::kSynchronous);
        stage.SetWeatherView(&view);
        EXPECT_TRUE(PublishHydroSidecar(schema, ReadHydroStateSidecar()));
        Draoi::HexWorld::SaveError err;
        EXPECT_TRUE(participant.ConfigureSchema(schema, err)) << err.field.AsCStr() << ": " << err.reason.AsCStr();
        manager.Init(saveConfig, registry);
        registry.Register(saveId, &participant);
        stage.Start();
    }
    ~EdgeWorld()
    {
        registry.Unregister(saveId);
        stage.Stop();
    }

    void Announce(uint32_t revision)
    {
        stage.OnWorldComplete(revision);
        stage.Update();
    }
    void StepWeeks(uint32_t firstWeek, uint32_t count)
    {
        Dia::ParallelExecutor::SerialExecutor executor;
        for (uint32_t i = 0; i < count; ++i)
        {
            view.Script(firstWeek + i);
            stage.Capture(static_cast<Dia::DeferredStep::StepKey>((firstWeek + i) * 7));
            stage.Run(executor);
            stage.Commit();
        }
    }
    Dia::SaveGame::SaveResult Save() { return manager.Save(slotId); }
    Dia::SaveGame::LoadResult Load() { return manager.Load(slotId); }

    // The participant's raw JSON text (what a save writes) and the same parsed.
    std::string RecordText()
    {
        Dia::SaveGame::SaveContext ctx;
        participant.Serialize(ctx);
        return Draoi::HexWorld::Serialize(ctx.Root());
    }
    Json::Value Record()
    {
        Json::Value parsed;
        Json::Reader reader;
        EXPECT_TRUE(reader.parse(RecordText(), parsed));
        return parsed;
    }
    // SaveManager's order for one participant: Validate, then Deserialize.
    bool LoadRecord(const Json::Value& record)
    {
        Dia::SaveGame::LoadContext validateCtx(record);
        if (!participant.Validate(validateCtx)) { return false; }
        Dia::SaveGame::LoadContext ctx(record);
        participant.Deserialize(ctx);
        return true;
    }

    Dia::CellLayers::Testing::LogCapture logCapture{ "HYD" };
    HydrologyParameters params = Draoi::HexWorld::Hydrology::MakeTestParameters(T::ShippedBiomeRegistry());
    Dia::Core::StringCRC slotId;
    Dia::SaveGame::SaveConfig saveConfig;
    TerrainSource source;
    FakeHold hold;
    SizedView view;
    HydrologyStage stage;
    Dia::ValueSchema::ValueSchemaRegistry schema;
    Dia::SaveGame::SaveRegistry registry;
    Dia::SaveGame::SaveManager manager;
    CoW::Hydrology::HydrologySaveParticipant participant;
    Dia::Core::StringCRC saveId;
};

HydrologyTerrain LandBlank(uint32_t width, uint32_t height)
{
    HydrologyTerrain t = Draoi::HexWorld::Hydrology::TestGridDetail::BlankSized(width, height);
    const Draoi::HexWorld::BiomeIndex land = T::B("Biome.Grassland");
    for (uint32_t i = 0; i < t.biome.Size(); ++i) { t.biome[i] = land; }
    return t;
}

// `basins` single-cell lake basins, 32 to a column (rows 0,2,..,62, spill cell just south), on a 130 x 64 grid.
HydrologyTerrain ManyLakes(uint32_t basins)
{
    HydrologyTerrain t = LandBlank(130, 64);
    const float bed[1] = { 8.0f };
    t.basins.Reserve(basins + 8);   // the terrain grids reserve 16 basin records; Add does not grow
    for (uint32_t k = 0; k < basins; ++k)
    {
        Draoi::HexWorld::Hydrology::TestGridDetail::AddColumnBasin(t, k / 32u, (k % 32u) * 2u, 1, bed, 9.0f, true);
    }
    t.basinsFromLakesOnly = true;
    return t;
}

// Saves a world stepped `savedWeeks`, loads the record into a fresh world announced the same way, checks the restored state is
// the saved state, steps both `follow` more weeks and checks them equal after each. Returns the saved record.
Json::Value ExpectParticipantRoundTrip(const HydrologyTerrain& terrain, uint32_t savedWeeks, uint32_t follow)
{
    Json::Value record;
    const uint32_t cells = static_cast<uint32_t>(terrain.width) * terrain.height;
    EdgeWorld a(WsTest::UniqueSlot("a"), terrain);
    a.Announce(5);
    a.StepWeeks(1, savedWeeks);
    record = a.Record();
    EXPECT_TRUE(record["ready"].asBool());
    EXPECT_EQ(cells, record["cell_count"].asUInt());
    EXPECT_EQ(static_cast<Json::UInt64>(savedWeeks) * 7u, record["step_day"].asUInt64());
    if (::testing::Test::HasFailure()) { return record; }
    const uint32_t basins = record["basin_count"].asUInt();
    for (uint32_t i = 0; i < CoW::Hydrology::kHydrologySaveFieldCount; ++i)
    {
        const CoW::WorldStep::FieldDecl& d = CoW::Hydrology::HydrologySaveFieldDecls()[i];
        EXPECT_EQ(d.scope == Draoi::HexWorld::SavedScope::PerBasin ? basins : cells, record[d.name].size()) << d.name;
    }

    EdgeWorld fresh(WsTest::UniqueSlot("f"), terrain);
    fresh.Announce(5);
    EdgeWorld b(WsTest::UniqueSlot("b"), terrain);
    b.Announce(5);
    EXPECT_TRUE(b.LoadRecord(record));
    EXPECT_TRUE(b.stage.HasActive());
    EXPECT_FALSE(b.stage.SpinUpRunning());
    EXPECT_EQ(5u, b.stage.RestoredRevision());
    EXPECT_TRUE(b.stage.IsReadyForRevision(5));
    if (a.stage.ReadableSim() == nullptr || b.stage.ReadableSim() == nullptr || fresh.stage.ReadableSim() == nullptr)
    {
        ADD_FAILURE() << "a world has no readable sim";
        return record;
    }
    EXPECT_EQ(static_cast<uint64_t>(savedWeeks), b.stage.ReadableSim()->CommittedWeek());
    EXPECT_TRUE(SameCommitted(*a.stage.ReadableSim(), *b.stage.ReadableSim())) << "the restored state is the saved state";
    EXPECT_FALSE(SameCommitted(*fresh.stage.ReadableSim(), *b.stage.ReadableSim())) << "control: the record carried something";
    EXPECT_EQ(Draoi::HexWorld::Serialize(record), Draoi::HexWorld::Serialize(b.Record()));
    for (uint32_t i = 0; i < follow; ++i)
    {
        a.StepWeeks(savedWeeks + 1 + i, 1);
        b.StepWeeks(savedWeeks + 1 + i, 1);
        EXPECT_TRUE(SameCommitted(*a.stage.ReadableSim(), *b.stage.ReadableSim())) << "follow week " << i;
    }
    EXPECT_EQ(Draoi::HexWorld::Serialize(a.Record()), Draoi::HexWorld::Serialize(b.Record()));
    return record;
}

// Adds one more cell to a record: width becomes `newWidth`, height 1, every cell array and the biome array grow by one.
Json::Value WithOneMoreCell(const Json::Value& record, uint32_t newWidth)
{
    Json::Value out = record;
    out["width"] = newWidth;
    out["height"] = 1u;
    out["cell_count"] = newWidth;
    for (uint32_t i = 0; i < CoW::Hydrology::kHydrologySaveFieldCount; ++i)
    {
        const CoW::WorldStep::FieldDecl& d = CoW::Hydrology::HydrologySaveFieldDecls()[i];
        if (d.scope == Draoi::HexWorld::SavedScope::PerCell) { out[d.name].append(0.0); }
    }
    out["biome"].append(0u);
    return out;
}
}

TEST(HydrologySaveEdges, OneCellWorldRoundTripsThroughTheParticipantAndResumesBitIdentical)
{
    const Json::Value record = ExpectParticipantRoundTrip(LandBlank(1, 1), 3, 13);
    EXPECT_EQ(1u, record["width"].asUInt());
    EXPECT_EQ(1u, record["height"].asUInt());
    EXPECT_EQ(1u, record["biome"].size());
    EXPECT_EQ(0u, record["basin_count"].asUInt());
    EXPECT_GT(record["soil_moisture"][0u].asDouble(), 0.0) << "the single cell holds real water";
}

TEST(HydrologySaveEdges, OneCellWorldSurvivesTheRealSaveManagerLoad)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    const HydrologyTerrain t = LandBlank(1, 1);
    EdgeWorld a(slot, t);
    a.Announce(5);
    a.StepWeeks(1, 3);
    ASSERT_TRUE(a.Save().Ok());
    EdgeWorld b(slot, t);
    b.Announce(5);
    ASSERT_TRUE(b.Load().Ok());
    ASSERT_NE(nullptr, b.stage.ReadableSim());
    EXPECT_EQ(3u, b.stage.ReadableSim()->CommittedWeek());
    EXPECT_TRUE(SameCommitted(*a.stage.ReadableSim(), *b.stage.ReadableSim()));
    EXPECT_EQ(1u, b.stage.ReadableSim()->Fields().CellCount());
}

TEST(HydrologySaveEdges, TwoCellWorldsRoundTripThroughTheParticipantAndResumeBitIdentical)
{
    for (uint32_t wide = 0; wide < 2; ++wide)
    {
        SCOPED_TRACE(wide ? "2x1" : "1x2");
        const Json::Value record = ExpectParticipantRoundTrip(wide ? LandBlank(2, 1) : LandBlank(1, 2), 3, 13);
        EXPECT_EQ(2u, record["cell_count"].asUInt());
        EXPECT_EQ(2u, record["biome"].size());
    }
}

TEST(SLOW_HydrologySaveEdges, A65536CellWorldRoundTripsAnd65537CellsAreRefusedWithNothingChanged)
{
    // One full-cap world, kept lean (Debug): one stepped week, one record text, one load.
    const HydrologyTerrain t = LandBlank(256, 256);
    EdgeWorld a(WsTest::UniqueSlot("a"), t);
    a.Announce(5);
    a.StepWeeks(1, 1);
    const std::string text = a.RecordText();
    Json::Value record;
    Json::Reader reader;
    ASSERT_TRUE(reader.parse(text, record));
    ASSERT_TRUE(record["ready"].asBool());
    ASSERT_EQ(65536u, record["cell_count"].asUInt());
    EXPECT_EQ(256u, record["width"].asUInt());
    EXPECT_EQ(65536u, record["biome"].size());
    EXPECT_EQ(65536u, record["soil_moisture"].size());
    EXPECT_EQ(7u, record["step_day"].asUInt());
    EXPECT_GT(text.size(), 1024u * 1024u) << "a real full-cap record";
    EXPECT_LT(text.size(), static_cast<size_t>(Dia::SaveGame::SaveContext::kBufferSize)) << "fits the save buffer";

    EdgeWorld b(WsTest::UniqueSlot("b"), t);
    b.Announce(5);
    const HydrologySimulation* fresh = b.stage.ReadableSim();
    ASSERT_NE(nullptr, fresh);
    EXPECT_EQ(0u, fresh->CommittedWeek());
    ASSERT_TRUE(b.LoadRecord(record));
    ASSERT_TRUE(b.stage.HasActive());
    ASSERT_NE(nullptr, b.stage.ReadableSim());
    EXPECT_EQ(1u, b.stage.ReadableSim()->CommittedWeek());
    EXPECT_EQ(65536u, b.stage.ReadableSim()->Fields().CellCount());
    EXPECT_TRUE(SameCommitted(*a.stage.ReadableSim(), *b.stage.ReadableSim())) << "every one of the 65,536 cells restored";
    EXPECT_EQ(text, b.RecordText());

    // 65,537 cells (one more than the cap) is refused naming cell_count, and the loaded state is untouched.
    b.logCapture.Clear();
    EXPECT_FALSE(b.LoadRecord(WithOneMoreCell(record, 65537u)));
    EXPECT_GE(b.logCapture.Errors("cell_count"), 1u) << "names the field";
    EXPECT_TRUE(b.stage.IsReadyForRevision(5));
    EXPECT_EQ(1u, b.stage.ReadableSim()->CommittedWeek());
    EXPECT_TRUE(SameCommitted(*a.stage.ReadableSim(), *b.stage.ReadableSim()));
}

TEST(HydrologySaveEdges, ABasinFreeLakesOnlyWorldRoundTripsWithEmptyBasinArrays)
{
    HydrologyTerrain t = LandBlank(8, 8);
    t.basinsFromLakesOnly = true;
    const Json::Value record = ExpectParticipantRoundTrip(t, 3, 13);
    EXPECT_EQ(0u, record["basin_count"].asUInt());
    ASSERT_TRUE(record["volume"].isArray());
    EXPECT_EQ(0u, record["volume"].size());
    ASSERT_TRUE(record["ice_fraction"].isArray());
    EXPECT_EQ(0u, record["ice_fraction"].size());
}

TEST(HydrologySaveEdges, AWorldWhoseOnlyBasinIsADroppedTinyDepressionSavesZeroBasinsAndLoads)
{
    HydrologyTerrain t = LandBlank(10, 8);
    const float beds[2] = { 9.0f - 0.015625f, 9.0f - 0.015625f };   // capacity 0.625: dropped as a tiny depression
    Draoi::HexWorld::Hydrology::TestGridDetail::AddColumnBasin(t, 1, 1, 2, beds, 9.0f, false);
    ASSERT_EQ(1u, t.basins.Size());
    const Json::Value record = ExpectParticipantRoundTrip(t, 3, 5);
    EXPECT_EQ(0u, record["basin_count"].asUInt()) << "working basins, not the terrain's basin table";
}

TEST(SLOW_HydrologySaveEdges, A4096BasinWorldRoundTripsAnd4097BasinsAreRefusedWithNothingChanged)
{
    const HydrologyTerrain t = ManyLakes(4096);
    const Json::Value record = ExpectParticipantRoundTrip(t, 2, 1);
    ASSERT_EQ(4096u, record["basin_count"].asUInt());
    ASSERT_EQ(4096u, record["volume"].size());
    ASSERT_EQ(4096u, record["ice_fraction"].size());
    double total = 0.0;
    for (Json::ArrayIndex i = 0; i < record["volume"].size(); ++i) { total += record["volume"][i].asDouble(); }
    EXPECT_GT(total, 0.0) << "real lake volumes, not an empty array";

    EdgeWorld w(WsTest::UniqueSlot(), t);
    w.Announce(5);
    w.StepWeeks(1, 1);
    const HydroSnap before = Take(w.stage);
    Json::Value tooMany = record;
    tooMany["basin_count"] = 4097u;
    tooMany["volume"].append(1.0);
    tooMany["ice_fraction"].append(0.0);
    w.logCapture.Clear();
    EXPECT_FALSE(w.LoadRecord(tooMany));
    EXPECT_GE(w.logCapture.Errors("basin_count"), 1u) << "names the field";
    EXPECT_EQ(before, Take(w.stage));
}

namespace
{
// A sim over a save cap must not write a record its own Validate rejects: the save writes exactly ready:false with one
// Error naming the count and the cap, and loading that slot succeeds as a no-op.
void ExpectOverCapSaveIsNotReady(const HydrologyTerrain& t, const char* countAndCapText)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    EdgeWorld a(slot, t);
    a.Announce(5);
    ASSERT_NE(nullptr, a.stage.ReadableSim());
    a.logCapture.Clear();
    ASSERT_TRUE(a.Save().Ok());
    EXPECT_EQ(1u, a.logCapture.Errors()) << "one Error";
    EXPECT_EQ(1u, a.logCapture.Errors(countAndCapText)) << "names the count and the cap";

    EdgeWorld b(slot, t);
    b.Announce(5);
    ASSERT_NE(nullptr, b.stage.ReadableSim());
    b.logCapture.Clear();
    ASSERT_TRUE(b.Load().Ok()) << "the saved slot loads";
    EXPECT_TRUE(SameCommitted(*a.stage.ReadableSim(), *b.stage.ReadableSim())) << "a no-op: b is still the fresh spun-up world";
    EXPECT_EQ(0u, b.logCapture.Errors());
    Dia::SaveGame::SaveContext ctx;
    a.participant.Serialize(ctx);
    EXPECT_FALSE(ctx.Root()["ready"].asBool());
    EXPECT_EQ(1u, ctx.Root().size()) << "exactly ready:false";
}
}

TEST(HydrologySaveEdges, A65537CellWorldSavesReadyFalseWithOneErrorAndLoadsAsANoOp)
{
    ExpectOverCapSaveIsNotReady(LandBlank(257, 256), "65792 cells exceeds the cap of 65536");
}

TEST(HydrologySaveEdges, A4097BasinWorldSavesReadyFalseWithOneErrorAndLoadsAsANoOp)
{
    ExpectOverCapSaveIsNotReady(ManyLakes(4097), "4097 basins exceeds the cap of 4096");
}

namespace
{
const Dia::Core::Containers::DynamicArray<float>* FloatStoreByName(const HydrologySimulation& sim, const std::string& n)
{
    const Draoi::HexWorld::Hydrology::HydrologyFields& f = sim.Fields();
    const Draoi::HexWorld::Hydrology::BasinState& b = sim.Basins();
    if (n == "surface_water") { return &f.surfaceWater; }
    if (n == "soil_moisture") { return &f.soilMoisture; }
    if (n == "ground_water") { return &f.groundWater; }
    if (n == "river_store") { return &f.riverStore; }
    if (n == "river_flow") { return &f.riverFlow; }
    if (n == "mean_flow") { return &f.meanFlow; }
    if (n == "ice") { return &f.ice; }
    if (n == "glacier") { return &f.glacier; }
    if (n == "volume") { return &b.volume; }
    if (n == "ice_fraction") { return &b.iceFraction; }
    return nullptr;
}

uint32_t FloatBitsOf(float v) { uint32_t u; std::memcpy(&u, &v, sizeof(u)); return u; }

// The text of the first element of the named array in a raw record text ("0" for a zero, "-0.0" for a negative zero).
std::string FirstElementText(const std::string& text, const std::string& name)
{
    const std::string key = "\"" + name + "\":[";
    const size_t at = text.find(key);
    if (at == std::string::npos) { return std::string(); }
    const size_t from = at + key.size();
    const size_t to = text.find_first_of(",]", from);
    return text.substr(from, to - from);
}
}

TEST(HydrologySaveEdges, DenormalsLoadBitExactAndMinusZeroIsSavedAsPlusZeroInEveryFloatArray)
{
    const float denormals[] = { 1.0e-45f, 1.17549421e-38f, 2.0e-40f, 5.9e-39f };
    EdgeWorld a(WsTest::UniqueSlot("a"), MakeLandTerrain());
    a.Announce(5);
    a.StepWeeks(1, 2);
    Json::Value record = a.Record();
    const char* names[] = { "surface_water", "soil_moisture", "ground_water", "river_store", "river_flow", "mean_flow", "ice",
                            "glacier", "volume", "ice_fraction" };
    for (const char* name : names)
    {
        ASSERT_TRUE(record[name].isArray()) << name;
        ASSERT_GE(record[name].size(), 3u) << name;
        record[name][0u] = Json::Value(-0.0);
        for (uint32_t k = 1; k < 3; ++k) { record[name][k] = static_cast<double>(denormals[k]); }
    }
    // Through real text, both ways (a denormal and a -0.0 literal must survive the parse).
    Json::Value parsed;
    Json::Reader reader;
    ASSERT_TRUE(reader.parse(Draoi::HexWorld::Serialize(record), parsed));

    EdgeWorld b(WsTest::UniqueSlot("b"), MakeLandTerrain());
    b.Announce(5);
    ASSERT_TRUE(b.LoadRecord(parsed));
    ASSERT_TRUE(b.stage.HasActive());
    for (const char* name : names)
    {
        SCOPED_TRACE(name);
        const Dia::Core::Containers::DynamicArray<float>* store = FloatStoreByName(*b.stage.ReadableSim(), name);
        ASSERT_NE(nullptr, store);
        EXPECT_EQ(0.0f, (*store)[0]) << "-0.0 loads as a zero";
        for (uint32_t k = 1; k < 3; ++k) { EXPECT_EQ(FloatBitsOf(denormals[k]), FloatBitsOf((*store)[k])) << "denormal " << k; }
    }

    // Saved again: the negative zero is written as +0 and the denormals are written back bit-exactly.
    const std::string text = b.RecordText();
    Json::Value again;
    ASSERT_TRUE(reader.parse(text, again));
    EdgeWorld c(WsTest::UniqueSlot("c"), MakeLandTerrain());
    c.Announce(5);
    ASSERT_TRUE(c.LoadRecord(again));
    for (const char* name : names)
    {
        SCOPED_TRACE(name);
        EXPECT_EQ("0", FirstElementText(text, name)) << "-0.0 is written as +0.0";
        const Dia::Core::Containers::DynamicArray<float>* store = FloatStoreByName(*c.stage.ReadableSim(), name);
        ASSERT_NE(nullptr, store);
        EXPECT_EQ(0u, FloatBitsOf((*store)[0])) << "+0.0 bits";
        for (uint32_t k = 1; k < 3; ++k) { EXPECT_EQ(FloatBitsOf(denormals[k]), FloatBitsOf((*store)[k])) << "denormal " << k; }
    }
}

TEST(HydrologySaveEdges, AReadyFalseSaveTakenBeforeTheFirstWorldLoadsIntoAReadyWorldAndTheStageStaysReadyAndKeepsStepping)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    const HydrologyTerrain t = MakeLandTerrain();
    {
        EdgeWorld a(slot, t);   // no world announced yet
        ASSERT_EQ(nullptr, a.stage.ReadableSim());
        ASSERT_TRUE(a.Save().Ok());
        const Json::Value record = a.Record();
        ASSERT_EQ(1u, record.size());
        ASSERT_FALSE(record["ready"].asBool());
    }
    EdgeWorld b(slot, t);
    b.Announce(5);
    b.StepWeeks(1, 3);
    const HydroSnap before = Take(b.stage);
    ASSERT_TRUE(before.hasSim);
    ASSERT_EQ(3u, before.week);
    b.logCapture.Clear();
    ASSERT_TRUE(b.Load().Ok());
    EXPECT_EQ(before, Take(b.stage)) << "the load itself changes no committed value, week or readiness";
    EXPECT_EQ(before.recordText, b.RecordText()) << "the live committed record text is unchanged";
    EXPECT_FALSE(b.stage.SpinUpRunning()) << "no spin-up started over the live sim";
    EXPECT_TRUE(b.stage.IsReadyForRevision(5)) << "never not-ready";
    EXPECT_FALSE(b.stage.HasStashedRecord());
    b.stage.Update();
    EXPECT_TRUE(b.stage.IsReadyForRevision(5));
    EXPECT_FALSE(b.stage.HasPending()) << "nothing was spun up to promote over the live sim";
    EXPECT_EQ(before, Take(b.stage));
    b.StepWeeks(4, 2);   // and the run carries on
    EXPECT_EQ(5u, b.stage.ReadableSim()->CommittedWeek());
    EXPECT_TRUE(b.stage.IsReadyForRevision(5));
    EXPECT_EQ(0u, b.logCapture.Errors());
}

TEST(HydrologySaveEdges, LoadingTheSameSaveTwiceInARowRestoresTheSameStateBothTimes)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    const HydrologyTerrain t = MakeLandTerrain();
    EdgeWorld a(slot, t);
    a.Announce(5);
    a.StepWeeks(1, 3);
    ASSERT_TRUE(a.Save().Ok());
    const std::string saved = a.RecordText();

    EdgeWorld b(slot, t);
    b.Announce(5);
    ASSERT_TRUE(b.Load().Ok());
    const HydroSnap first = Take(b.stage);
    EXPECT_EQ(saved, b.RecordText());
    ASSERT_TRUE(b.Load().Ok());   // immediately again
    EXPECT_EQ(first, Take(b.stage));
    EXPECT_EQ(saved, b.RecordText());
    EXPECT_FALSE(b.stage.HasPending());
    EXPECT_FALSE(b.stage.SpinUpRunning());
    EXPECT_TRUE(b.stage.IsReadyForRevision(5));
    EXPECT_EQ(5u, b.stage.RestoredRevision());

    // A third load after the run moved on rewinds it to the saved state, and the run then follows the uninterrupted one.
    b.StepWeeks(4, 2);
    ASSERT_NE(saved, b.RecordText());
    ASSERT_TRUE(b.Load().Ok());
    EXPECT_EQ(saved, b.RecordText());
    b.StepWeeks(4, 3);
    a.StepWeeks(4, 3);
    EXPECT_TRUE(SameCommitted(*a.stage.ReadableSim(), *b.stage.ReadableSim()));
}

TEST(HydrologySaveEdges, ASaveTakenDuringSpinUpWritesReadyFalseAndLoadsAsANoOp)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    const HydrologyTerrain t = MakeLandTerrain();
    Draoi::HexWorld::Hydrology::FixedWaterInput fixed(kN);
    ASSERT_TRUE(fixed.SetConstant(0.3f, 0.6f));
    {
        EdgeWorld a(slot, t);
        a.stage.SetFixedInput(&fixed);
        a.stage.SetSpinUpWeeks(6);
        uint32_t weeksSeen = 0;
        bool savedDuring = false;
        std::string textDuring;
        a.stage.SetSpinUpCancelProbeForTest([&](uint32_t weeksDone) {
            weeksSeen = weeksDone;
            if (weeksDone >= 2 && !savedDuring)   // part-way through the spin-up
            {
                savedDuring = true;
                textDuring = a.RecordText();
                EXPECT_TRUE(a.Save().Ok());
            }
            return false;
        });
        a.Announce(5);
        ASSERT_TRUE(savedDuring) << "the probe saw the spin-up run";
        EXPECT_GE(weeksSeen, 2u);
        EXPECT_EQ("{\"ready\":false}", textDuring) << "no committed state yet";
        ASSERT_TRUE(a.stage.IsReadyForRevision(5));
    }
    EdgeWorld b(slot, t);
    ASSERT_TRUE(b.Load().Ok());
    EXPECT_FALSE(b.stage.IsReady());
    EXPECT_FALSE(b.stage.HasStashedRecord());
    b.Announce(5);   // the ordinary path ingests and spins up
    EXPECT_TRUE(b.stage.IsReadyForRevision(5));
    ASSERT_NE(nullptr, b.stage.ReadableSim());
    EXPECT_EQ(0u, b.stage.ReadableSim()->CommittedWeek());
}

TEST(HydrologySaveEdges, ASaveRightAfterSpinUpIsWeekZeroAndStepDayZeroAndRoundTrips)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    const HydrologyTerrain t = MakeLandTerrain();
    EdgeWorld a(slot, t);
    a.Announce(5);
    const Json::Value record = a.Record();
    ASSERT_TRUE(record["ready"].asBool());
    EXPECT_EQ(0u, record["step_day"].asUInt());
    ASSERT_TRUE(a.Save().Ok());

    EdgeWorld b(slot, t);
    b.Announce(5);
    ASSERT_TRUE(b.Load().Ok());
    EXPECT_EQ(0u, b.stage.ReadableSim()->CommittedWeek());
    EXPECT_TRUE(SameCommitted(*a.stage.ReadableSim(), *b.stage.ReadableSim()));
    a.StepWeeks(0, 2);   // week 0 is a real step key too
    b.StepWeeks(0, 2);
    EXPECT_EQ(1u, a.stage.ReadableSim()->CommittedWeek());
    EXPECT_TRUE(SameCommitted(*a.stage.ReadableSim(), *b.stage.ReadableSim()));
}

TEST(HydrologySaveEdges, AVeryLargeStepDayRoundTripsAndOneStepPastInt32WritesReadyFalseWithAnError)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    const HydrologyTerrain t = MakeLandTerrain();
    const uint32_t lastWeek = 306783377u;   // * 7 = 2147483639, the last whole week whose step day fits int32
    EdgeWorld a(slot, t);
    a.Announce(5);
    a.StepWeeks(lastWeek, 1);
    const Json::Value record = a.Record();
    ASSERT_TRUE(record["ready"].asBool());
    EXPECT_EQ(static_cast<Json::UInt64>(lastWeek) * 7u, record["step_day"].asUInt64());
    ASSERT_TRUE(a.Save().Ok());

    EdgeWorld b(slot, t);
    b.Announce(5);
    ASSERT_TRUE(b.Load().Ok());
    EXPECT_EQ(static_cast<uint64_t>(lastWeek), b.stage.ReadableSim()->CommittedWeek());
    EXPECT_TRUE(SameCommitted(*a.stage.ReadableSim(), *b.stage.ReadableSim()));
    a.StepWeeks(lastWeek + 1, 1);   // 306783378 * 7 = 2147483646: still fits
    b.StepWeeks(lastWeek + 1, 1);
    EXPECT_TRUE(SameCommitted(*a.stage.ReadableSim(), *b.stage.ReadableSim()));
    EXPECT_TRUE(a.Record()["ready"].asBool());

    a.StepWeeks(lastWeek + 2, 1);   // 306783379 * 7 overflows int32: the save is refused, loudly, not written corrupt
    a.logCapture.Clear();
    const Json::Value refused = a.Record();
    EXPECT_FALSE(refused["ready"].asBool());
    EXPECT_EQ(1u, refused.size());
    EXPECT_GE(a.logCapture.Errors("overflows step_day"), 1u);
}

// Task 32 (flagged by task 26): the history events reset when a load replaces the committed state, which they learn from the
// stage's replace counter. A successful restore must advance it by one, and a discarded one must leave it alone.
TEST(HydrologyRestoreHooks, ASuccessfulRestoreAdvancesStateReplaceCountByOneAndADiscardedOneDoesNot)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    {
        HydroSaveWorld a(slot);
        a.Announce(5);
        EXPECT_EQ(0u, a.stage.StateReplaceCount()) << "a normal spin-up is not a replacement";
        StepScripted(a, 1, 2);
        EXPECT_EQ(0u, a.stage.StateReplaceCount()) << "stepping is not a replacement";
        ASSERT_TRUE(a.Save().Ok());
        EXPECT_EQ(0u, a.stage.StateReplaceCount()) << "saving is not a replacement";
    }
    HydroSaveWorld b(slot);
    b.Announce(5);
    ASSERT_EQ(0u, b.stage.StateReplaceCount());
    ASSERT_TRUE(b.Load().Ok());
    ASSERT_EQ(5u, b.stage.RestoredRevision());
    EXPECT_EQ(1u, b.stage.StateReplaceCount());

    // A record the sim cannot take is discarded and the counter stays where it was.
    HydroSaveWorld c(WsTest::UniqueSlot());
    c.Announce(5);
    StepScripted(c, 1, 2);
    Json::Value record = c.Record();
    record["basin_count"] = static_cast<Json::UInt>(record["basin_count"].asUInt() + 500);
    EXPECT_EQ(CoW::WorldStep::RestoreResult::kDiscarded, c.stage.Restore(record));
    EXPECT_EQ(0u, c.stage.StateReplaceCount());
}
