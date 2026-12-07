#include "pch.h"
#include <gtest/gtest.h>
#include <Modules/HexWorldAssetBundle/BakedWorlds.h>
#include <Modules/HexWorldAssetBundle/Testing/WorldCommandRig.h>

using namespace CoW;
using namespace CoW::Testing;

namespace {
    bool Ok(const Json::Value& r) { return r["success"].asBool(); }

    void AddBaked(WorldCommandRig& r, const char* id, const char* extra = "")
    {
        r.f.files.Add(std::string("WorldGen/Baked/") + id + ".baked.json", std::string("{\"cells\":[1,2,3]") + extra + "}");
    }
}

TEST(TerrainCommands, ListParsesOriginAndSizeFromHeaders)
{
    WorldCommandRig r;
    AddBaked(r, "zeta", ",\"origin\":\"imported\",\"size\":\"Large\"");
    AddBaked(r, "alpha", ",\"origin\":\"generated\",\"size\":64");
    AddBaked(r, "bare");
    r.f.files.Add("WorldGen/Baked/junk.baked.json", "not json");
    const Json::Value res = r.Run("cow.world.terrain.list");
    ASSERT_TRUE(Ok(res)) << res.toStyledString();
    const Json::Value& w = res["data"]["worlds"];
    ASSERT_EQ(3u, w.size());
    EXPECT_EQ("alpha", w[0]["id"].asString());
    EXPECT_EQ("generated", w[0]["origin"].asString());
    EXPECT_EQ("64", w[0]["size"].asString());
    EXPECT_EQ("bare", w[1]["id"].asString());
    EXPECT_EQ("unknown", w[1]["origin"].asString());
    EXPECT_EQ("unknown", w[1]["size"].asString());
    EXPECT_EQ("zeta", w[2]["id"].asString());
    EXPECT_EQ("Large", w[2]["size"].asString());
    EXPECT_EQ(1, r.f.CountLogs(BundleLogLevel::Warning));   // junk skipped with a Warning
}

TEST(TerrainCommands, ListEmptyWhenNoBakedWorlds)
{
    WorldCommandRig r;
    const Json::Value res = r.Run("cow.world.terrain.list");
    ASSERT_TRUE(Ok(res));
    EXPECT_EQ(0u, res["data"]["worlds"].size());
}

TEST(BakedWorlds, ReadFindsByStemAndRejectsBadIds)
{
    WorldCommandRig r;
    AddBaked(r, "alpha", ",\"origin\":\"generated\"");
    BakedWorldInfo info; Json::Value doc; std::string err;
    EXPECT_TRUE(ReadBakedWorld(r.f.files, "WorldGen/Baked", "alpha", info, doc, err)) << err;
    EXPECT_EQ("generated", info.origin);
    EXPECT_EQ(3u, doc["cells"].size());
    EXPECT_FALSE(ReadBakedWorld(r.f.files, "WorldGen/Baked", "beta", info, doc, err));
    EXPECT_EQ("unknown baked world 'beta'", err);
    EXPECT_FALSE(ReadBakedWorld(r.f.files, "WorldGen/Baked", "../x", info, doc, err));
    EXPECT_EQ("invalid baked world id '../x'", err);
}

TEST(TerrainCommands, LoadRunsTerrainAndReadyWithCurrentParameters)
{
    WorldCommandRig r;
    AddBaked(r, "alpha");
    r.f.weather.SetCapture(Json::Value(1));
    const Json::Value res = r.RunArgs("cow.world.terrain.load", { "alpha" });
    ASSERT_TRUE(Ok(res)) << res.toStyledString();
    EXPECT_EQ("alpha", res["data"]["id"].asString());
    r.Finish();
    EXPECT_EQ(BundleLoadState::Done, r.loader->State());
    // terrain applied once; no parameter participant or start state applied
    EXPECT_EQ(1u, r.f.terrain.mApplied.size());
    EXPECT_EQ(3u, r.f.terrain.mApplied[0]["cells"].size());
    EXPECT_EQ(0u, r.f.weather.mApplied.size());
    EXPECT_EQ(0u, r.f.ecology.mApplied.size());
    EXPECT_EQ(0u, r.f.hydro.mApplied.size());
    EXPECT_EQ(0u, r.f.start.mApplied.size());
    EXPECT_GE(r.f.Count("w:IsReady"), 1u);        // ready step checks the parameter participants
    const Json::Value d = r.Run("cow.world.status")["data"];
    EXPECT_EQ("custom", d["bundle"].asString());
    EXPECT_EQ("WorldGen/Baked/alpha.baked.json", d["terrain"]["source"].asString());
    EXPECT_EQ("idle", d["loadState"].asString());
}

TEST(TerrainCommands, LoadFailureRestoresNothingAndReportsFailed)
{
    WorldCommandRig r;
    AddBaked(r, "alpha");
    r.f.terrain.RefuseApply("bad terrain");
    ASSERT_TRUE(Ok(r.RunArgs("cow.world.terrain.load", { "alpha" })));
    r.Finish();
    const Json::Value d = r.Run("cow.world.status")["data"];
    EXPECT_EQ("failed", d["loadState"].asString());
    EXPECT_NE(std::string::npos, d["lastError"].asString().find("bad terrain"));
}

TEST(TerrainCommands, LoadRefusals)
{
    WorldCommandRig r;
    AddBaked(r, "alpha");
    EXPECT_EQ("baked world id is required", r.Run("cow.world.terrain.load")["error"].asString());
    EXPECT_EQ("unknown baked world 'beta'", r.RunArgs("cow.world.terrain.load", { "beta" })["error"].asString());
    r.RunArgs("cow.world.bundle.load", { "isle" });
    EXPECT_EQ("a bundle is loading", r.RunArgs("cow.world.terrain.load", { "alpha" })["error"].asString());
}

TEST(TerrainCommands, LoadClearsStartStateWhoseHashDiffersWithWarning)
{
    WorldCommandRig r;
    AddBaked(r, "alpha", ",\"origin\":\"x\"");   // hash differs from the s1 start state's recorded hash
    ASSERT_TRUE(Ok(r.RunArgs("cow.world.startstate.load", { "s1" })));
    const int before = r.f.CountLogs(BundleLogLevel::Warning);
    const Json::Value res = r.RunArgs("cow.world.terrain.load", { "alpha" });
    ASSERT_TRUE(Ok(res));
    EXPECT_TRUE(res["data"]["startStateCleared"].asBool());
    EXPECT_EQ("", r.startState->CurrentStartState());
    EXPECT_EQ(before + 1, r.f.CountLogs(BundleLogLevel::Warning));
}

TEST(TerrainCommands, LoadKeepsStartStateWhoseHashMatches)
{
    WorldCommandRig r;
    r.f.files.Add("WorldGen/Baked/same.baked.json", BundleLoaderFixture::kBakedTerrain);   // same content as s1's hash
    ASSERT_TRUE(Ok(r.RunArgs("cow.world.startstate.load", { "s1" })));
    const Json::Value res = r.RunArgs("cow.world.terrain.load", { "same" });
    ASSERT_TRUE(Ok(res));
    EXPECT_FALSE(res["data"]["startStateCleared"].asBool());
    EXPECT_EQ("s1", r.startState->CurrentStartState());
}

TEST(TerrainCommands, LoaderTerrainOnlyRefusedWhileLoadingAndUnknownId)
{
    WorldCommandRig r;
    AddBaked(r, "alpha");
    std::string err;
    EXPECT_FALSE(r.loader->RequestTerrainOnlyLoad("beta", err));
    EXPECT_EQ("unknown baked world 'beta'", err);
    EXPECT_EQ(BundleLoadState::Idle, r.loader->State());
    ASSERT_TRUE(r.loader->RequestLoad("isle", err));
    EXPECT_FALSE(r.loader->RequestTerrainOnlyLoad("alpha", err));
    EXPECT_EQ("a bundle is loading", err);
}

TEST(TerrainCommands, LoaderTerrainOnlyThenBundleLoadResetsMode)
{
    WorldCommandRig r;
    AddBaked(r, "alpha");
    std::string err;
    ASSERT_TRUE(r.loader->RequestTerrainOnlyLoad("alpha", err)) << err;
    r.Finish();
    EXPECT_EQ("", r.loader->LoadedBundleId());
    ASSERT_TRUE(r.loader->RequestLoad("isle", err));
    r.Finish();
    EXPECT_EQ("isle", r.loader->LoadedBundleId());
    EXPECT_FALSE(r.loader->TerrainOnly());
    EXPECT_EQ(1u, r.f.weather.mApplied.size());
}
