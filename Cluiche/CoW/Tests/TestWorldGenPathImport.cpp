// CoW::WorldGenerationModule::ImportWorldFileFromPath (path-accepting import beside the name-based one) and
// CoW::WorldGenTerrainBaker (World Generation's ITerrainBaker implementation).
#include <TestPaths.h>
#include <gtest/gtest.h>
#include <Modules/WorldGen/WorldGenerationModule.h>   // first: RandomStream.h must precede windows.h (min/max macros)
#include <Modules/WorldGen/WorldGenTerrainBaker.h>
#include <Shared/WorldGeneration/CoWTesting/CoWTerrainRulesTestHelpers.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldAssetBundle/WorldContentHash.h>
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
#include <sstream>
#include <string>
#include <vector>

using namespace Dia::ApplicationFlow;
using namespace Dia::Core;
using namespace CoW;

namespace
{
    namespace fs = std::filesystem;

    Cluiche::AppFlow::MessageBusHostModule* g_bus = nullptr;
    WorldGenerationModule*                  g_wg  = nullptr;
    RandomStreamModule*                     g_rng = nullptr;

    Module* CreateBus(const StringCRC& id) { g_bus = new Cluiche::AppFlow::MessageBusHostModule(id); return g_bus; }
    Module* CreateRng(const StringCRC& id) { g_rng = new RandomStreamModule(id); return g_rng; }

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

    constexpr float kDt = 1.0f / 30.0f;

    // A real Application (bus + rng + World Generation on a SimPU) so WorldGenerationComplete is observable.
    struct AppFixture
    {
        TypeRegistry reg;
        ApplicationManifestV3 manifest;
        std::unique_ptr<Application> app;
        Cluiche::AppFlow::MessageBusHostModule* bus = nullptr;
        WorldGenerationModule* wg = nullptr;
        Dia::MessageBus::BusSubscriptionHandle sub;
        std::vector<WorldGenerationComplete> msgs;
        fs::path dir;

        explicit AppFixture(const char* tag)
        {
            dir = Dia::Testing::TempDir() / (std::string("cow_path_import_") + tag);
            std::error_code ec;
            fs::remove_all(dir, ec);
            fs::create_directories(dir, ec);

            reg.Register(StringCRC("MessageBusHostModule"), &CreateBus);
            reg.Register(StringCRC("RandomStreamModule"), &CreateRng);
            reg.Register(StringCRC("WorldGenerationModule"), &CreateWg);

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
        ~AppFixture()
        {
            sub = Dia::MessageBus::BusSubscriptionHandle();
            app.reset();
            std::error_code ec;
            fs::remove_all(dir, ec);
        }

        bool Boot()
        {
            g_bus = nullptr; g_wg = nullptr; g_rng = nullptr;
            app = std::make_unique<Application>(manifest, reg);
            if (!app->Start()) return false;
            bus = g_bus;
            wg = g_wg;
            if (!bus || !wg) return false;
            bus->GetBus().RegisterType<WorldGenerationComplete, 4>();
            sub = bus->GetBus().Subscribe<WorldGenerationComplete>(StringCRC("TestPathImportSink"),
                [this](const WorldGenerationComplete& m) { msgs.push_back(m); });
            for (int i = 0; i < 20; ++i)
            {
                app->Update(kDt);
                if (wg->GetState() == ModuleState::kActive) { Pump(3); return true; }
            }
            return false;
        }
        void Pump(int frames) { for (int i = 0; i < frames; ++i) app->Update(kDt); }

        // Exports the current world to <dir>/<file>, then moves the live world on to a different seed.
        fs::path ExportThenDiverge(const char* file)
        {
            const fs::path target = dir / file;
            EXPECT_TRUE(wg->ExportWorldFileToPath(target.string())["success"].asBool());
            Json::Value a(Json::objectValue);
            a["seed"] = 4242;
            wg->GetSession().Set(a);
            wg->NotifyAction();
            Pump(4);
            return target;
        }
    };

    // Module on its own (no bus): enough for export / bake / name import.
    struct ModuleFixture
    {
        WorldGenerationModule module{ StringCRC("WorldGenerationModule") };
        bool rulesReady = [this]
        {
            module.SetRulesSidecarText(CoW::WorldGeneration::TestSidecarText());
            module.LoadRulesSidecar();
            module.GetSession().SetBiomeRegistry(&::Draoi::HexWorld::Testing::ShippedBiomeRegistry());
            return true;
        }();
        Dia::Maths::RandomStream rng{ 1 };
        fs::path dir;

        explicit ModuleFixture(const char* tag)
        {
            dir = Dia::Testing::TempDir() / (std::string("cow_bake_") + tag);
            std::error_code ec;
            fs::remove_all(dir, ec);
            fs::create_directories(dir / "named", ec);
            module.GetSession().SetWorldDirectories("", (dir / "named").string());
        }
        ~ModuleFixture()
        {
            std::error_code ec;
            fs::remove_all(dir, ec);
        }
        void Settle() { for (int i = 0; i < 80 && (module.GetSession().IsDirty() || module.GetSession().IsGenerating()); ++i) module.GetSession().Tick(rng); }
    };
}

TEST(WorldGenPathImport, ImportLocksTheWorldAndRestoresTheExportedCells)
{
    AppFixture f("locked");
    ASSERT_TRUE(f.Boot());
    const std::string hashBefore = f.wg->GetWorldContentHash();
    const fs::path file = f.ExportThenDiverge("a.wld.json");
    ASSERT_NE(f.wg->GetWorldContentHash(), hashBefore);
    EXPECT_FALSE(f.wg->GetSession().IsLocked());

    const Json::Value r = f.wg->ImportWorldFileFromPath(file.string());
    ASSERT_TRUE(r["success"].asBool()) << r["error"].asString();
    EXPECT_TRUE(r["locked"].asBool());
    EXPECT_TRUE(f.wg->GetSession().IsLocked());
    EXPECT_TRUE(f.wg->GetSession().IsImported());
    EXPECT_EQ(f.wg->GetWorldContentHash(), hashBefore);
    EXPECT_EQ(r["revision"].asUInt(), f.wg->GetWorldRevision());

    // Locked (SD-S1-009): a Set is refused without unlock.
    Json::Value a(Json::objectValue);
    a["seed"] = 1;
    const Json::Value refused = f.wg->GetSession().Set(a);
    EXPECT_FALSE(refused["success"].asBool());
    EXPECT_TRUE(refused["locked"].asBool());
}

TEST(WorldGenPathImport, CompletionIsPublishedExactlyOnceWithTheNewRevision)
{
    AppFixture f("publish");
    ASSERT_TRUE(f.Boot());
    const fs::path file = f.ExportThenDiverge("a.wld.json");
    f.Pump(4);
    const size_t before = f.msgs.size();

    ASSERT_TRUE(f.wg->ImportWorldFileFromPath(file.string())["success"].asBool());
    f.Pump(6);
    ASSERT_EQ(f.msgs.size(), before + 1);
    EXPECT_EQ(f.msgs.back().worldRevision, f.wg->GetWorldRevision());
    EXPECT_EQ(f.msgs.back().seed, f.wg->GetSession().Seed());
    f.Pump(10);
    EXPECT_EQ(f.msgs.size(), before + 1);
}

TEST(WorldGenPathImport, MalformedFileLeavesWorldAndRevisionUntouched)
{
    AppFixture f("malformed");
    ASSERT_TRUE(f.Boot());
    const fs::path garbage = f.dir / "garbage.wld.json";
    { std::ofstream(garbage) << "{ this is not json"; }
    const fs::path wrongShape = f.dir / "empty.wld.json";
    { std::ofstream(wrongShape) << "{\"version\":1,\"cells\":[1,2,3]}"; }
    const fs::path good = f.ExportThenDiverge("good.wld.json");
    const uint32_t revisionAfterDiverge = f.wg->GetWorldRevision();
    const std::string hashAfterDiverge = f.wg->GetWorldContentHash();
    f.Pump(4);
    const size_t msgsAfterDiverge = f.msgs.size();

    // A truncated copy of a valid file.
    std::string text;
    { std::ifstream in(good, std::ios::binary); std::stringstream ss; ss << in.rdbuf(); text = ss.str(); }
    const fs::path truncated = f.dir / "truncated.wld.json";
    { std::ofstream(truncated, std::ios::binary) << text.substr(0, text.size() / 2); }

    for (const fs::path& bad : { garbage, wrongShape, truncated })
    {
        const Json::Value r = f.wg->ImportWorldFileFromPath(bad.string());
        EXPECT_FALSE(r["success"].asBool()) << bad;
        EXPECT_TRUE(r["error"].isString()) << bad;
        EXPECT_EQ(f.wg->GetWorldRevision(), revisionAfterDiverge) << bad;
        EXPECT_EQ(f.wg->GetWorldContentHash(), hashAfterDiverge) << bad;
        EXPECT_FALSE(f.wg->GetSession().IsLocked()) << bad;
        EXPECT_EQ(f.wg->GetTerrainBakedId(), std::string()) << bad;
    }
    f.Pump(6);
    EXPECT_EQ(f.msgs.size(), msgsAfterDiverge);
}

TEST(WorldGenPathImport, MissingFileAndBadPathsAreCleanFailures)
{
    AppFixture f("missing");
    ASSERT_TRUE(f.Boot());
    f.Pump(4);
    const uint32_t revision = f.wg->GetWorldRevision();
    const size_t msgs = f.msgs.size();

    EXPECT_FALSE(f.wg->ImportWorldFileFromPath((f.dir / "nope.wld.json").string())["success"].asBool());
    EXPECT_FALSE(f.wg->ImportWorldFileFromPath("relative.wld.json")["success"].asBool());
    EXPECT_FALSE(f.wg->ImportWorldFileFromPath("")["success"].asBool());
    EXPECT_FALSE(f.wg->ImportWorldFileFromPath(f.dir.string())["success"].asBool());   // a directory
    EXPECT_EQ(f.wg->GetWorldRevision(), revision);
    EXPECT_FALSE(f.wg->GetSession().IsLocked());
    f.Pump(6);
    EXPECT_EQ(f.msgs.size(), msgs);
}

TEST(WorldGenPathImport, NameBasedImportStillWorks)
{
    AppFixture f("named");
    ASSERT_TRUE(f.Boot());
    f.wg->GetSession().SetWorldDirectories("", f.dir.string());
    const std::string hashBefore = f.wg->GetWorldContentHash();
    Json::Value ex(Json::objectValue);
    ex["name"] = "w";
    ASSERT_TRUE(f.wg->ExportWorldFile(ex)["success"].asBool());
    Json::Value a(Json::objectValue);
    a["seed"] = 4242;
    f.wg->GetSession().Set(a);
    f.wg->NotifyAction();
    f.Pump(4);
    f.Pump(2);
    const size_t before = f.msgs.size();

    const Json::Value r = f.wg->ImportWorldFile(ex);
    ASSERT_TRUE(r["success"].asBool()) << r["error"].asString();
    EXPECT_TRUE(f.wg->GetSession().IsLocked());
    EXPECT_EQ(f.wg->GetWorldContentHash(), hashBefore);
    f.Pump(6);
    EXPECT_EQ(f.msgs.size(), before + 1);
    EXPECT_EQ(f.msgs.back().worldRevision, f.wg->GetWorldRevision());
    EXPECT_EQ(f.wg->GetTerrainBakedId(), std::string());   // a name-based import does not claim a baked id
}

TEST(WorldGenPathImport, PathImportRecordsTheFileStemAsBakedIdUntilTheWorldChanges)
{
    AppFixture f("stem");
    ASSERT_TRUE(f.Boot());
    const fs::path file = f.ExportThenDiverge("isle.wld.json");
    ASSERT_TRUE(f.wg->ImportWorldFileFromPath(file.string())["success"].asBool());
    EXPECT_EQ(f.wg->GetTerrainBakedId(), "isle");

    Json::Value a(Json::objectValue);
    a["seed"] = 9;
    a["unlock"] = true;
    ASSERT_TRUE(f.wg->GetSession().Set(a)["success"].asBool());
    f.wg->NotifyAction();
    f.Pump(6);
    EXPECT_EQ(f.wg->GetTerrainBakedId(), std::string());
}

TEST(WorldGenBake, BakeWritesTheFileAndRecordsBakedIdAndHash)
{
    ModuleFixture f("record");
    f.Settle();
    WorldGenTerrainBaker baker(f.module);
    ASSERT_TRUE(baker.HasAcceptedWorld());
    EXPECT_EQ(f.module.GetTerrainBakedId(), std::string());

    const fs::path target = f.dir / "Baked" / "isle.wld.json";
    std::string error;
    ASSERT_TRUE(baker.Bake(target.string(), error)) << error;
    EXPECT_TRUE(fs::is_regular_file(target));
    EXPECT_EQ(f.module.GetTerrainBakedId(), "isle");
    const std::string hash = f.module.GetWorldContentHash();
    EXPECT_EQ(hash.size(), 16u);

    // The recorded hash is the hash of the baked file's document.
    std::ifstream in(target, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    Json::Value doc;
    Json::CharReaderBuilder b;
    std::string errs;
    std::istringstream is(ss.str());
    ASSERT_TRUE(Json::parseFromStream(b, is, &doc, &errs)) << errs;
    EXPECT_EQ(Draoi::HexWorld::AssetBundle::WorldContentHash(doc), hash);
}

TEST(WorldGenBake, NoWorldMeansNothingToBake)
{
    ModuleFixture f("noworld");
    WorldGenTerrainBaker baker(f.module);
    EXPECT_FALSE(baker.HasAcceptedWorld());
    std::string error;
    const fs::path target = f.dir / "none.wld.json";
    EXPECT_FALSE(baker.Bake(target.string(), error));
    EXPECT_FALSE(error.empty());
    EXPECT_FALSE(fs::exists(target));
    EXPECT_EQ(f.module.GetTerrainBakedId(), std::string());
}

TEST(WorldGenBake, BakedIdIsClearedWhenTheWorldRegenerates)
{
    ModuleFixture f("regen");
    f.Settle();
    WorldGenTerrainBaker baker(f.module);
    std::string error;
    ASSERT_TRUE(baker.Bake((f.dir / "isle.wld.json").string(), error)) << error;
    ASSERT_EQ(f.module.GetTerrainBakedId(), "isle");

    Json::Value a(Json::objectValue);
    a["seed"] = 31337;
    ASSERT_TRUE(f.module.GetSession().Set(a)["success"].asBool());
    f.Settle();
    EXPECT_EQ(f.module.GetTerrainBakedId(), std::string());

    // Baking again re-records against the new world.
    ASSERT_TRUE(baker.Bake((f.dir / "isle2.wld.json").string(), error)) << error;
    EXPECT_EQ(f.module.GetTerrainBakedId(), "isle2");
}

TEST(WorldGenBake, BakedIdIsClearedByANameBasedImport)
{
    ModuleFixture f("nameimport");
    f.Settle();
    Json::Value ex(Json::objectValue);
    ex["name"] = "w";
    ASSERT_TRUE(f.module.ExportWorldFile(ex)["success"].asBool());
    WorldGenTerrainBaker baker(f.module);
    std::string error;
    ASSERT_TRUE(baker.Bake((f.dir / "isle.wld.json").string(), error)) << error;
    ASSERT_EQ(f.module.GetTerrainBakedId(), "isle");
    ASSERT_TRUE(f.module.ImportWorldFile(ex)["success"].asBool());
    EXPECT_EQ(f.module.GetTerrainBakedId(), std::string());
}

TEST(WorldGenBake, UnwritablePathFailsAndDoesNotMarkBaked)
{
    ModuleFixture f("unwritable");
    f.Settle();
    WorldGenTerrainBaker baker(f.module);
    const fs::path blocker = f.dir / "blocker";
    { std::ofstream(blocker) << "x"; }
    std::string error;
    EXPECT_FALSE(baker.Bake((blocker / "isle.wld.json").string(), error));
    EXPECT_FALSE(error.empty());
    EXPECT_EQ(f.module.GetTerrainBakedId(), std::string());

    error.clear();
    EXPECT_FALSE(baker.Bake("relative.wld.json", error));
    EXPECT_FALSE(error.empty());
    EXPECT_EQ(f.module.GetTerrainBakedId(), std::string());
}

TEST(WorldGenBake, FailedBakeKeepsAnEarlierBakedId)
{
    ModuleFixture f("keep");
    f.Settle();
    WorldGenTerrainBaker baker(f.module);
    std::string error;
    ASSERT_TRUE(baker.Bake((f.dir / "isle.wld.json").string(), error)) << error;
    EXPECT_FALSE(baker.Bake("relative.wld.json", error));
    EXPECT_EQ(f.module.GetTerrainBakedId(), "isle");
}

TEST(WorldGenBake, BakedIdOfTakesTheFileNameUpToItsFirstDot)
{
    EXPECT_EQ(WorldGenTerrainBaker::BakedIdOf("WorldGen/Baked/isle.wld.json"), "isle");
    EXPECT_EQ(WorldGenTerrainBaker::BakedIdOf("C:/a b/my isle.wld.json"), "my isle");
    EXPECT_EQ(WorldGenTerrainBaker::BakedIdOf(R"(C:\a b\my isle.wld.json)"), "my isle");
    EXPECT_EQ(WorldGenTerrainBaker::BakedIdOf("isle"), "isle");
    EXPECT_EQ(WorldGenTerrainBaker::BakedIdOf("a.b.c.wld.json"), "a");
    EXPECT_EQ(WorldGenTerrainBaker::BakedIdOf("dir.with.dots/isle.wld.json"), "isle");
    EXPECT_EQ(WorldGenTerrainBaker::BakedIdOf("\xC3\xA9le.wld.json"), "\xC3\xA9le");   // UTF-8 bytes pass through untouched
    EXPECT_EQ(WorldGenTerrainBaker::BakedIdOf(""), "");
    EXPECT_EQ(WorldGenTerrainBaker::BakedIdOf("dir/"), "");
}

TEST(WorldGenBake, PathWithSpacesAndAccentsBakesAndImportsBack)
{
    ModuleFixture f("spaces");
    f.Settle();
    WorldGenTerrainBaker baker(f.module);
    const fs::path dir = f.dir / fs::path(L"Baked dir \u00e9\u00fc");
    const fs::path target = dir / fs::path(L"my \u00e9 isle.wld.json");
    std::string error;
    ASSERT_TRUE(baker.Bake(target.string(), error)) << error;
    EXPECT_TRUE(fs::is_regular_file(target));
    EXPECT_EQ(f.module.GetTerrainBakedId(), WorldGenTerrainBaker::BakedIdOf(target.string()));
    EXPECT_FALSE(f.module.GetTerrainBakedId().empty());

    const std::string hash = f.module.GetWorldContentHash();
    const Json::Value r = f.module.ImportWorldFileFromPath(target.string());
    ASSERT_TRUE(r["success"].asBool()) << r["error"].asString();
    EXPECT_EQ(f.module.GetWorldContentHash(), hash);
}

TEST(WorldGenPathImport, DocumentWithoutProvenanceSeedIsACleanOutcomeNotACrash)
{
    ModuleFixture f("noseed");
    f.Settle();
    const fs::path file = f.dir / "full.wld.json";
    ASSERT_TRUE(f.module.ExportWorldFileToPath(file.string())["success"].asBool());
    std::ifstream in(file, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    Json::Value doc;
    Json::CharReaderBuilder b;
    std::string errs;
    std::istringstream is(ss.str());
    ASSERT_TRUE(Json::parseFromStream(b, is, &doc, &errs)) << errs;
    ASSERT_TRUE(doc["provenance"].isMember("seed"));
    doc["provenance"].removeMember("seed");

    const std::string hashBefore = f.module.GetWorldContentHash();
    const uint32_t revBefore = f.module.GetWorldRevision();
    const Json::Value r = f.module.ImportWorldFileFromDocument(doc);
    ASSERT_TRUE(r.isObject());
    if (r["success"].asBool())
    {
        EXPECT_EQ(f.module.GetWorldRevision(), revBefore + 1);   // accepted: one revision bump, locked
        EXPECT_TRUE(f.module.GetSession().IsLocked());
    }
    else
    {
        EXPECT_FALSE(r["error"].asString().empty());             // refused: nothing changed
        EXPECT_EQ(f.module.GetWorldRevision(), revBefore);
        EXPECT_EQ(f.module.GetWorldContentHash(), hashBefore);
    }
}
