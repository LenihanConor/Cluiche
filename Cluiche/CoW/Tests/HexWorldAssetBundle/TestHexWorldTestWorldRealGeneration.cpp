// HexWorldTestWorlds on the REAL World Generation: a real WorldGenerationModule (shipped terrain rules sidecar, shipped biome
// registry, shipped presets) generates the recipe twice and the exports must be byte-identical; the five prechecks are run
// on the generated world and printed as a diagnostic (not asserted to pass: the user reviews that at the first-bake gate).
// Not exercised here: the module's guarantee spec and site registry (the live game configures those); the bake command
// itself runs in the live module, so the first real bake is the check that the game's world passes.
#include <World/WorldGen/WorldGenerationModule.h>   // first: RandomStream.h must precede windows.h
#include <World/WorldGen/WorldGenTerrainBaker.h>
#include <World/AssetBundle/TestWorldBaker.h>
#include <World/AssetBundle/TestWorldRecipes.h>
#include <World/AssetBundle/Testing/TestWorldBakeRig.h>
#include <World/WorldGen/CoWTesting/CoWTerrainRulesTestHelpers.h>

#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldAssetBundle/WorldContentHash.h>
#include <TestPaths.h>

#include <cstdio>
#include <filesystem>
#include <string>

using namespace CoW;
using namespace CoW::Testing::TestWorldRig;
using Dia::Core::StringCRC;
namespace Bake = Draoi::HexWorld::SimRunner::Bake;
namespace fs = std::filesystem;

namespace
{
// A real WorldGenerationModule on its own (no bus): the session is settled by hand, as the real-terrain bundle tests do.
struct Gen
{
    WorldGenerationModule module{ StringCRC("WorldGenerationModule") };
    Dia::Maths::RandomStream rng{ 1 };

    Gen()
    {
        module.SetRulesSidecarText(CoW::WorldGeneration::TestSidecarText());
        module.LoadRulesSidecar();
        module.GetSession().SetBiomeRegistry(&::Draoi::HexWorld::Testing::ShippedBiomeRegistry());
        module.GetSession().SetPresetDirectories(
            Dia::Testing::RepoPath("Cluiche/Assets/CoW/Global/WorldGen/Presets").string(), std::string());
    }

    void Settle()
    {
        for (int i = 0; i < 400 && (module.GetSession().IsDirty() || module.GetSession().IsGenerating()); ++i)
            module.GetSession().Tick(rng);
    }

    // The same three steps TerrainParticipant applies for a {preset, seed, size} terrain part.
    bool Load(const Bake::Recipe& recipe)
    {
        Json::Value load(Json::objectValue);
        load["id"] = recipe.preset.AsCStr();
        load["unlock"] = true;
        if (!module.GetSession().PresetLoad(load)["success"].asBool()) return false;
        Json::Value size(Json::objectValue);
        size["size"] = "Small";
        size["unlock"] = true;
        if (!module.GetSession().SetSize(size)["success"].asBool()) return false;
        Json::Value regen(Json::objectValue);
        regen["seed"] = static_cast<Json::UInt64>(recipe.seed);
        if (!module.GetSession().Regenerate(regen)["success"].asBool()) return false;
        Settle();
        return module.GetSession().Revision() > 0 && !module.GetSession().IsGenerating();
    }

    AcceptedWorld Accepted()
    {
        AcceptedWorld a;
        a.world = module.GetCurrentWorld();
        a.presetId = module.GetSession().PresetId();
        a.seed = module.GetSession().Seed();
        a.size = 0;   // Small, checked by Load
        return a;
    }
};

fs::path Scratch(const char* name)
{
    const fs::path dir = Dia::Testing::TempDir() / name;
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);
    return dir;
}

void PrintDiagnostic(const char* id, const TestWorldBakeResult& res)
{
    std::printf("[ DIAG ] %s: %s\n", id, res.windText.c_str());
    for (unsigned i = 0; i < res.report.results.Size(); ++i)
    {
        const Bake::PrecheckResult& p = res.report.results[i];
        std::printf("[ DIAG ] %s: %-24s %s measured %.6g threshold %.6g margin %.6g\n", id, Bake::PrecheckName(p.id),
                    p.passed ? "PASS" : "FAIL", p.measured, p.threshold, p.margin);
    }
    std::printf("[ DIAG ] %s: bake %s%s%s\n", id, res.ok ? "would succeed, hash " : "refused",
                res.ok ? res.newHash.c_str() : ": ", res.ok ? "" : res.error.c_str());
}
}

TEST(HexWorldTestWorldsRealGeneration, GeneratingCoastRangeTwiceGivesByteIdenticalExportsAndTheSameHash)
{
    const Bake::Recipe& recipe = *FindTestWorldRecipe("coast_range");
    const fs::path dir = Scratch("hwtw_real_determinism");

    Gen a;
    ASSERT_TRUE(a.Load(recipe));
    const fs::path fileA = dir / "a.wld.json";
    ASSERT_TRUE(a.module.ExportWorldFileToPath(fileA.string())["success"].asBool());

    Gen b;
    ASSERT_TRUE(b.Load(recipe));
    const fs::path fileB = dir / "b.wld.json";
    ASSERT_TRUE(b.module.ExportWorldFileToPath(fileB.string())["success"].asBool());

    const std::string textA = ReadFile(fileA.string());
    const std::string textB = ReadFile(fileB.string());
    ASSERT_FALSE(textA.empty());
    EXPECT_EQ(textA, textB) << "the same recipe must export the same bytes";

    Json::Value docA, docB;
    Json::Reader reader;
    ASSERT_TRUE(reader.parse(textA, docA));
    ASSERT_TRUE(reader.parse(textB, docB));
    const std::string hashA = Draoi::HexWorld::AssetBundle::WorldContentHash(docA);
    const std::string hashB = Draoi::HexWorld::AssetBundle::WorldContentHash(docB);
    EXPECT_EQ(hashA.size(), 16u);
    EXPECT_EQ(hashA, hashB);
    EXPECT_EQ(hashA, a.module.GetWorldContentHash());
    EXPECT_EQ(hashB, b.module.GetWorldContentHash());
    std::printf("[ DIAG ] coast_range export hash %s (%zu bytes)\n", hashA.c_str(), textA.size());
}

TEST(HexWorldTestWorldsRealGeneration, RecipesGenerateWithTheirOwnProvenanceAndThePrechecksAreReportedOnTheRealWorld)
{
    for (unsigned i = 0; i < TestWorldRecipeCount(); ++i)
    {
        const Bake::Recipe& recipe = TestWorldRecipeAt(i);
        const std::string id = TestWorldRecipeName(i);
        Gen g;
        ASSERT_TRUE(g.Load(recipe)) << id;
        const AcceptedWorld accepted = g.Accepted();
        ASSERT_NE(accepted.world, nullptr) << id;
        EXPECT_EQ(accepted.presetId, recipe.preset.AsCStr()) << "the session keeps the preset id after the load steps: " << id;
        EXPECT_EQ(accepted.seed, recipe.seed) << id;
        EXPECT_EQ(accepted.world->dimensions.width, 66) << id;   // Small = 66x42
        EXPECT_EQ(accepted.world->dimensions.height, 42) << id;

        // The real baker seam over the real module, a temp source tree seeded with the shipped catalogue.
        SourceTree tree(("hwtw_real_" + id).c_str());
        WorldGenTerrainBaker seam(g.module);
        TestWorldBaker baker(seam, tree.Source());
        const TestWorldBakeResult res = baker.Bake(id, accepted, true);
        EXPECT_TRUE(res.prechecksRan) << id << ": " << res.error;
        EXPECT_EQ(res.report.results.Size(), recipe.prechecks.Size()) << id;
        PrintDiagnostic(id.c_str(), res);
        if (res.ok)
        {
            EXPECT_EQ(res.newHash, g.module.GetWorldContentHash()) << "the catalogue hash is the module's content hash: " << id;
            EXPECT_TRUE(fs::exists(tree.Baked(id.c_str()))) << id;
        }
        else
        {
            EXPECT_EQ(res.field, "prechecks") << "the only expected refusal on the real world is a precheck: " << res.error;
            EXPECT_FALSE(fs::exists(tree.Baked(id.c_str()))) << "a refused bake wrote nothing: " << id;
        }
    }
}
