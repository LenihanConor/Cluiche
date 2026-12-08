// Shared Application fixture for the World Generation import / validate tests: a real Application (bus + rng + World
// Generation on a SimPU) so WorldGenerationComplete is observable. Include AFTER <Modules/WorldGen/WorldGenerationModule.h>
// (RandomStream.h must precede windows.h). Everything is in an unnamed namespace: each test TU gets its own copy.
#pragma once
#include <TestPaths.h>
#include <Modules/WorldGen/WorldGenerationModule.h>
#include <Shared/WorldGeneration/CoWTesting/CoWTerrainRulesTestHelpers.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldTerrain/Testing/TestGuarantees.h>
#include <DiaApplicationFlow/Application.h>
#include <DiaApplicationFlow/TypeRegistry.h>
#include <DiaApplicationFlow/ProcessingUnit.h>
#include <DiaApplicationFlow/Manifest/ApplicationManifestV3.h>
#include <Modules/MessageBusHostModule.h>
#include <Modules/Plumbing/RandomStreamModule.h>
#include <DiaCore/Json/external/json/json.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

namespace
{
    namespace wgfs = std::filesystem;

    Cluiche::AppFlow::MessageBusHostModule* g_wgBus = nullptr;
    CoW::WorldGenerationModule*             g_wgMod = nullptr;
    CoW::RandomStreamModule*                g_wgRng = nullptr;

    Dia::ApplicationFlow::Module* CreateWgBus(const Dia::Core::StringCRC& id) { g_wgBus = new Cluiche::AppFlow::MessageBusHostModule(id); return g_wgBus; }
    Dia::ApplicationFlow::Module* CreateWgRng(const Dia::Core::StringCRC& id) { g_wgRng = new CoW::RandomStreamModule(id); return g_wgRng; }

    std::string FindShippedBiomesForWg()
    {
        std::error_code ec;
        wgfs::path dir = wgfs::absolute(wgfs::path(__FILE__), ec).parent_path();
        while (!dir.empty())
        {
            const wgfs::path candidate = dir / "Cluiche/Assets/CoW/Global/World/biomes.json";
            if (wgfs::is_regular_file(candidate, ec)) return candidate.string();
            const wgfs::path parent = dir.parent_path();
            if (parent == dir) break;
            dir = parent;
        }
        return {};
    }

    Dia::ApplicationFlow::Module* CreateWgModule(const Dia::Core::StringCRC& id)
    {
        g_wgMod = new CoW::WorldGenerationModule(id);
        g_wgMod->SetStrataPath(Draoi::HexWorld::Testing::ShippedStrataPath());
        g_wgMod->SetGuaranteesPath(CoW::WorldGeneration::Testing::ShippedGuaranteesPath());
        g_wgMod->SetBiomesPath(FindShippedBiomesForWg());
        g_wgMod->SetRulesSidecarText(CoW::WorldGeneration::TestSidecarText());
        return g_wgMod;
    }

    struct WgAppFixture
    {
        static constexpr float kDt = 1.0f / 30.0f;
        Dia::ApplicationFlow::TypeRegistry reg;
        Dia::ApplicationFlow::ApplicationManifestV3 manifest;
        std::unique_ptr<Dia::ApplicationFlow::Application> app;
        Cluiche::AppFlow::MessageBusHostModule* bus = nullptr;
        CoW::WorldGenerationModule* wg = nullptr;
        Dia::MessageBus::BusSubscriptionHandle sub;
        std::vector<CoW::WorldGenerationComplete> msgs;
        wgfs::path dir;

        explicit WgAppFixture(const char* tag)
        {
            using namespace Dia::ApplicationFlow;
            using Dia::Core::StringCRC;
            dir = Dia::Testing::TempDir() / (std::string("cow_wg_app_") + tag);
            std::error_code ec;
            wgfs::remove_all(dir, ec);
            wgfs::create_directories(dir, ec);

            reg.Register(StringCRC("MessageBusHostModule"), &CreateWgBus);
            reg.Register(StringCRC("RandomStreamModule"), &CreateWgRng);
            reg.Register(StringCRC("WorldGenerationModule"), &CreateWgModule);

            manifest.version = 3;
            StageDeclaration run; run.name = StringCRC("Run");
            manifest.stages.Add(run);
            manifest.initialStage = StringCRC("Run");

            ProcessingUnitDeclaration pu;
            pu.instanceId = StringCRC("SimPU");
            pu.frequencyHz = 30.0f;
            pu.dedicatedThread = false;
            for (const char* name : { "MessageBusHostModule", "RandomStreamModule", "WorldGenerationModule" })
            {
                ModuleDeclaration d;
                d.instanceId = StringCRC(name);
                d.typeId = StringCRC(name);
                d.stages.Add(StringCRC("all"));
                if (std::strcmp(name, "WorldGenerationModule") == 0)
                {
                    d.dependencies.Add(StringCRC("MessageBusHostModule"));
                    d.dependencies.Add(StringCRC("RandomStreamModule"));
                }
                pu.modules.Add(d);
            }
            manifest.processingUnits.Add(pu);
        }
        ~WgAppFixture()
        {
            sub = Dia::MessageBus::BusSubscriptionHandle();
            app.reset();
            std::error_code ec;
            wgfs::remove_all(dir, ec);
        }

        bool Boot()
        {
            using Dia::Core::StringCRC;
            g_wgBus = nullptr; g_wgMod = nullptr; g_wgRng = nullptr;
            app = std::make_unique<Dia::ApplicationFlow::Application>(manifest, reg);
            if (!app->Start()) return false;
            bus = g_wgBus;
            wg = g_wgMod;
            if (!bus || !wg) return false;
            bus->GetBus().RegisterType<CoW::WorldGenerationComplete, 4>();
            sub = bus->GetBus().Subscribe<CoW::WorldGenerationComplete>(StringCRC("TestWgAppSink"),
                [this](const CoW::WorldGenerationComplete& m) { msgs.push_back(m); });
            for (int i = 0; i < 20; ++i)
            {
                app->Update(kDt);
                if (wg->GetState() == Dia::ApplicationFlow::ModuleState::kActive) { Pump(3); return true; }
            }
            return false;
        }
        void Pump(int frames) { for (int i = 0; i < frames; ++i) app->Update(kDt); }

        // Exports the current world to <dir>/<file>, then moves the live world on to a different seed.
        wgfs::path ExportThenDiverge(const char* file, int divergeSeed = 4242)
        {
            const wgfs::path target = dir / file;
            EXPECT_TRUE(wg->ExportWorldFileToPath(target.string())["success"].asBool());
            Json::Value a(Json::objectValue);
            a["seed"] = divergeSeed;
            wg->GetSession().Set(a);
            wg->NotifyAction();
            Pump(4);
            return target;
        }
    };
}
