#include "pch.h"
#include <gtest/gtest.h>
#include <Modules/HexWorldAssetBundle/Testing/WorldCommandRig.h>

using namespace CoW;
using namespace CoW::Testing;

namespace {
    bool Ok(const Json::Value& r) { return r["success"].asBool(); }
}

TEST(WorldPackCommands, PackListPerKind)
{
    WorldCommandRig r;
    r.f.files.Add("Global/Weather/Packs/harsh.weather.json", BundleLoaderFixture::Pack("pack.w", ",\"displayName\":\"Harsh\""));
    r.f.files.Add("Global/Ecology/Packs/lush.ecology.json", BundleLoaderFixture::Pack("pack.e"));
    r.f.files.Add("Global/Hydrology/Packs/wet.hydro.json", BundleLoaderFixture::Pack("pack.h"));
    const Json::Value w = r.RunArgs("cow.world.pack.list", { "weather" });
    ASSERT_TRUE(Ok(w)) << w.toStyledString();
    EXPECT_EQ("weather", w["data"]["kind"].asString());
    ASSERT_EQ(1u, w["data"]["packs"].size());
    EXPECT_EQ("harsh", w["data"]["packs"][0]["id"].asString());
    EXPECT_EQ("Harsh", w["data"]["packs"][0]["displayName"].asString());
    EXPECT_FALSE(w["data"]["packs"][0]["stale"].asBool());
    EXPECT_EQ("lush", r.RunNamed("cow.world.pack.list", { { "kind", "ecology" } })["data"]["packs"][0]["id"].asString());
    EXPECT_EQ("wet", r.RunArgs("cow.world.pack.list", { "hydro" })["data"]["packs"][0]["id"].asString());
}

TEST(WorldPackCommands, UnknownOrMissingKindRefused)
{
    WorldCommandRig r;
    for (const char* cmd : { "cow.world.pack.list", "cow.world.pack.clear" })
    {
        Json::Value res = r.RunArgs(cmd, { "wind" });
        EXPECT_FALSE(Ok(res)) << cmd;
        EXPECT_EQ("unknown pack kind 'wind': expected weather, ecology or hydro", res["error"].asString()) << cmd;
        res = r.Run(cmd);
        EXPECT_FALSE(Ok(res)) << cmd;
        EXPECT_EQ("pack kind is required: weather, ecology or hydro", res["error"].asString()) << cmd;
    }
    EXPECT_FALSE(Ok(r.RunArgs("cow.world.pack.load", { "wind", "x" })));
    EXPECT_EQ(0u, r.f.Applies());
}

TEST(WorldPackCommands, PackLoadAppliesLiveAndStatusBecomesCustom)
{
    WorldCommandRig r;
    r.f.files.Add("Global/Weather/Packs/harsh.weather.json", BundleLoaderFixture::Pack("pack.w", ",\"gale\":9"));
    const Json::Value res = r.RunArgs("cow.world.pack.load", { "weather", "harsh" });
    ASSERT_TRUE(Ok(res)) << res.toStyledString();
    EXPECT_EQ("weather", res["data"]["kind"].asString());
    EXPECT_EQ("harsh", res["data"]["id"].asString());
    ASSERT_EQ(1u, r.f.weather.mApplied.size());
    const Json::Value d = r.Run("cow.world.status")["data"];
    EXPECT_EQ("custom", d["bundle"].asString());
    EXPECT_EQ("harsh", d["weather"]["pack"].asString());
}

TEST(WorldPackCommands, PackLoadNamedParamsAndRefusals)
{
    WorldCommandRig r;
    r.f.files.Add("Global/Weather/Packs/harsh.weather.json", BundleLoaderFixture::Pack("pack.w"));
    EXPECT_TRUE(Ok(r.RunNamed("cow.world.pack.load", { { "kind", "weather" }, { "id", "harsh" } })));
    EXPECT_EQ("pack id is required", r.RunArgs("cow.world.pack.load", { "weather" })["error"].asString());
    const Json::Value missing = r.RunArgs("cow.world.pack.load", { "weather", "nope" });
    EXPECT_FALSE(Ok(missing));
    EXPECT_EQ("cannot read pack 'Global/Weather/Packs/nope.weather.json'", missing["error"].asString());
}

TEST(WorldPackCommands, PackLoadRefusedWhileBundleLoading)
{
    WorldCommandRig r;
    r.f.files.Add("Global/Weather/Packs/harsh.weather.json", BundleLoaderFixture::Pack("pack.w"));
    ASSERT_TRUE(Ok(r.RunArgs("cow.world.bundle.load", { "isle" })));
    const Json::Value res = r.RunArgs("cow.world.pack.load", { "weather", "harsh" });
    EXPECT_FALSE(Ok(res));
    EXPECT_EQ("a bundle is loading", res["error"].asString());
    EXPECT_EQ(0u, r.f.weather.mApplied.size());
}

TEST(WorldPackCommands, PackClearAppliesDefaultsAndForgetsPack)
{
    WorldCommandRig r;
    r.f.files.Add("Global/Ecology/Packs/lush.ecology.json", BundleLoaderFixture::Pack("pack.e"));
    ASSERT_TRUE(Ok(r.RunArgs("cow.world.pack.load", { "ecology", "lush" })));
    const Json::Value res = r.RunArgs("cow.world.pack.clear", { "ecology" });
    ASSERT_TRUE(Ok(res)) << res.toStyledString();
    EXPECT_EQ("ecology", res["data"]["kind"].asString());
    EXPECT_EQ("", r.Run("cow.world.status")["data"]["ecology"]["pack"].asString());
    EXPECT_EQ(2u, r.f.ecology.mApplied.size());
}

TEST(WorldPackCommands, PackLoadAfterBundleReportsCustomUntilNextBundleLoad)
{
    WorldCommandRig r;
    r.f.files.Add("Global/Weather/Packs/harsh.weather.json", BundleLoaderFixture::Pack("pack.w"));
    r.RunArgs("cow.world.bundle.load", { "isle" });
    r.Finish();
    EXPECT_EQ("isle", r.Run("cow.world.status")["data"]["bundle"].asString());
    r.RunArgs("cow.world.pack.load", { "weather", "harsh" });
    EXPECT_EQ("custom", r.Run("cow.world.status")["data"]["bundle"].asString());
    r.RunArgs("cow.world.bundle.load", { "isle" });
    r.Finish();
    EXPECT_EQ("isle", r.Run("cow.world.status")["data"]["bundle"].asString());
}

TEST(WorldPackCommands, StartStateLoadAndClear)
{
    WorldCommandRig r;
    const Json::Value res = r.RunArgs("cow.world.startstate.load", { "s1" });
    ASSERT_TRUE(Ok(res)) << res.toStyledString();
    EXPECT_EQ("s1", res["data"]["id"].asString());
    EXPECT_EQ("s1", r.Run("cow.world.status")["data"]["startState"]["id"].asString());
    EXPECT_EQ("custom", r.Run("cow.world.status")["data"]["bundle"].asString());

    const Json::Value cleared = r.Run("cow.world.startstate.clear");
    ASSERT_TRUE(Ok(cleared));
    EXPECT_EQ("", r.Run("cow.world.status")["data"]["startState"]["id"].asString());
    EXPECT_EQ(1u, r.f.start.mApplied.size());   // clear touches no cells
}

TEST(WorldPackCommands, StartStateRefusals)
{
    WorldCommandRig r;
    EXPECT_EQ("start state id is required", r.Run("cow.world.startstate.load")["error"].asString());
    r.terrainInfo.baked = false;
    const Json::Value res = r.RunArgs("cow.world.startstate.load", { "s1" });
    EXPECT_FALSE(Ok(res));
    EXPECT_EQ("terrain is not baked: bake it first", res["error"].asString());
    r.terrainInfo.baked = true;
    r.RunArgs("cow.world.bundle.load", { "isle" });
    EXPECT_EQ("a bundle is loading", r.RunArgs("cow.world.startstate.load", { "s1" })["error"].asString());
    EXPECT_EQ("a bundle is loading", r.Run("cow.world.startstate.clear")["error"].asString());
}

TEST(WorldPackCommands, StatusStaleFlagFromProvider)
{
    WorldCommandRig r;
    WorldBundleCommandSeams cs;
    cs.loader = r.loader.get(); cs.packs = r.packs.get(); cs.startState = r.startState.get(); cs.hint = r.hint.get();
    cs.files = &r.f.files; cs.registry = &r.f.registry; cs.kinds = r.f.seams.kinds;
    cs.isStale = [](const char* part) { return std::string(part) == "ecology"; };
    r.commands.reset();
    r.commands.reset(new WorldBundleCommands(cs));
    ASSERT_TRUE(r.commands->Register());
    const Json::Value d = r.Run("cow.world.status")["data"];
    EXPECT_TRUE(d["ecology"]["stale"].asBool());
    EXPECT_FALSE(d["weather"]["stale"].asBool());
    EXPECT_FALSE(d["startState"]["stale"].asBool());
}
