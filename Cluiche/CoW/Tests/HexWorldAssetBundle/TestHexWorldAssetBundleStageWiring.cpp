// HexWorldAssetBundleModule runs in every stage ("stages": ["all"]) and so starts in Boot, before the stage-scoped modules
// that own the participants (WorldGenerationModule, WeatherModule). Regression for the WeatherTestbed bundle load that
// failed with "no participant for terrain": the module must wire participants when a later stage starts them, drop them
// when that stage ends, and finish the terrain step from World Generation's own state (not a placeholder signal).
#include <TestPaths.h>
#include <gtest/gtest.h>
#include <World/WorldGen/WorldGenerationModule.h>   // first: RandomStream.h must precede windows.h (min/max macros)
#include <World/WorldGen/TerrainParticipant.h>
#include <World/WorldGen/WorldGenTerrainSignal.h>
#include <World/Hydrology/HydrologyModule.h>
#include <World/AssetBundle/HexWorldAssetBundleModule.h>
#include <World/AssetBundle/ParticipantProviders.h>
#include <World/AssetBundle/Testing/BundleLoaderFixture.h>
#include <World/WorldGen/CoWTesting/CoWTerrainRulesTestHelpers.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldTerrain/Testing/TestGuarantees.h>
#include <DiaApplicationFlow/Application.h>
#include <DiaApplicationFlow/TypeRegistry.h>
#include <DiaApplicationFlow/ProcessingUnit.h>
#include <DiaApplicationFlow/SimModule.h>
#include <DiaStreams/ServiceStreamWriter.h>
#include <DiaValueSchema/ValueSchemaService.h>
#include <DiaApplicationFlow/Manifest/ApplicationManifestV3.h>
#include <Modules/MessageBusHostModule.h>
#include <Game/Plumbing/RandomStreamModule.h>

#include <algorithm>
#include <filesystem>
#include <string>

using namespace Dia::ApplicationFlow;
using namespace Dia::Core;
using namespace CoW;
using namespace CoW::Testing;

namespace
{
    namespace fs = std::filesystem;

    HexWorldAssetBundleModule* g_bundle = nullptr;
    WorldGenerationModule* g_wg = nullptr;

    std::string FindShippedBiomes()
    {
        std::error_code ec;
        fs::path dir = fs::absolute(fs::path(__FILE__), ec).parent_path();
        while (!dir.empty())
        {
            const fs::path candidate = dir / "Cluiche/Assets/CoW/Global/World/biomes.json";
            if (fs::is_regular_file(candidate, ec)) return candidate.string();
            const fs::path parent = dir.parent_path();
            if (parent == dir) break;
            dir = parent;
        }
        return {};
    }

    void PrepareWorldGen(WorldGenerationModule& wg)
    {
        wg.SetStrataPath(Draoi::HexWorld::Testing::ShippedStrataPath());
        wg.SetGuaranteesPath(CoW::WorldGeneration::Testing::ShippedGuaranteesPath());
        wg.SetBiomesPath(FindShippedBiomes());
        wg.SetRulesSidecarText(CoW::WorldGeneration::TestSidecarText());
    }

    Module* CreateBus(const StringCRC& id) { return new Cluiche::AppFlow::MessageBusHostModule(id); }
    Module* CreateRng(const StringCRC& id) { return new RandomStreamModule(id); }
    Module* CreateBundle(const StringCRC& id) { g_bundle = new HexWorldAssetBundleModule(id); return g_bundle; }
    Module* CreateWg(const StringCRC& id) { g_wg = new WorldGenerationModule(id); PrepareWorldGen(*g_wg); return g_wg; }
    // Test-only provider of the ValueSchemaService stream HydrologyModule consumes (its save schema). It never publishes, so the
    // stream stays uncommitted and Hydrology skips configuring a schema; the manifest only needs a declared provider.
    class StubValueSchemaProvider : public SimModule
    {
    public:
        explicit StubValueSchemaProvider(const StringCRC& id)
            : SimModule(id), mStream(this, StringCRC("ValueSchemaService")) {}
    protected:
        StartResult DoStart() override { return StartResult::kReady; }
        void DoUpdate(const Dia::SimTime::SimTimeContext&) override {}
        StopResult DoStop() override { return StopResult::kDone; }
        void OnConnectStreams(Application& app) override { mStream.Connect(app); }
    private:
        ServiceStreamWriter<Dia::ValueSchema::ValueSchemaService> mStream;
    };
    Module* CreateSchemaStub(const StringCRC& id) { return new StubValueSchemaProvider(id); }

    HydrologyModule* g_hydro = nullptr;
    Module* CreateHydro(const StringCRC& id) { g_hydro = new HydrologyModule(id); return g_hydro; }

    // Boot (initial) holds the always-on modules; World adds World Generation, as WeatherTestbed does.
    struct StagedBundleApp
    {
        TypeRegistry reg;
        ApplicationManifestV3 manifest;
        std::unique_ptr<Application> app;

        StagedBundleApp()
        {
            g_bundle = nullptr; g_wg = nullptr; g_hydro = nullptr;
            reg.Register(StringCRC("HydrologyModule"), &CreateHydro);
            reg.Register(StringCRC("StubValueSchemaProvider"), &CreateSchemaStub);
            reg.Register(StringCRC("MessageBusHostModule"), &CreateBus);
            reg.Register(StringCRC("RandomStreamModule"), &CreateRng);
            reg.Register(StringCRC("WorldGenerationModule"), &CreateWg);
            reg.Register(StringCRC("HexWorldAssetBundleModule"), &CreateBundle);

            manifest.version = 3;
            StageDeclaration boot; boot.name = StringCRC("Boot");
            StageDeclaration world; world.name = StringCRC("World");
            manifest.stages.Add(boot);
            manifest.stages.Add(world);
            manifest.initialStage = StringCRC("Boot");

            ProcessingUnitDeclaration pu;
            pu.instanceId = StringCRC("SimPU");
            pu.frequencyHz = 30.0f;
            pu.dedicatedThread = false;
            auto add = [&pu](const char* name, const char* stage, std::initializer_list<const char*> deps, const char* config)
            {
                ModuleDeclaration d;
                d.instanceId = StringCRC(name);
                d.typeId = StringCRC(name);
                d.stages.Add(StringCRC(stage));
                for (const char* dep : deps) d.dependencies.Add(StringCRC(dep));
                if (config != nullptr) d.configJson = config;
                pu.modules.Add(d);
            };
            add("MessageBusHostModule", "all", {}, nullptr);
            add("RandomStreamModule", "all", {}, nullptr);
            add("HexWorldAssetBundleModule", "all", { "MessageBusHostModule" },
                "{\"participants\":[{\"kind\":\"terrain\",\"module\":\"WorldGenerationModule\"}]}");
            add("WorldGenerationModule", "World", { "MessageBusHostModule", "RandomStreamModule" }, nullptr);
            manifest.processingUnits.Add(pu);
        }
        ~StagedBundleApp() { app.reset(); g_bundle = nullptr; g_wg = nullptr; g_hydro = nullptr; }

        // Adds HydrologyModule (created through its registered factory, so its type id is set). Call before Boot().
        // It has no WorldStep/WorldGen here, so it stays Loading; only its identity is under test.
        void AddHydrology()
        {
            // HydrologyModule connects the ValueSchemaService stream (save schema): declared here, provided by a stub module.
            StreamDeclaration schema;
            schema.id = StringCRC("ValueSchemaService");
            schema.kind = StringCRC("ServiceStream");
            schema.fromPU = StringCRC("SimPU");
            manifest.streams.Add(schema);
            ModuleDeclaration schemaStub;
            schemaStub.instanceId = StringCRC("StubValueSchemaProvider");
            schemaStub.typeId = StringCRC("StubValueSchemaProvider");
            schemaStub.stages.Add(StringCRC("all"));
            ChannelBinding provides; provides.id = StringCRC("ValueSchemaService"); provides.role = StringCRC("provides");
            schemaStub.channels.Add(provides);
            manifest.processingUnits[0].modules.Add(schemaStub);

            ModuleDeclaration d;
            d.instanceId = StringCRC("HydrologyModule");
            d.typeId = StringCRC("HydrologyModule");
            d.stages.Add(StringCRC("all"));
            ChannelBinding consumes; consumes.id = StringCRC("ValueSchemaService"); consumes.role = StringCRC("consumes");
            d.channels.Add(consumes);
            manifest.processingUnits[0].modules.Add(d);
        }

        void Pump(int frames) { for (int i = 0; i < frames; ++i) app->Update(1.0f / 30.0f); }

        bool Boot()
        {
            app = std::make_unique<Application>(manifest, reg);
            if (!app->Start()) return false;
            for (int i = 0; i < 40; ++i)
            {
                Pump(1);
                if (g_bundle != nullptr && g_bundle->GetState() == ModuleState::kActive) return true;
            }
            return false;
        }

        bool EnterWorld()
        {
            app->TransitionTo(StringCRC("World"));
            for (int i = 0; i < 80; ++i)
            {
                Pump(1);
                if (g_wg != nullptr && g_wg->GetState() == ModuleState::kActive) { Pump(2); return true; }
            }
            return false;
        }
    };

    bool Has(const std::vector<std::string>& v, const char* s) { return std::find(v.begin(), v.end(), s) != v.end(); }

    Draoi::HexWorld::AssetBundle::IWorldAssetParticipant* TerrainIn(HexWorldAssetBundleModule& m)
    {
        return m.Wiring().Registry().Find(StringCRC("terrain"));
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Module: participants follow the stage
// ---------------------------------------------------------------------------------------------------------------------

TEST(HexWorldAssetBundleStageWiring, BootHasNoTerrainParticipant)
{
    StagedBundleApp f;
    ASSERT_TRUE(f.Boot());
    EXPECT_EQ(TerrainIn(*g_bundle), nullptr);
    EXPECT_TRUE(Has(g_bundle->Wiring().AbsentKinds(), "terrain"));
}

TEST(HexWorldAssetBundleStageWiring, ALaterStagesParticipantIsWiredWhenItStarts)
{
    StagedBundleApp f;
    ASSERT_TRUE(f.Boot());
    ASSERT_TRUE(f.EnterWorld());
    EXPECT_NE(TerrainIn(*g_bundle), nullptr);
    EXPECT_TRUE(Has(g_bundle->Wiring().PresentKinds(), "terrain"));
    EXPECT_FALSE(Has(g_bundle->Wiring().AbsentKinds(), "terrain"));
}

TEST(HexWorldAssetBundleStageWiring, ALaterStagesWorldGenerationInstallsTheBaker)
{
    StagedBundleApp f;
    ASSERT_TRUE(f.Boot());
    ASSERT_TRUE(f.EnterWorld());
    for (int i = 0; i < 200 && !g_bundle->TerrainBaker().HasAcceptedWorld(); ++i) f.Pump(1);
    EXPECT_TRUE(g_bundle->TerrainBaker().HasAcceptedWorld());
}

TEST(HexWorldAssetBundleStageWiring, LeavingTheStageDropsItsParticipantsAndBaker)
{
    StagedBundleApp f;
    ASSERT_TRUE(f.Boot());
    ASSERT_TRUE(f.EnterWorld());
    ASSERT_NE(TerrainIn(*g_bundle), nullptr);

    f.app->TransitionTo(StringCRC("Boot"));
    for (int i = 0; i < 80 && g_wg->GetState() == ModuleState::kActive; ++i) f.Pump(1);
    f.Pump(2);
    ASSERT_NE(g_wg->GetState(), ModuleState::kActive);
    EXPECT_EQ(TerrainIn(*g_bundle), nullptr);
    EXPECT_TRUE(Has(g_bundle->Wiring().AbsentKinds(), "terrain"));
    std::string error;
    EXPECT_FALSE(g_bundle->TerrainBaker().Bake("x", error));
    EXPECT_EQ(error, "World Generation is not available");
}

TEST(HexWorldAssetBundleStageWiring, ReEnteringTheStageWiresItAgain)
{
    StagedBundleApp f;
    ASSERT_TRUE(f.Boot());
    ASSERT_TRUE(f.EnterWorld());
    f.app->TransitionTo(StringCRC("Boot"));
    for (int i = 0; i < 80 && g_wg->GetState() == ModuleState::kActive; ++i) f.Pump(1);
    f.Pump(2);
    ASSERT_EQ(TerrainIn(*g_bundle), nullptr);
    ASSERT_TRUE(f.EnterWorld());
    EXPECT_NE(TerrainIn(*g_bundle), nullptr);
    // One registration per kind: a rewire replaces, it never stacks.
    EXPECT_EQ(std::count(g_bundle->Wiring().PresentKinds().begin(), g_bundle->Wiring().PresentKinds().end(), "terrain"), 1);
}

// CoW.exe has no RTTI (CoWTests does), so the module resolves providers by type id, never by dynamic_cast.
TEST(HexWorldAssetBundleStageWiring, ProvidersAreFoundByModuleTypeIdNotRtti)
{
    StagedBundleApp f;
    ASSERT_TRUE(f.Boot());
    ASSERT_TRUE(f.EnterWorld());
    Module* wgModule = g_wg;
    EXPECT_EQ(ParticipantProviderOf(wgModule), static_cast<IWorldAssetParticipantProvider*>(g_wg));
    EXPECT_EQ(AsWorldGeneration(wgModule), g_wg);
    Module* bundleModule = g_bundle;   // a module that is not a provider
    EXPECT_EQ(ParticipantProviderOf(bundleModule), nullptr);
    EXPECT_EQ(AsWorldGeneration(bundleModule), nullptr);
    EXPECT_EQ(ParticipantProviderOf(nullptr), nullptr);
    EXPECT_EQ(AsWorldGeneration(nullptr), nullptr);
}

// The hydro branch: only a factory-created module has its type id set (SetTypeId is factory-only).
TEST(HexWorldAssetBundleStageWiring, HydrologyProviderIsFoundByTypeIdWhenCreatedByTheFactory)
{
    StagedBundleApp f;
    f.AddHydrology();
    ASSERT_TRUE(f.Boot());
    ASSERT_NE(g_hydro, nullptr);
    Module* hydroModule = g_hydro;
    EXPECT_EQ(hydroModule->GetTypeId(), HydrologyModule::kTypeId);
    IWorldAssetParticipantProvider* provider = ParticipantProviderOf(hydroModule);
    ASSERT_NE(provider, nullptr);
    EXPECT_EQ(provider, static_cast<IWorldAssetParticipantProvider*>(g_hydro));
    auto* participant = provider->GetParticipant(StringCRC("hydro"));
    ASSERT_NE(participant, nullptr);
    EXPECT_EQ(participant->Kind(), StringCRC("hydro"));
    EXPECT_EQ(participant, g_hydro->GetParticipant(StringCRC("hydro")));
    EXPECT_EQ(provider->GetParticipant(StringCRC("terrain")), nullptr);

    // Not a provider-by-accident: the bundle module still resolves to null, and a bare (non-factory) module does too.
    Module* bundleModule = g_bundle;
    EXPECT_EQ(ParticipantProviderOf(bundleModule), nullptr);
    HydrologyModule bare{ StringCRC("HydrologyModule") };
    Module* bareModule = &bare;
    EXPECT_EQ(ParticipantProviderOf(bareModule), nullptr);
}

// ---------------------------------------------------------------------------------------------------------------------
// Loader: the terrain signal is armed before the terrain is applied; a load can be cancelled
// ---------------------------------------------------------------------------------------------------------------------

namespace
{
    struct ArmLoggingTerrain : FakeTerrain
    {
        explicit ArmLoggingTerrain(CallLog& log) : mLog(log) {}
        void Arm() override { ++arms; mLog.entries.push_back("signal:Arm"); }
        int arms = 0;
        CallLog& mLog;
    };
}

TEST(HexWorldAssetBundleStageWiring, TheTerrainSignalIsArmedOnceJustBeforeTheTerrainIsApplied)
{
    BundleLoaderFixture f;
    ArmLoggingTerrain signal(f.log);
    f.seams.terrain = &signal;
    BundleLoader loader(f.seams);
    std::string err;
    ASSERT_TRUE(loader.RequestLoad("isle", err));
    RunToEnd(loader, f);
    ASSERT_EQ(loader.State(), BundleLoadState::Done);
    EXPECT_EQ(signal.arms, 1);
    const auto arm = std::find(f.log.entries.begin(), f.log.entries.end(), "signal:Arm");
    ASSERT_NE(arm, f.log.entries.end());
    ASSERT_NE(arm + 1, f.log.entries.end());
    EXPECT_EQ(*(arm + 1), "t:Apply");
}

TEST(HexWorldAssetBundleStageWiring, CancelFailsAnInFlightLoadOnceWithoutTouchingParticipants)
{
    BundleLoaderFixture f;
    f.terrainSignal.NeverFinish();
    BundleLoader loader(f.seams);
    std::string err;
    ASSERT_TRUE(loader.RequestLoad("isle", err));
    for (int i = 0; i < 10 && loader.State() != BundleLoadState::Terrain; ++i) loader.Update();
    loader.Update();   // terrain applied, waiting
    ASSERT_EQ(loader.State(), BundleLoadState::Terrain);
    const size_t calls = f.log.entries.size();

    loader.Cancel("stage changed");
    EXPECT_EQ(loader.State(), BundleLoadState::Failed);
    EXPECT_FALSE(loader.IsLoading());
    EXPECT_EQ(loader.LastError(), "stage changed");
    ASSERT_EQ(f.events.failed.size(), 1u);
    EXPECT_EQ(f.events.failed[0].step, 4u);
    EXPECT_EQ(f.log.entries.size(), calls);   // no restore: the participants may belong to a stopped stage
    EXPECT_EQ(loader.Counters().failures, 1u);

    loader.Cancel("again");   // not loading: nothing happens
    EXPECT_EQ(f.events.failed.size(), 1u);
    EXPECT_EQ(loader.LastError(), "stage changed");
    EXPECT_TRUE(loader.RequestLoad("isle", err)) << err;   // and a new load is accepted
}

// ---------------------------------------------------------------------------------------------------------------------
// WorldGenTerrainSignal: World Generation's session decides the terrain step
// ---------------------------------------------------------------------------------------------------------------------

namespace
{
    struct WorldGenSide
    {
        WorldGenerationModule module{ StringCRC("WorldGenerationModule") };
        TerrainParticipant participant{ module };
        Dia::Maths::RandomStream rng{ 1 };
        WorldGenSide()
        {
            module.SetRulesSidecarText(CoW::WorldGeneration::TestSidecarText());
            module.LoadRulesSidecar();
            module.GetSession().SetBiomeRegistry(&::Draoi::HexWorld::Testing::ShippedBiomeRegistry());
            module.GetSession().SetPresetDirectories(
                Dia::Testing::RepoPath("Cluiche/Assets/CoW/Global/WorldGen/Presets").string(), std::string());
        }
        void Tick() { module.GetSession().Tick(rng); }
        void Settle()
        {
            for (int i = 0; i < 200 && (module.GetSession().IsDirty() || module.GetSession().IsGenerating()); ++i) Tick();
        }
        bool ApplyPreset(uint64_t seed)
        {
            Json::Value part(Json::objectValue);
            part["preset"] = "highlands";
            part["seed"] = static_cast<Json::UInt64>(seed);
            part["size"] = "Small";
            Draoi::HexWorld::AssetBundle::ApplyReport report;
            return participant.Apply(part, report);
        }
    };
}

TEST(WorldGenTerrainSignal, NoWorldGenerationFails)
{
    WorldGenTerrainSignal signal;
    signal.Arm();
    EXPECT_EQ(signal.Poll(), ITerrainLoadSignal::Result::Failed);
    EXPECT_EQ(signal.WorldRevision(), 0u);
}

TEST(WorldGenTerrainSignal, CompletesWhenTheRequestedWorldIsGenerated)
{
    WorldGenSide w;
    WorldGenTerrainSignal signal;
    signal.SetModule(&w.module);
    signal.Arm();
    ASSERT_TRUE(w.ApplyPreset(7));
    EXPECT_EQ(signal.Poll(), ITerrainLoadSignal::Result::Pending);
    w.Settle();
    EXPECT_EQ(signal.Poll(), ITerrainLoadSignal::Result::Complete);
    EXPECT_EQ(signal.WorldRevision(), w.module.GetWorldRevision());
    EXPECT_GT(signal.WorldRevision(), 0u);
}

TEST(WorldGenTerrainSignal, AWorldFromBeforeTheArmDoesNotCount)
{
    WorldGenSide w;
    ASSERT_TRUE(w.ApplyPreset(3));
    w.Settle();
    const uint32_t before = w.module.GetWorldRevision();
    ASSERT_GT(before, 0u);

    WorldGenTerrainSignal signal;
    signal.SetModule(&w.module);
    signal.Arm();
    EXPECT_EQ(signal.Poll(), ITerrainLoadSignal::Result::Pending);   // the old world is not the requested one
    ASSERT_TRUE(w.ApplyPreset(9));
    w.Settle();
    EXPECT_EQ(signal.Poll(), ITerrainLoadSignal::Result::Complete);
    EXPECT_GT(signal.WorldRevision(), before);
}

TEST(WorldGenTerrainSignal, LosingWorldGenerationMidStepFails)
{
    WorldGenSide w;
    WorldGenTerrainSignal signal;
    signal.SetModule(&w.module);
    signal.Arm();
    ASSERT_TRUE(w.ApplyPreset(7));
    signal.SetModule(nullptr);
    EXPECT_EQ(signal.Poll(), ITerrainLoadSignal::Result::Failed);
}
