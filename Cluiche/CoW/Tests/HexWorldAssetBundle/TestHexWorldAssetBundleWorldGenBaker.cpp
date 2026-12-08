// HexWorldAssetBundleModule wires World Generation's real baker (WorldGenTerrainBaker) into the terrain.bake seam.
#include <TestPaths.h>
#include <gtest/gtest.h>
#include <Modules/WorldGen/WorldGenerationModule.h>   // first: RandomStream.h must precede windows.h (min/max macros)
#include <Modules/WorldGen/WorldGenTerrainBaker.h>
#include <Modules/HexWorldAssetBundle/HexWorldAssetBundleModule.h>
#include <Shared/WorldGeneration/CoWTesting/CoWTerrainRulesTestHelpers.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldTerrain/Testing/TestGuarantees.h>
#include <DiaApplicationFlow/Application.h>
#include <DiaApplicationFlow/TypeRegistry.h>
#include <DiaApplicationFlow/ProcessingUnit.h>
#include <DiaApplicationFlow/Manifest/ApplicationManifestV3.h>
#include <Modules/MessageBusHostModule.h>
#include <Modules/Plumbing/RandomStreamModule.h>

#include <cstring>
#include <filesystem>
#include <string>

using namespace Dia::ApplicationFlow;
using namespace Dia::Core;
using namespace CoW;

namespace
{
    namespace fs = std::filesystem;

    // Exposes DoStart/DoStop so a test can stop and restart the module inside a live application.
    class ProbeBundleModule : public HexWorldAssetBundleModule
    {
    public:
        using HexWorldAssetBundleModule::HexWorldAssetBundleModule;
        void StopNow() { DoStop(); }
        void StartNow() { DoStart(); }
    };

    ProbeBundleModule* g_bundle = nullptr;
    WorldGenerationModule* g_wg = nullptr;

    Module* CreateBus(const StringCRC& id) { return new Cluiche::AppFlow::MessageBusHostModule(id); }
    Module* CreateRng(const StringCRC& id) { return new RandomStreamModule(id); }
    Module* CreateBundle(const StringCRC& id) { g_bundle = new ProbeBundleModule(id); return g_bundle; }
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

    Module* CreateWg(const StringCRC& id)
    {
        g_wg = new WorldGenerationModule(id);
        g_wg->SetStrataPath(Draoi::HexWorld::Testing::ShippedStrataPath());
        g_wg->SetGuaranteesPath(CoW::WorldGeneration::Testing::ShippedGuaranteesPath());
        g_wg->SetBiomesPath(FindShippedBiomes());
        g_wg->SetRulesSidecarText(CoW::WorldGeneration::TestSidecarText());
        return g_wg;
    }

    struct BundleAppFixture
    {
        TypeRegistry reg;
        ApplicationManifestV3 manifest;
        std::unique_ptr<Application> app;

        explicit BundleAppFixture(bool withWorldGen)
        {
            g_bundle = nullptr; g_wg = nullptr;
            reg.Register(StringCRC("MessageBusHostModule"), &CreateBus);
            reg.Register(StringCRC("RandomStreamModule"), &CreateRng);
            reg.Register(StringCRC("WorldGenerationModule"), &CreateWg);
            reg.Register(StringCRC("HexWorldAssetBundleModule"), &CreateBundle);

            manifest.version = 3;
            StageDeclaration run; run.name = StringCRC("Run");
            manifest.stages.Add(run);
            manifest.initialStage = StringCRC("Run");

            ProcessingUnitDeclaration pu;
            pu.instanceId = StringCRC("SimPU");
            pu.frequencyHz = 30.0f;
            pu.dedicatedThread = false;
            const char* names[] = { "MessageBusHostModule", "RandomStreamModule", "WorldGenerationModule", "HexWorldAssetBundleModule" };
            for (const char* name : names)
            {
                const bool isWg = std::strcmp(name, "WorldGenerationModule") == 0;
                const bool isBundle = std::strcmp(name, "HexWorldAssetBundleModule") == 0;
                if (isWg && !withWorldGen) continue;
                ModuleDeclaration d;
                d.instanceId = StringCRC(name);
                d.typeId = StringCRC(name);
                d.stages.Add(StringCRC("all"));
                if (isWg)
                {
                    d.dependencies.Add(StringCRC("MessageBusHostModule"));
                    d.dependencies.Add(StringCRC("RandomStreamModule"));
                }
                if (isBundle)
                {
                    d.dependencies.Add(StringCRC("MessageBusHostModule"));
                    if (withWorldGen) d.dependencies.Add(StringCRC("WorldGenerationModule"));
                }
                pu.modules.Add(d);
            }
            manifest.processingUnits.Add(pu);
        }
        ~BundleAppFixture() { app.reset(); g_bundle = nullptr; g_wg = nullptr; }

        bool Boot()
        {
            app = std::make_unique<Application>(manifest, reg);
            if (!app->Start()) return false;
            for (int i = 0; i < 40; ++i)
            {
                app->Update(1.0f / 30.0f);
                if (g_bundle != nullptr && g_bundle->GetState() == ModuleState::kActive) return true;
            }
            return false;
        }
    };
}

TEST(HexWorldAssetBundleWorldGenBaker, ActiveWorldGenerationInstallsTheRealBaker)
{
    BundleAppFixture f(true);
    ASSERT_TRUE(f.Boot());
    ASSERT_NE(g_bundle, nullptr);
    ASSERT_NE(g_wg, nullptr);
    for (int i = 0; i < 200 && !g_bundle->TerrainBaker().HasAcceptedWorld(); ++i) f.app->Update(1.0f / 30.0f);
    // Only the real baker can report an accepted world; an unset forwarder always says no.
    EXPECT_TRUE(g_bundle->TerrainBaker().HasAcceptedWorld());
    EXPECT_EQ(g_bundle->TerrainBaker().HasAcceptedWorld(), WorldGenTerrainBaker(*g_wg).HasAcceptedWorld());
}

TEST(HexWorldAssetBundleWorldGenBaker, BakeWritesThroughTheRealBaker)
{
    BundleAppFixture f(true);
    ASSERT_TRUE(f.Boot());
    for (int i = 0; i < 200 && !g_bundle->TerrainBaker().HasAcceptedWorld(); ++i) f.app->Update(1.0f / 30.0f);
    ASSERT_TRUE(g_bundle->TerrainBaker().HasAcceptedWorld());
    const fs::path out = Dia::Testing::TempDir() / "cow_bundle_wg_baker" / "isle.wld.json";
    std::error_code ec;
    fs::create_directories(out.parent_path(), ec);
    std::string error;
    ASSERT_TRUE(g_bundle->TerrainBaker().Bake(out.string(), error)) << error;
    EXPECT_TRUE(fs::is_regular_file(out, ec));
    EXPECT_EQ(g_wg->GetTerrainBakedId(), "isle");
    fs::remove_all(out.parent_path(), ec);
}

TEST(HexWorldAssetBundleWorldGenBaker, AbsentWorldGenerationLeavesBakeUnavailableAndModuleStarts)
{
    BundleAppFixture f(false);
    ASSERT_TRUE(f.Boot());
    EXPECT_EQ(g_bundle->GetState(), ModuleState::kActive);
    EXPECT_FALSE(g_bundle->TerrainBaker().HasAcceptedWorld());
    EXPECT_EQ(g_bundle->TerrainBaker().CellCount(), -1);
    std::string error;
    EXPECT_FALSE(g_bundle->TerrainBaker().Bake("x", error));
    EXPECT_EQ(error, "World Generation is not available");
}

TEST(HexWorldAssetBundleWorldGenBaker, StopClearsTheTargetAndRestartReinstallsIt)
{
    BundleAppFixture f(true);
    ASSERT_TRUE(f.Boot());
    std::string error;
    g_bundle->StopNow();
    EXPECT_FALSE(g_bundle->TerrainBaker().HasAcceptedWorld());
    EXPECT_EQ(g_bundle->TerrainBaker().CellCount(), -1);
    EXPECT_FALSE(g_bundle->TerrainBaker().Bake("x", error));
    EXPECT_EQ(error, "World Generation is not available");

    g_bundle->StartNow();
    error.clear();
    g_bundle->TerrainBaker().Bake("x", error);
    EXPECT_NE(error, "World Generation is not available");
}
