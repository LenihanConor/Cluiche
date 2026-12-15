// Hydrology save, plan task 14: HydrologyModule registers cow.hydro with SaveLoadModule in DoStart and drops it in DoStop (soft:
// no SaveLoadModule means nothing is registered and the module still runs). Mirrors the WeatherSaveRegistration suite.
// Order finding (task 1): there is no world ISaveable (TerrainParticipant is an asset-bundle participant), so the only order
// asserted is hydrology after whatever registered earlier in the real chain (GameSpeed, RandomStreams) and before
// DeferredStep's participant, which attaches on its first DoUpdate, after every DoStart.
#include <World/Hydrology/HydrologyModule.h>   // first: pulls WorldGenerationModule.h before windows.h
#include <Game/Plumbing/SaveLoadModule.h>
#include "HydrologyStageTestFixture.h"
#include "../WorldStep/WorldStepTestRig.h"
#include <DiaMessageBus/Bus.h>
#include <DiaSaveGame/ISaveable.h>
#include <DiaValueSchema/ValueSchemaLoader.h>
#include <DiaValueSchema/ValueSchemaRegistry.h>
#include <World/Hydrology/HydrologyMessages.h>
#include <World/WorldGen/WorldGenerationMessages.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace
{
using Dia::ApplicationFlow::StartResult;
using Dia::Core::StringCRC;

class SaveProbeModule : public CoW::HydrologyModule
{
public:
    explicit SaveProbeModule(const StringCRC& id) : CoW::HydrologyModule(id) {}
    StartResult CallStart() { return DoStart(); }
    Dia::ApplicationFlow::StopResult CallStop() { return DoStop(); }
};

struct SaveHold : public CoW::WorldStep::IGenerationHold
{
    void Hold() override {}
    void Release() override {}
};

class OrderProbe : public Dia::SaveGame::ISaveable
{
public:
    void Serialize(Dia::SaveGame::SaveContext&) const override {}
    void Deserialize(Dia::SaveGame::LoadContext&) override {}
    uint32_t GetVersion() const override { return 1; }
};

struct SaveRegRig
{
    SaveRegRig()
        : harness(WsTest::Config("hydro", 7, true))
        , module(StringCRC("HydrologyModule"))
        , saveLoad(StringCRC("SaveLoadModule"))
    {
        bus.Initialize();
        bus.RegisterType<CoW::WorldGenerationComplete, 4>();
        bus.RegisterType<CoW::WorldGenerationFailed, 4>();
        bus.RegisterType<CoW::HydrologyUpdated, 4>();
        hosts.worldStep = &harness.module;
        hosts.bus = &bus;
        hosts.worldSource = &source;
        hosts.generationHold = &hold;
    }
    void Arm()
    {
        module.UseTestHosts(hosts);
        module.SetBiomeRegistry(&T::ShippedBiomeRegistry());
        module.GetStage().SetParametersForTest(params);
        module.GetStage().SetLaunchMode(CoW::Hydrology::HydrologyStage::LaunchMode::kSynchronous);
    }
    ~SaveRegRig() { module.CallStop(); }

    WsTest::Harness harness;
    SaveProbeModule module;
    CoW::SaveLoadModule saveLoad;
    Dia::MessageBus::Bus bus;
    FakeWorldSource source;
    SaveHold hold;
    HydrologyParameters params = Draoi::HexWorld::Hydrology::MakeTestParameters(T::ShippedBiomeRegistry());
    CoW::HydrologyModule::TestHosts hosts;
};

std::string ReadStateSidecar()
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
    ADD_FAILURE() << "hydro_state sidecar not found";
    return std::string();
}

bool PublishState(Dia::ValueSchema::ValueSchemaRegistry& reg, const std::string& text)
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
}

TEST(HydrologyModuleSaveRegistration, WithoutSaveLoadModuleTheModuleRunsAndRegistersNothing)
{
    SaveRegRig rig;
    rig.Arm();
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    EXPECT_EQ(0u, rig.saveLoad.GetRegistry().GetParticipantCount());
    rig.module.CallStop();
}

TEST(HydrologyModuleSaveRegistration, RegistersCowHydroInDoStartAndUnregistersInDoStop)
{
    SaveRegRig rig;
    rig.hosts.saveLoad = &rig.saveLoad;
    rig.Arm();
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    EXPECT_EQ(1u, rig.saveLoad.GetRegistry().GetParticipantCount());
    EXPECT_EQ(&rig.module.GetSaveParticipant(), rig.saveLoad.GetRegistry().GetParticipantAt(0));
    rig.module.CallStop();
    EXPECT_EQ(0u, rig.saveLoad.GetRegistry().GetParticipantCount());
}

TEST(HydrologyModuleSaveRegistration, RegistersAfterEarlierParticipantsAndBeforeTheDeferredStepParticipant)
{
    SaveRegRig rig;
    rig.hosts.saveLoad = &rig.saveLoad;
    rig.Arm();
    OrderProbe earlier;    // stands in for game_speed / random_streams: their DoStart runs first
    OrderProbe deferred;   // DeferredStepModule attaches on its first DoUpdate, after every DoStart
    ASSERT_TRUE(rig.saveLoad.RegisterParticipant(StringCRC("earlier"), &earlier));
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    ASSERT_TRUE(rig.saveLoad.RegisterParticipant(StringCRC("deferred_step"), &deferred));
    ASSERT_EQ(3u, rig.saveLoad.GetRegistry().GetParticipantCount());
    EXPECT_EQ(&earlier, rig.saveLoad.GetRegistry().GetParticipantAt(0));
    EXPECT_EQ(&rig.module.GetSaveParticipant(), rig.saveLoad.GetRegistry().GetParticipantAt(1));
    EXPECT_EQ(&deferred, rig.saveLoad.GetRegistry().GetParticipantAt(2));
    rig.module.CallStop();
    rig.saveLoad.UnregisterParticipant(StringCRC("deferred_step"));
    rig.saveLoad.UnregisterParticipant(StringCRC("earlier"));
}

TEST(HydrologyModuleSaveRegistration, StartStopStartRegistersExactlyOnce)
{
    SaveRegRig rig;
    rig.hosts.saveLoad = &rig.saveLoad;
    rig.Arm();
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.module.CallStop();
    EXPECT_EQ(0u, rig.saveLoad.GetRegistry().GetParticipantCount());
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    EXPECT_EQ(1u, rig.saveLoad.GetRegistry().GetParticipantCount());
    rig.module.CallStop();
    EXPECT_EQ(0u, rig.saveLoad.GetRegistry().GetParticipantCount());
}

TEST(HydrologyModuleSaveRegistration, SchemaFromTheHostConfiguresTheParticipantAndAMissingOneLeavesItUnconfigured)
{
    {
        SaveRegRig rig;
        rig.Arm();
        ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
        EXPECT_FALSE(rig.module.GetSaveParticipant().IsConfigured());
        rig.module.CallStop();
    }
    {
        Dia::ValueSchema::ValueSchemaRegistry schema;
        ASSERT_TRUE(PublishState(schema, ReadStateSidecar()));
        SaveRegRig rig;
        rig.hosts.schema = &schema;
        rig.Arm();
        ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
        EXPECT_TRUE(rig.module.GetSaveParticipant().IsConfigured());
        EXPECT_NE(nullptr, rig.module.GetSaveParticipant().Spec());
        rig.module.CallStop();
    }
}
