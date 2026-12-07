// save-as row 19: the shared-world smoke over fakes. In a temp `source`: terrain.bake -> bundle.save_as (terrain-only bundle)
// -> load the saved bundle back through the BundleLoader reading via AssetLocator. Once with the module-level savers, once
// through the registered cow.world.* commands (plus set_default on a temp copy of cow.diagame).
// This is the C++ half of the "baking coast_range and dry_interior" follow-up; the real world generation is F6.
#include "pch.h"
#include <gtest/gtest.h>

#include <DraoiHexWorldAssetBundle/WorldContentHash.h>
#include <Modules/HexWorldAssetBundle/BakedWorlds.h>
#include <Modules/HexWorldAssetBundle/Pure/CatalogueFile.h>
#include <Modules/HexWorldAssetBundle/Testing/SaveCommandRig.h>
#include <Modules/HexWorldAssetBundle/WorldAssetKinds.h>

#include <filesystem>
#include <string>

namespace fs = std::filesystem;
using namespace CoW;
using namespace CoW::Testing;

namespace
{
bool Ok(const Json::Value& envelope) { return envelope["success"].asBool(); }

const char* kId = "smoke_world";

// The catalogue record with this id, or a null value.
Json::Value Record(const SaveRig& r, const std::string& recordId)
{
    Json::Value doc;
    Json::Reader reader;
    reader.parse(ReadAll(CataloguePathFor(r.source)), doc);
    for (const Json::Value& rec : doc["assets"])
        if (rec["id"].asString() == recordId) return rec;
    return Json::Value();
}

std::string BakedRecordId() { return MakeRecordId(BakedWorldKind().formatId, kId); }
std::string BundleRecordId() { return MakeRecordId(HexWorldAssetBundle::FindKindByName("world bundle")->formatId, kId); }

// Everything the two tests assert about the files and the catalogue after bake + save_as.
void ExpectSavedFilesAndCatalogue(const SaveRig& r)
{
    EXPECT_TRUE(fs::is_regular_file(r.Global("WorldGen/Baked/smoke_world.wld.json")));
    EXPECT_TRUE(fs::is_regular_file(r.Global("Worlds/smoke_world.cowworld")));

    const Json::Value baked = Record(r, BakedRecordId());
    ASSERT_FALSE(baked.isNull()) << BakedRecordId();
    EXPECT_TRUE(baked["validated"].isBool());
    EXPECT_TRUE(baked["validated"].asBool());
    EXPECT_FALSE(baked["terrain_hash"].asString().empty());
    EXPECT_EQ("game", baked["author"].asString());

    const Json::Value bundle = Record(r, BundleRecordId());
    ASSERT_FALSE(bundle.isNull()) << BundleRecordId();
    ASSERT_EQ(1u, bundle["references"].size());
    EXPECT_EQ("contains", bundle["references"][0]["type"].asString());
    EXPECT_EQ(BakedRecordId(), bundle["references"][0]["target"].asString());
}

// The loader applied exactly the terrain part; its content hash is the one the catalogue recorded.
void ExpectLoadedTerrainMatchesRecordedHash(SaveRig& r)
{
    ASSERT_EQ(1u, r.f.terrain.mApplied.size());
    EXPECT_TRUE(r.f.weather.mApplied.empty());
    EXPECT_TRUE(r.f.ecology.mApplied.empty());
    EXPECT_TRUE(r.f.hydro.mApplied.empty());
    EXPECT_TRUE(r.f.start.mApplied.empty());
    const std::string loadedHash = Draoi::HexWorld::AssetBundle::WorldContentHash(r.f.terrain.mApplied[0]);
    EXPECT_EQ(Record(r, BakedRecordId())["terrain_hash"].asString(), loadedHash);
}
}

TEST(TestSharedWorldBakeLoadRoundTrip, ModuleLevelBakeSaveAsThenLoadBack)
{
    SaveRig r("rt_module", true, true, true);

    const SafeSaveResult bake = r.terrainSaver->Bake(kId, false);
    ASSERT_TRUE(bake.ok) << bake.error;
    const SafeSaveResult save = r.bundleSaver->Save(kId, "Smoke World", false);
    ASSERT_TRUE(save.ok) << save.error;
    ExpectSavedFilesAndCatalogue(r);
    EXPECT_NE(std::string::npos, ReadAll(r.Global("Worlds/smoke_world.cowworld")).find("\"baked\": \"WorldGen/Baked/smoke_world.wld.json\""));

    std::string error;
    ASSERT_TRUE(r.loader->RequestLoad(kId, error)) << error;
    RunToEnd(*r.loader, r.f);
    ASSERT_EQ(BundleLoadState::Done, r.loader->State()) << r.loader->LastError();
    EXPECT_FALSE(r.loader->Partial());
    ExpectLoadedTerrainMatchesRecordedHash(r);
}

TEST(TestSharedWorldBakeLoadRoundTrip, CommandsBakeSaveAsSetDefaultThenLoadBack)
{
    SaveRig r("rt_commands", true, true, true);

    const Json::Value bake = r.RunArgs("cow.world.terrain.bake", { kId });
    ASSERT_TRUE(Ok(bake)) << bake["error"].asString();
    const Json::Value save = r.RunArgs("cow.world.bundle.save_as", { kId, "Smoke World" });
    ASSERT_TRUE(Ok(save)) << save["error"].asString();
    const Json::Value def = r.RunArgs("cow.world.bundle.set_default", { kId });
    ASSERT_TRUE(Ok(def)) << def["error"].asString();

    ExpectSavedFilesAndCatalogue(r);
    EXPECT_NE(std::string::npos, ReadAll(r.tmp.Path("cow.diagame")).find("\"default_world\": \"smoke_world\""));
    ASSERT_EQ(2u, r.events.saved.size());
    EXPECT_EQ("bake", r.events.saved[0].first);
    EXPECT_EQ(kId, r.events.saved[0].second);
    EXPECT_EQ("bundle", r.events.saved[1].first);
    EXPECT_EQ(kId, r.events.saved[1].second);
    EXPECT_TRUE(r.terrain.IsBaked());
    EXPECT_EQ(kId, r.terrain.BakedId());

    r.LoadFixtureBundle(kId);
    ExpectLoadedTerrainMatchesRecordedHash(r);
    EXPECT_EQ(Record(r, BakedRecordId())["terrain_hash"].asString(), r.terrain.ContentHash());
    EXPECT_EQ(kId, r.terrain.BakedId());
}
