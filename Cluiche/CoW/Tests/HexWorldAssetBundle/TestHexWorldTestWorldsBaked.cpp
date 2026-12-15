// Regression gate on the SHIPPED baked test worlds (bake-test-worlds ACs 8 and 11): each baked file still hashes to the
// catalogue's terrain_hash, imports as a 66x42 world, passes its declared prechecks and carries its recipe's provenance;
// and the SimRunner library has no include of anything under CoW.
#include <World/WorldGen/Testing/WorldJsonTestWorlds.h>   // first: pulls the test import context
#include <World/AssetBundle/TestWorldBaker.h>
#include <World/AssetBundle/TestWorldRecipes.h>

#include <DraoiHexWorldAssetBundle/WorldContentHash.h>
#include <DraoiHexWorldSimRunner/Bake/Recipe.h>
#include <DraoiHexWorldTerrain/WorldJson.h>
#include <DraoiHexWorldWeather/WindDirection.h>
#include <TestPaths.h>

#include <DiaGeometry2D/Grid/HexTopology.h>

#include <json/json.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

using namespace CoW;
namespace Bake = Draoi::HexWorld::SimRunner::Bake;
namespace fs = std::filesystem;

namespace
{
std::string Slurp(const fs::path& p)
{
    std::ifstream in(p, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

std::string BakedPath(const char* id)
{
    return std::string("Cluiche/Assets/CoW/Global/WorldGen/Baked/") + id + ".wld.json";
}

bool Parse(const std::string& text, Json::Value& out)
{
    Json::Reader r;
    return r.parse(text, out);
}

// The catalogue record whose source_path is the baked file of `id`; null when absent.
const Json::Value* FindRecord(const Json::Value& cat, const char* id)
{
    const std::string want = std::string("Global/WorldGen/Baked/") + id + ".wld.json";
    const Json::Value& assets = cat["assets"];
    for (Json::ArrayIndex i = 0; i < assets.size(); ++i)
        if (assets[i]["source_path"].asString() == want) return &assets[i];
    return nullptr;
}

// Every shipped recipe, so a world added to the table is covered without editing this file.
void ForEachShipped(void (*check)(const Bake::Recipe&, const char*))
{
    ASSERT_GT(TestWorldRecipeCount(), 0u);
    for (unsigned i = 0; i < TestWorldRecipeCount(); ++i) check(TestWorldRecipeAt(i), TestWorldRecipeName(i));
}

void CheckHash(const Bake::Recipe&, const char* id)
{
    const std::string text = Slurp(Dia::Testing::RepoPath(BakedPath(id).c_str()));
    ASSERT_FALSE(text.empty()) << "world '" << id << "': baked file missing";
    Json::Value doc;
    ASSERT_TRUE(Parse(text, doc)) << "world '" << id << "': baked file is not valid JSON";
    Json::Value cat;
    ASSERT_TRUE(Parse(Slurp(Dia::Testing::RepoPath("Cluiche/Assets/CoW/assets.catalogue.json")), cat));
    const Json::Value* rec = FindRecord(cat, id);
    ASSERT_NE(rec, nullptr) << "world '" << id << "': no catalogue record for the baked file";
    const std::string recorded = (*rec)["terrain_hash"].asString();
    const std::string actual = Draoi::HexWorld::AssetBundle::WorldContentHash(doc);
    EXPECT_EQ(recorded, actual) << "world '" << id << "': catalogue terrain_hash " << recorded << " but the baked file hashes to " << actual;
}

bool Import(const char* id, Draoi::HexWorld::WorldStructure& world, std::string& text)
{
    text = Slurp(Dia::Testing::RepoPath(BakedPath(id).c_str()));
    const auto r = Draoi::HexWorld::ImportWorldText(text, CoW::WorldGeneration::Testing::TestImportContext(), world);
    EXPECT_TRUE(r.ok) << "world '" << id << "': import failed: " << r.error.field << ": " << r.error.message;
    return r.ok;
}

void CheckImport(const Bake::Recipe&, const char* id)
{
    Draoi::HexWorld::WorldStructure world;
    std::string text;
    ASSERT_TRUE(Import(id, world, text));
    EXPECT_EQ(world.dimensions.width, 66) << "world '" << id << "'";
    EXPECT_EQ(world.dimensions.height, 42) << "world '" << id << "'";
}

// Task 18 (AC 37): the shipped files are cow.world version 2, so import rebuilds a lakes-only basin table.
void CheckLakeOnlyBasins(const Bake::Recipe&, const char* id)
{
    using namespace Draoi::HexWorld;
    const std::string text = Slurp(Dia::Testing::RepoPath(BakedPath(id).c_str()));
    WorldStructure world;
    const auto r = ImportWorldText(text, CoW::WorldGeneration::Testing::TestImportContext(), world);
    ASSERT_TRUE(r.ok) << "world '" << id << "'";
    size_t basinWarnings = 0;
    for (const std::string& w : r.warnings) { if (w.find("predates basin data") != std::string::npos) { ++basinWarnings; } }
    EXPECT_EQ(basinWarnings, 1u) << "world '" << id << "'";
    EXPECT_TRUE(world.basinsFromLakesOnly) << "world '" << id << "'";

    const int w = world.dimensions.width, h = world.dimensions.height;
    const size_t n = static_cast<size_t>(w * h);
    ASSERT_EQ(world.bedElevation.size(), n);
    const Cell* cells = world.Cells();
    for (size_t i = 0; i < n; ++i) { ASSERT_EQ(world.bedElevation[i], cells[i].elevation) << "world '" << id << "' cell " << i; }

    // Independent flood fill of the Lake cells.
    const Dia::Geometry2D::HexTopology topo(w, h);
    std::vector<int> label(n, -1);
    int components = 0;
    std::vector<int> expectedCells;
    for (size_t s = 0; s < n; ++s)
    {
        if (cells[s].waterSource != WaterSource::Lake) { continue; }
        expectedCells.push_back(static_cast<int>(s));
        if (label[s] >= 0) { continue; }
        std::vector<size_t> stack{ s };
        label[s] = components;
        while (!stack.empty())
        {
            const size_t c = stack.back();
            stack.pop_back();
            for (uint32_t d = 0; d < 6; ++d)
            {
                const uint32_t nb = topo.NeighbourAt(static_cast<uint32_t>(c), d);
                if (nb != Dia::Geometry2D::kNoCell && cells[nb].waterSource == WaterSource::Lake && label[nb] < 0) { label[nb] = components; stack.push_back(nb); }
            }
        }
        ++components;
    }
    ASSERT_EQ(world.basins.size(), static_cast<size_t>(components)) << "world '" << id << "'";
    std::vector<int> unionCells;
    int previousLowest = -1;
    for (const WorldBasin& b : world.basins)
    {
        ASSERT_FALSE(b.cells.empty());
        EXPECT_GT(b.cells.front(), previousLowest);
        previousLowest = b.cells.front();
        EXPECT_TRUE(std::is_sorted(b.cells.begin(), b.cells.end()));
        for (int c : b.cells) { unionCells.push_back(c); EXPECT_EQ(cells[c].elevation, b.spillHeight) << "world '" << id << "'"; }
        EXPECT_FALSE(std::binary_search(b.cells.begin(), b.cells.end(), b.spillCell)) << "world '" << id << "'";
    }
    std::sort(unionCells.begin(), unionCells.end());
    EXPECT_EQ(unionCells, expectedCells) << "world '" << id << "'";

    // v2 -> export -> import keeps the flag and the table, and re-export is byte-identical.
    std::string v3;
    JsonIssue issue;
    ASSERT_TRUE(ExportWorldText(world, CoW::WorldGeneration::Testing::TestImportContext(), v3, issue)) << issue.message;
    WorldStructure again;
    const auto r2 = ImportWorldText(v3, CoW::WorldGeneration::Testing::TestImportContext(), again);
    ASSERT_TRUE(r2.ok) << r2.error.field << ": " << r2.error.message;
    EXPECT_TRUE(again.basinsFromLakesOnly);
    EXPECT_EQ(again.basins, world.basins);
    std::string v3b;
    ASSERT_TRUE(ExportWorldText(again, CoW::WorldGeneration::Testing::TestImportContext(), v3b, issue));
    EXPECT_EQ(v3, v3b);
}

void CheckPrechecks(const Bake::Recipe& recipe, const char* id)
{
    Draoi::HexWorld::WorldStructure world;
    std::string text;
    ASSERT_TRUE(Import(id, world, text));
    Bake::WindInput wind;
    wind.prevailingRadians = TestWorldBaker::WindAngleFor(world, Draoi::HexWorld::Weather::WesterlyBand(), nullptr);
    const Bake::PrecheckReport report = Bake::RunPrechecks(recipe, world, Bake::Thresholds(), wind);
    EXPECT_GT(report.results.Size(), 0u) << "world '" << id << "' declares no prechecks";
    for (unsigned i = 0; i < report.results.Size(); ++i)
    {
        const Bake::PrecheckResult& p = report.results[i];
        EXPECT_TRUE(p.passed) << "world '" << id << "': precheck " << Bake::PrecheckName(p.id) << " failed, measured "
                              << p.measured << ", threshold " << p.threshold;
    }
    EXPECT_TRUE(report.allPassed) << "world '" << id << "': " << report.firstFailure.AsCStr();
}

void CheckProvenance(const Bake::Recipe& recipe, const char* id)
{
    Json::Value doc;
    ASSERT_TRUE(Parse(Slurp(Dia::Testing::RepoPath(BakedPath(id).c_str())), doc));
    const Json::Value& prov = doc["provenance"];
    EXPECT_EQ(prov["preset_id"].asString(), std::string(recipe.preset.AsCStr())) << "world '" << id << "'";
    EXPECT_EQ(prov["seed"].asUInt64(), recipe.seed) << "world '" << id << "'";
}
}

TEST(HexWorldTestWorldsBaked, EveryShippedWorldHashesToItsCatalogueTerrainHash) { ForEachShipped(&CheckHash); }
TEST(HexWorldTestWorldsBaked, EveryShippedWorldImportsAsA66By42World) { ForEachShipped(&CheckImport); }
TEST(HexWorldTestWorldsBaked, EveryShippedWorldImportsWithLakeOnlyBasins) { ForEachShipped(&CheckLakeOnlyBasins); }
TEST(HexWorldTestWorldsBaked, EveryShippedWorldPassesItsDeclaredPrechecks) { ForEachShipped(&CheckPrechecks); }
TEST(HexWorldTestWorldsBaked, EveryShippedWorldCarriesItsRecipePresetAndSeed) { ForEachShipped(&CheckProvenance); }

TEST(HexWorldTestWorldsBaked, TheShippedTableHoldsCoastRangeAndDryInterior)
{
    EXPECT_NE(FindTestWorldRecipe("coast_range"), nullptr);
    EXPECT_NE(FindTestWorldRecipe("dry_interior"), nullptr);
}

// AC 11: the library depends on no CoW header.
TEST(HexWorldTestWorldsBakedBoundary, SimRunnerSourcesIncludeNothingUnderCoW)
{
    const fs::path root = Dia::Testing::RepoPath("Draoi/HexWorld/DraoiHexWorldSimRunner");
    ASSERT_TRUE(fs::exists(root));
    unsigned scanned = 0;
    for (const auto& e : fs::recursive_directory_iterator(root))
    {
        const std::string ext = e.path().extension().string();
        if (!e.is_regular_file() || (ext != ".h" && ext != ".cpp" && ext != ".inl")) continue;
        ++scanned;
        std::istringstream lines(Slurp(e.path()));
        std::string line;
        unsigned n = 0;
        while (std::getline(lines, line))
        {
            ++n;
            const size_t hash = line.find("#include");
            if (hash == std::string::npos) continue;
            const size_t open = line.find_first_of("<\"", hash);
            if (open == std::string::npos) continue;
            const std::string path = line.substr(open + 1);
            const bool bad = path.rfind("World/", 0) == 0 || path.rfind("CoW", 0) == 0 || path.rfind("Cluiche", 0) == 0
                          || path.find("/CoW/") != std::string::npos;
            EXPECT_FALSE(bad) << e.path().generic_string() << ":" << n << " includes CoW: " << line;
        }
    }
    EXPECT_GT(scanned, 10u);
}

// AC 12: the prechecks read baked cell data only, never the generator layers (not rebuilt on import).
TEST(HexWorldTestWorldsBakedBoundary, PrecheckSourcesNeverNameGeneratorLayers)
{
    const fs::path root = Dia::Testing::RepoPath("Draoi/HexWorld/DraoiHexWorldSimRunner/Bake");
    ASSERT_TRUE(fs::exists(root));
    unsigned scanned = 0;
    for (const auto& e : fs::recursive_directory_iterator(root))
    {
        const std::string ext = e.path().extension().string();
        if (!e.is_regular_file() || (ext != ".h" && ext != ".cpp")) continue;
        ++scanned;
        const std::string text = Slurp(e.path());
        for (const char* layer : { "coastDistance", "waterDistance", "ridgeMask", "TerrainGenerator", "LayerStore" })
            EXPECT_EQ(text.find(layer), std::string::npos) << e.path().generic_string() << " names generator layer " << layer;
    }
    EXPECT_GT(scanned, 3u);
}
