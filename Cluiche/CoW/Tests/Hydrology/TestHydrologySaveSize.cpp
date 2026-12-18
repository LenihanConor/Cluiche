// Hydrology save, Task 20: a Large (104 x 64 = 6,656 cells) hand-built world through the real SaveLoadModule::CaptureState and a
// real SaveManager. AC 34 (record + pending blob under 8 MB of JSON, inside SaveContext::kBufferSize; CaptureState duration is
// a Debug ballpark that is printed, not gated) and AC 9 end to end (a corrupted captured record aborts the real Load).
#include <gtest/gtest.h>

#include <chrono>
#include <cstdio>
#include <direct.h>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>

#include <DiaSaveGame/LoadContext.h>
#include <DiaSaveGame/SaveContext.h>
#include <DiaValueSchema/ValueSchemaLoader.h>
#include <DiaValueSchema/ValueSchemaRegistry.h>
#include <Game/Plumbing/SaveLoadModule.h>
#include <World/Hydrology/HydrologySaveParticipant.h>

#include "HydrologyStageTestFixture.h"
#include "../WorldStep/WorldStepSaveRig.h"

namespace
{
constexpr uint32_t kLargeW = 104;
constexpr uint32_t kLargeH = 64;
constexpr uint32_t kLargeN = kLargeW * kLargeH;

class LargeWorldSource : public IHydrologyWorldSource
{
public:
    bool GetWorld(CoW::WorldStep::WorldView& view, HydrologyTerrain& terrain, Dia::Core::Containers::String256&) override
    {
        terrain = Draoi::HexWorld::Hydrology::MakeLargeWorld();
        const Draoi::HexWorld::BiomeIndex land = T::B("Biome.Grassland");
        for (uint32_t i = 0; i < terrain.biome.Size(); ++i) { terrain.biome[i] = land; }
        view.present = true;
        view.width = kLargeW;
        view.height = kLargeH;
        view.contentHash = 0x1111aaaa2222bbbbull;
        return true;
    }
};

class LargeView : public IWeatherWorkingView
{
public:
    LargeView() : water(kLargeN, 0.3f), temp(kLargeN, 0.6f), snow(kLargeN, 0.0f), glacier(kLargeN, 0.0f) {}
    bool GetWorkingOutput(WeatherWorkingPointers& out) const override
    {
        out.waterToGround = water.data();
        out.temperature = temp.data();
        out.snowPack = snow.data();
        out.glacierInput = glacier.data();
        out.cellCount = kLargeN;
        return true;
    }
    bool FillGroundWaterInfluence(Dia::Core::Containers::DynamicArray<float>&) const override { return false; }
    void Script(uint32_t week)
    {
        for (uint32_t i = 0; i < kLargeN; ++i)
        {
            water[i] = 0.05f + 0.04f * static_cast<float>((week + i) % 9);
            temp[i] = 0.2f + 0.05f * static_cast<float>((week / 4 + i) % 12);
        }
    }
    std::vector<float> water, temp, snow, glacier;
};

std::string ReadSizeSidecar()
{
    std::error_code ec;
    std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
    while (!dir.empty())
    {
        const std::filesystem::path candidate = dir / "Cluiche/Assets/CoW/Global/Hydrology/hydro_state.schema.json";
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
    ADD_FAILURE() << "sidecar not found";
    return std::string();
}

// A started Large hydrology stage, its participant registered with a real SaveLoadModule, and a real SaveManager over that
// module's registry. Two committed weeks and a third step in flight (Capture + Run, no Commit).
struct LargeSaveRig
{
    LargeSaveRig(const std::string& slotName)
        : slotId(slotName.c_str())
        , saveLoad(Dia::Core::StringCRC("SaveLoadModule"))
        , participant(stage)
        , saveConfig{ "temp/worldstep_save_tests/", "slot_{id}.sav", 0, Dia::SaveGame::SaveFormat::Json }
    {
        _mkdir("temp");
        _mkdir("temp/worldstep_save_tests");
        stage.SetWorldSource(&source);
        stage.SetRegistry(&T::ShippedBiomeRegistry());
        stage.SetParametersForTest(params);
        stage.SetGenerationHold(&hold);
        stage.SetLaunchMode(HydrologyStage::LaunchMode::kSynchronous);
        stage.SetWeatherView(&view);
        Dia::ValueSchema::LoadResult r = Dia::ValueSchema::ValueSchemaLoader::LoadFromText(ReadSizeSidecar().c_str(), "fixture.json");
        EXPECT_TRUE(r.mOk);
        for (unsigned i = 0; i < r.mEntries.Size(); ++i)
        {
            EXPECT_EQ(Dia::ValueSchema::RegisterResult::Ok, schema.Register(r.mEntries[i]));
        }
        schema.Publish();
        Draoi::HexWorld::SaveError err;
        EXPECT_TRUE(participant.ConfigureSchema(schema, err)) << err.field.AsCStr() << ": " << err.reason.AsCStr();
        EXPECT_TRUE(saveLoad.RegisterParticipant(saveId, &participant));
        manager.Init(saveConfig, saveLoad.GetRegistry());
        stage.Start();
    }
    ~LargeSaveRig()
    {
        saveLoad.UnregisterParticipant(saveId);
        stage.Stop();
    }

    void Prepare()
    {
        stage.OnWorldComplete(5);
        stage.Update();
        Dia::ParallelExecutor::SerialExecutor executor;
        for (uint32_t week = 1; week <= 3; ++week)
        {
            view.Script(week);
            stage.Capture(static_cast<Dia::DeferredStep::StepKey>(week * 7));
            stage.Run(executor);
            if (week < 3) { stage.Commit(); }   // week 3 stays in flight
        }
    }

    Dia::Core::StringCRC slotId;
    Dia::Core::StringCRC saveId{ CoW::World::SaveId(CoW::World::kHydro).c_str() };
    Dia::CellLayers::Testing::LogCapture logCapture{ "HYD" };
    HydrologyParameters params = Draoi::HexWorld::Hydrology::MakeTestParameters(T::ShippedBiomeRegistry());
    LargeWorldSource source;
    FakeHold hold;
    LargeView view;
    HydrologyStage stage;
    CoW::SaveLoadModule saveLoad;
    Dia::ValueSchema::ValueSchemaRegistry schema;
    CoW::Hydrology::HydrologySaveParticipant participant;
    Dia::SaveGame::SaveConfig saveConfig;
    Dia::SaveGame::SaveManager manager;
};
}

TEST(HydrologySaveSize, LargeWorldRecordPlusPendingBlobIsUnder8MBAndInsideTheSaveBuffer)
{
    LargeSaveRig rig(WsTest::UniqueSlot());
    rig.Prepare();
    ASSERT_NE(nullptr, rig.stage.ReadableSim());
    ASSERT_EQ(kLargeN, rig.stage.ReadableSim()->Fields().CellCount());

    auto list = std::make_unique<CoW::CapturedStateList>();
    const auto t0 = std::chrono::steady_clock::now();
    rig.saveLoad.CaptureState(*list);
    const auto t1 = std::chrono::steady_clock::now();
    ASSERT_EQ(1u, list->Size());
    ASSERT_EQ(rig.saveId, (*list)[0].id);
    ASSERT_TRUE((*list)[0].state["ready"].asBool());
    const size_t recordBytes = Draoi::HexWorld::Serialize((*list)[0].state).size();

    Dia::SaveGame::SaveContext pendingCtx;
    pendingCtx.BeginObject(Dia::Core::StringCRC("stage_0"));
    rig.stage.SerializePending(pendingCtx);
    pendingCtx.EndObject();
    ASSERT_TRUE(pendingCtx.Root()["stage_0"]["valid"].asBool()) << "a mid-step save: the in-flight step is in the blob";
    const size_t pendingBytes = Draoi::HexWorld::Serialize(pendingCtx.Root()).size();

    const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    std::printf("[HydrologySaveSize] record=%zu bytes, pending=%zu bytes, total=%zu bytes, CaptureState=%.2f ms (Debug)\n",
                recordBytes, pendingBytes, recordBytes + pendingBytes, ms);
    EXPECT_LT(recordBytes + pendingBytes, 8u * 1024u * 1024u);
    EXPECT_LT(recordBytes + pendingBytes, static_cast<size_t>(Dia::SaveGame::SaveContext::kBufferSize));
}

TEST(HydrologySaveSize, ACorruptedCapturedRecordAbortsTheRealLoadWithADeserializeErrorAndLiveStateIsUntouched)
{
    const std::string slot = WsTest::UniqueSlot();
    WsTest::SlotFile file(slot);
    LargeSaveRig rig(slot);
    rig.Prepare();

    auto list = std::make_unique<CoW::CapturedStateList>();
    rig.saveLoad.CaptureState(*list);
    ASSERT_EQ(1u, list->Size());
    const std::string cellField = CoW::Hydrology::HydrologySaveFieldDecls()[0].name;

    // Control: the captured record, written into a slot as it is, loads.
    ASSERT_TRUE(rig.manager.Save(rig.slotId).Ok());
    ASSERT_TRUE(rig.manager.Load(rig.slotId).Ok()) << "control: the unmodified slot must load";

    // The slot with the captured record corrupted: one cell value far outside its sidecar range.
    Json::Value root;
    {
        std::ifstream in(rig.saveConfig.baseDirectory + std::string("slot_") + slot + ".sav", std::ios::binary);
        std::stringstream ss;
        ss << in.rdbuf();
        Json::Reader reader;
        ASSERT_TRUE(reader.parse(ss.str(), root));
    }
    Json::Value bad = (*list)[0].state;
    ASSERT_TRUE(bad.isMember(cellField));
    bad[cellField][0u] = 1.0e9;
    root[CoW::World::SaveId(CoW::World::kHydro).c_str()] = bad;
    {
        Json::FastWriter writer;
        std::ofstream out(rig.saveConfig.baseDirectory + std::string("slot_") + slot + ".sav", std::ios::binary | std::ios::trunc);
        out << writer.write(root);
    }

    const std::string before = Draoi::HexWorld::Serialize((*list)[0].state);
    const uint64_t weekBefore = rig.stage.ReadableSim()->CommittedWeek();
    const Dia::SaveGame::LoadResult result = rig.manager.Load(rig.slotId);
    EXPECT_FALSE(result.Ok());
    EXPECT_EQ(Dia::SaveGame::LoadResultCode::DeserializeError, result.code);

    auto after = std::make_unique<CoW::CapturedStateList>();
    rig.saveLoad.CaptureState(*after);
    ASSERT_EQ(1u, after->Size());
    EXPECT_EQ(before, Draoi::HexWorld::Serialize((*after)[0].state)) << "live state unchanged";
    EXPECT_EQ(weekBefore, rig.stage.ReadableSim()->CommittedWeek());
}
