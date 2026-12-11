// HexWorldTestWorlds: TestWorldBaker on a fake ITerrainBaker and a temp `source` tree seeded with the REAL catalogue and the
// shipped recipe bundles (so the committed game-owned `json.world_bundle_*` records are the ones the bake meets).
#include <gtest/gtest.h>

#include <World/AssetBundle/Pure/CatalogueFile.h>
#include <World/AssetBundle/TestWorldBaker.h>
#include <World/AssetBundle/TestWorldRecipes.h>
#include <World/AssetBundle/Testing/TestWorldBakeRig.h>

#include <DraoiHexWorldAssetBundle/WorldContentHash.h>

#include <filesystem>
#include <string>

using namespace CoW;
using namespace CoW::Testing::TestWorldRig;
namespace Bake = Draoi::HexWorld::SimRunner::Bake;
namespace fs = std::filesystem;

namespace
{
struct Rig
{
    SourceTree tree;
    CountingTerrainBaker terrainBaker;
    TestWorldBaker baker;
    Draoi::HexWorld::WorldStructure good = MakeBakeableWorld();

    explicit Rig(const char* name) : tree(name), baker(terrainBaker, tree.Source()) {}

    AcceptedWorld Coast() const { return AcceptedFor(good, "highlands", 7); }

    CatalogueFile Catalogue() const
    {
        CatalogueFile c;
        c.Parse(ReadFile(tree.Catalogue()));
        return c;
    }
    const CatalogueValue* Record(const CatalogueFile& c, const std::string& id) const
    {
        for (const CatalogueValue& r : c.Root().members.at("assets").items)
        {
            auto it = r.members.find("id");
            if (it != r.members.end() && it->second.text == id) return &r;
        }
        return nullptr;
    }
    int CountBySource(const CatalogueFile& c, const std::string& path) const
    {
        int n = 0;
        for (const CatalogueValue& r : c.Root().members.at("assets").items)
        {
            auto it = r.members.find("source_path");
            if (it != r.members.end() && it->second.text == path) ++n;
        }
        return n;
    }
};

bool Has(const std::string& text, const char* needle) { return text.find(needle) != std::string::npos; }
}

TEST(HexWorldTestWorldsBaker, SuccessWritesBothFilesAndReturnsHashesAndResults)
{
    Rig r("tw_success");
    const TestWorldBakeResult res = r.baker.Bake("coast_range", r.Coast(), true);
    ASSERT_TRUE(res.ok) << res.error;
    EXPECT_TRUE(res.bakedWritten);
    EXPECT_TRUE(res.bundleWritten);
    EXPECT_TRUE(fs::exists(r.tree.Baked("coast_range")));
    EXPECT_TRUE(res.prechecksRan);
    EXPECT_TRUE(res.report.allPassed) << res.report.firstFailure.AsCStr();
    EXPECT_EQ(res.report.results.Size(), 4u);
    EXPECT_TRUE(res.oldHash.empty()) << "no baked record existed before";
    EXPECT_EQ(res.newHash.size(), 16u);

    Json::Value doc;
    Json::Reader reader;
    ASSERT_TRUE(reader.parse(ReadFile(r.tree.Baked("coast_range")), doc));
    EXPECT_EQ(res.newHash, Draoi::HexWorld::AssetBundle::WorldContentHash(doc));
    EXPECT_EQ(r.terrainBaker.calls, 1);
}

TEST(HexWorldTestWorldsBaker, CowworldIsTerrainOnlyAndPointsAtTheBakedWorld)
{
    Rig r("tw_cowworld");
    ASSERT_TRUE(r.baker.Bake("coast_range", r.Coast(), true).ok);
    Json::Value doc;
    Json::Reader reader;
    ASSERT_TRUE(reader.parse(ReadFile(r.tree.Bundle("coast_range")), doc));
    EXPECT_EQ(doc["format"].asString(), "cow.world_bundle");
    EXPECT_EQ(doc["displayName"].asString(), "Coast Range");
    ASSERT_TRUE(doc["terrain"].isObject());
    EXPECT_EQ(doc["terrain"]["baked"].asString(), "WorldGen/Baked/coast_range.wld.json");
    EXPECT_FALSE(doc["terrain"].isMember("preset"));
    EXPECT_FALSE(doc.isMember("weather"));
    EXPECT_FALSE(doc.isMember("ecology"));
    EXPECT_FALSE(doc.isMember("hydro"));
    EXPECT_FALSE(doc.isMember("startState"));
}

TEST(HexWorldTestWorldsBaker, HashIsRecordedOnTheBakedWorldCatalogueRecord)
{
    Rig r("tw_hash");
    const TestWorldBakeResult res = r.baker.Bake("coast_range", r.Coast(), true);
    ASSERT_TRUE(res.ok) << res.error;
    const CatalogueFile cat = r.Catalogue();
    const CatalogueValue* rec = r.Record(cat, "cow.world_coast_range");
    ASSERT_NE(rec, nullptr);
    EXPECT_EQ(rec->members.at("terrain_hash").text, res.newHash);
    EXPECT_EQ(rec->members.at("author").text, "game");
}

// The shipped bundle record is `json.world_bundle_coast_range` (game-owned): the bake updates it in place and adds no twin.
TEST(HexWorldTestWorldsBaker, UpdatesTheExistingGameOwnedBundleRecordInPlaceWithoutADuplicate)
{
    Rig r("tw_record");
    const std::string source = "Global/Worlds/coast_range.cowworld";
    ASSERT_EQ(r.CountBySource(r.Catalogue(), source), 1) << "fixture: the shipped catalogue has one record for the bundle file";
    ASSERT_TRUE(r.baker.Bake("coast_range", r.Coast(), true).ok);
    const CatalogueFile cat = r.Catalogue();
    EXPECT_EQ(r.CountBySource(cat, source), 1);
    EXPECT_EQ(r.Record(cat, "cow.world_bundle_coast_range"), nullptr);
    const CatalogueValue* rec = r.Record(cat, "json.world_bundle_coast_range");
    ASSERT_NE(rec, nullptr);
    EXPECT_EQ(rec->members.at("author").text, "game");
    ASSERT_EQ(rec->members.at("references").items.size(), 1u);
    EXPECT_EQ(rec->members.at("references").items[0].members.at("target").text, "cow.world_coast_range");
}

TEST(HexWorldTestWorldsBaker, SecondBakeReportsTheOldHashAndOverwritesWhenAsked)
{
    Rig r("tw_rebake");
    const TestWorldBakeResult first = r.baker.Bake("coast_range", r.Coast(), true);
    ASSERT_TRUE(first.ok) << first.error;
    r.terrainBaker.text = "{\"format\":\"cow.world\",\"version\":1,\"cells\":[9,9,9,9]}";
    const TestWorldBakeResult second = r.baker.Bake("coast_range", r.Coast(), true);
    ASSERT_TRUE(second.ok) << second.error;
    EXPECT_EQ(second.oldHash, first.newHash);
    EXPECT_NE(second.newHash, first.newHash);
}

TEST(HexWorldTestWorldsBaker, OverwriteFalseRefusesAnExistingBakedFileAndLeavesItUntouched)
{
    Rig r("tw_noover");
    ASSERT_TRUE(r.baker.Bake("coast_range", r.Coast(), true).ok);
    const std::string bakedBefore = ReadFile(r.tree.Baked("coast_range"));
    const std::string bundleBefore = ReadFile(r.tree.Bundle("coast_range"));
    const std::string catalogueBefore = ReadFile(r.tree.Catalogue());
    r.terrainBaker.text = "{\"format\":\"cow.world\",\"version\":1,\"cells\":[7]}";
    const int callsBefore = r.terrainBaker.calls;

    const TestWorldBakeResult res = r.baker.Bake("coast_range", r.Coast(), false);
    EXPECT_FALSE(res.ok);
    EXPECT_EQ(res.field, "overwrite");
    EXPECT_TRUE(Has(res.error, "overwrite")) << res.error;
    EXPECT_FALSE(res.bakedWritten);
    EXPECT_EQ(r.terrainBaker.calls, callsBefore);
    EXPECT_EQ(ReadFile(r.tree.Baked("coast_range")), bakedBefore);
    EXPECT_EQ(ReadFile(r.tree.Bundle("coast_range")), bundleBefore);
    EXPECT_EQ(ReadFile(r.tree.Catalogue()), catalogueBefore);
}

// The committed recipe bundle exists before the first bake: a first bake without overwrite must refuse it and write
// nothing, not leave a baked world next to a bundle that still points at the recipe.
TEST(HexWorldTestWorldsBaker, FirstBakeWithoutOverwriteIsRefusedBecauseTheBundleFileExistsAndNothingIsWritten)
{
    Rig r("tw_first_noover");
    const std::string bundleBefore = ReadFile(r.tree.Bundle("coast_range"));
    const std::string catalogueBefore = ReadFile(r.tree.Catalogue());
    const TestWorldBakeResult res = r.baker.Bake("coast_range", r.Coast(), false);
    EXPECT_FALSE(res.ok);
    EXPECT_EQ(res.field, "overwrite");
    EXPECT_FALSE(fs::exists(r.tree.Baked("coast_range")));
    EXPECT_EQ(ReadFile(r.tree.Bundle("coast_range")), bundleBefore);
    EXPECT_EQ(ReadFile(r.tree.Catalogue()), catalogueBefore);
    EXPECT_EQ(r.terrainBaker.calls, 0);
}

TEST(HexWorldTestWorldsBaker, MismatchedPresetSeedOrSizeIsRefusedNamingBothAndTheLoadSequence)
{
    Rig r("tw_mismatch");
    const std::string bundleBefore = ReadFile(r.tree.Bundle("coast_range"));

    struct Case { const char* preset; uint64_t seed; uint32_t size; };
    for (const Case& c : { Case{ "continental", 7, 0 }, Case{ "highlands", 8, 0 }, Case{ "highlands", 7, 1 }, Case{ "", 7, 0 } })
    {
        const TestWorldBakeResult res = r.baker.Bake("coast_range", AcceptedFor(r.good, c.preset, c.seed, c.size), true);
        EXPECT_FALSE(res.ok);
        EXPECT_EQ(res.field, "world");
        EXPECT_TRUE(Has(res.error, "highlands")) << res.error;                 // what the recipe needs
        EXPECT_TRUE(Has(res.error, "seed 7")) << res.error;
        EXPECT_TRUE(Has(res.error, "accepted world is")) << res.error;         // what is loaded
        EXPECT_TRUE(Has(res.error, "cow.worldgen.preset.load")) << res.error;  // the command sequence
        EXPECT_TRUE(Has(res.error, "cow.worldgen.set_size")) << res.error;
        EXPECT_TRUE(Has(res.error, "cow.worldgen.regenerate")) << res.error;
        EXPECT_FALSE(res.prechecksRan);
    }
    EXPECT_EQ(r.terrainBaker.calls, 0);
    EXPECT_FALSE(fs::exists(r.tree.Baked("coast_range")));
    EXPECT_EQ(ReadFile(r.tree.Bundle("coast_range")), bundleBefore);
}

TEST(HexWorldTestWorldsBaker, MismatchNamesTheLoadedWorldNotJustTheRecipe)
{
    Rig r("tw_mismatch_names");
    const TestWorldBakeResult res = r.baker.Bake("coast_range", AcceptedFor(r.good, "continental", 11, 1), true);
    ASSERT_FALSE(res.ok);
    EXPECT_TRUE(Has(res.error, "preset 'continental'")) << res.error;
    EXPECT_TRUE(Has(res.error, "seed 11")) << res.error;
    EXPECT_TRUE(Has(res.error, "size Standard")) << res.error;
    EXPECT_TRUE(Has(res.error, "preset 'highlands'")) << res.error;
    EXPECT_TRUE(Has(res.error, "seed 7")) << res.error;
}

TEST(HexWorldTestWorldsBaker, FailingPrecheckRefusesWithMeasuredAndMarginAndTouchesNoFile)
{
    Rig r("tw_precheck_fail");
    const Draoi::HexWorld::WorldStructure noOcean = MakeBakeableWorld(0.30f, false, true);
    // Existing files that must survive: a baked file from an earlier bake and the bundle.
    ASSERT_TRUE(r.baker.Bake("coast_range", r.Coast(), true).ok);
    const std::string bakedBefore = ReadFile(r.tree.Baked("coast_range"));
    const std::string bundleBefore = ReadFile(r.tree.Bundle("coast_range"));
    const std::string catalogueBefore = ReadFile(r.tree.Catalogue());
    const int callsBefore = r.terrainBaker.calls;

    const TestWorldBakeResult res = r.baker.Bake("coast_range", AcceptedFor(noOcean, "highlands", 7), true);
    EXPECT_FALSE(res.ok);
    EXPECT_EQ(res.field, "prechecks");
    EXPECT_TRUE(res.prechecksRan);
    EXPECT_FALSE(res.report.allPassed);
    EXPECT_TRUE(Has(res.error, "ocean_present")) << res.error;
    EXPECT_TRUE(Has(res.error, "measured")) << res.error;
    EXPECT_TRUE(Has(res.error, "margin")) << res.error;
    EXPECT_EQ(res.report.results.Size(), 4u) << "every declared precheck is reported, not just the first failure";
    EXPECT_FALSE(res.bakedWritten);
    EXPECT_FALSE(res.bundleWritten);
    EXPECT_EQ(r.terrainBaker.calls, callsBefore);
    EXPECT_EQ(ReadFile(r.tree.Baked("coast_range")), bakedBefore);
    EXPECT_EQ(ReadFile(r.tree.Bundle("coast_range")), bundleBefore);
    EXPECT_EQ(ReadFile(r.tree.Catalogue()), catalogueBefore);
}

TEST(HexWorldTestWorldsBaker, FailingPrecheckOnAFreshTreeCreatesNoFileAtAll)
{
    Rig r("tw_precheck_fresh");
    const Draoi::HexWorld::WorldStructure noRidge = MakeBakeableWorld(0.30f, true, false);
    const TestWorldBakeResult res = r.baker.Bake("coast_range", AcceptedFor(noRidge, "highlands", 7), true);
    EXPECT_FALSE(res.ok);
    EXPECT_TRUE(Has(res.error, "ridge_crosses_wind")) << res.error;
    EXPECT_FALSE(fs::exists(r.tree.Baked("coast_range")));
    EXPECT_FALSE(fs::exists(fs::path(r.tree.Baked("coast_range")).parent_path())) << "not even the folder";
    EXPECT_EQ(r.terrainBaker.calls, 0);
}

TEST(HexWorldTestWorldsBaker, UnknownIdNamesTheFieldAndTheValidIds)
{
    Rig r("tw_unknown");
    const TestWorldBakeResult res = r.baker.Bake("moon", r.Coast(), true);
    EXPECT_FALSE(res.ok);
    EXPECT_EQ(res.field, "id");
    EXPECT_TRUE(Has(res.error, "moon")) << res.error;
    EXPECT_TRUE(Has(res.error, "coast_range")) << res.error;
    EXPECT_TRUE(Has(res.error, "dry_interior")) << res.error;
}

TEST(HexWorldTestWorldsBaker, NoAcceptedWorldIsRefusedWithTheLoadSequence)
{
    Rig r("tw_noworld");
    AcceptedWorld none;
    EXPECT_FALSE(r.baker.Bake("coast_range", none, true).ok);
    r.terrainBaker.accepted = false;
    const TestWorldBakeResult res = r.baker.Bake("coast_range", r.Coast(), true);
    EXPECT_FALSE(res.ok);
    EXPECT_EQ(res.field, "world");
    EXPECT_TRUE(Has(res.error, "cow.worldgen.preset.load")) << res.error;
    EXPECT_EQ(r.terrainBaker.calls, 0);
}

TEST(HexWorldTestWorldsBaker, MissingSourceAliasRefusesEverything)
{
    CountingTerrainBaker tb;
    TestWorldBaker baker(tb, std::string());
    const Draoi::HexWorld::WorldStructure world = MakeBakeableWorld();
    const TestWorldBakeResult res = baker.Bake("coast_range", AcceptedFor(world, "highlands", 7), true);
    EXPECT_FALSE(res.ok);
    EXPECT_EQ(res.field, "source");
    EXPECT_EQ(tb.calls, 0);
}

TEST(HexWorldTestWorldsBaker, DryInteriorBakesWithItsOwnDeclaredPrecheckOnly)
{
    Rig r("tw_dry");
    const TestWorldBakeResult res = r.baker.Bake("dry_interior", AcceptedFor(r.good, "continental", 11), true);
    ASSERT_TRUE(res.ok) << res.error;
    EXPECT_EQ(res.report.results.Size(), 1u);
    EXPECT_TRUE(fs::exists(r.tree.Baked("dry_interior")));
    EXPECT_FALSE(fs::exists(r.tree.Baked("coast_range")));
    const CatalogueFile cat = r.Catalogue();
    ASSERT_NE(r.Record(cat, "json.world_bundle_dry_interior"), nullptr);
    ASSERT_NE(r.Record(cat, "cow.world_dry_interior"), nullptr);
}

TEST(HexWorldTestWorldsBaker, ListReportsBakedStateAndHashFromTheCatalogue)
{
    Rig r("tw_list");
    std::vector<TestWorldListRow> rows = r.baker.List();
    ASSERT_EQ(rows.size(), 2u);
    EXPECT_EQ(rows[0].id, "coast_range");
    EXPECT_EQ(rows[0].prechecks.size(), 4u);
    EXPECT_EQ(rows[0].prechecks[0], "ocean_present");
    EXPECT_FALSE(rows[0].baked);
    EXPECT_TRUE(rows[0].terrainHash.empty());
    EXPECT_EQ(rows[1].id, "dry_interior");
    EXPECT_EQ(rows[1].prechecks.size(), 1u);

    const TestWorldBakeResult res = r.baker.Bake("coast_range", r.Coast(), true);
    ASSERT_TRUE(res.ok) << res.error;
    rows = r.baker.List();
    EXPECT_TRUE(rows[0].baked);
    EXPECT_EQ(rows[0].terrainHash, res.newHash);
    EXPECT_FALSE(rows[1].baked);
}

// ---- wind ---------------------------------------------------------------------------------------------------------------

TEST(HexWorldTestWorldsBaker, WindIsTheWesterlyBandDirectionAtTheMiddleRowMeanLatitude)
{
    Draoi::HexWorld::WorldStructure w = MakeBakeableWorld(0.10f);                 // trade-wind latitude everywhere...
    for (int x = 0; x < 30; ++x) w.At(x, 10).latitude = 0.45f;                   // ...except the middle row
    double lat = 0.0;
    const float angle = TestWorldBaker::WindAngleFor(w, Draoi::HexWorld::Weather::WesterlyBand{}, &lat);
    EXPECT_NEAR(lat, 0.45, 1e-6);
    EXPECT_NEAR(angle, 3.14159265f, 1e-5f);   // inside [westerlyStart, westerlyEnd): west
}

TEST(HexWorldTestWorldsBaker, ExactEastAndWestAreReportedAsTiesOtherAnglesAreNot)
{
    EXPECT_TRUE(TestWorldBaker::IsEastWestTie(0.0f));
    EXPECT_TRUE(TestWorldBaker::IsEastWestTie(3.14159265f));
    EXPECT_TRUE(TestWorldBaker::IsEastWestTie(6.28318531f));
    EXPECT_TRUE(TestWorldBaker::IsEastWestTie(-3.14159265f));
    EXPECT_FALSE(TestWorldBaker::IsEastWestTie(1.5707963f));
    EXPECT_FALSE(TestWorldBaker::IsEastWestTie(0.5f));
}

TEST(HexWorldTestWorldsBaker, ResultCarriesTheWindAngleUsedAndSaysSoWhenItIsAnEastWestTie)
{
    Rig r("tw_wind");
    const TestWorldBakeResult north = r.baker.Bake("dry_interior", AcceptedFor(r.good, "continental", 11), true);
    ASSERT_TRUE(north.ok) << north.error;
    EXPECT_NEAR(north.windRadians, 1.5707963f, 1e-4f);
    EXPECT_FALSE(north.windIsEastWestTie);
    EXPECT_FALSE(Has(north.windText, "east/west"));

    const Draoi::HexWorld::WorldStructure west = MakeBakeableWorld(0.45f);
    const TestWorldBakeResult res = r.baker.Bake("dry_interior", AcceptedFor(west, "continental", 11), true);
    ASSERT_TRUE(res.ok) << res.error;   // interior_far_from_water ignores the wind
    EXPECT_TRUE(res.windIsEastWestTie);
    EXPECT_TRUE(Has(res.windText, "exact east/west")) << res.windText;
    EXPECT_TRUE(Has(res.windText, "zigzag")) << res.windText;
}
