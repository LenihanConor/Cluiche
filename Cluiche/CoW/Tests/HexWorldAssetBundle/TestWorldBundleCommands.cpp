#include "pch.h"
#include <gtest/gtest.h>
#include <Modules/HexWorldAssetBundle/Testing/WorldCommandRig.h>

using namespace CoW;
using namespace CoW::Testing;

namespace {
    bool Ok(const Json::Value& r) { return r["success"].asBool(); }
}

TEST(WorldBundleCommands, RegistersEveryCommand)
{
    WorldCommandRig r;
    const char* names[] = { "cow.world.status", "cow.world.bundle.list", "cow.world.bundle.load", "cow.world.session.hint",
        "cow.world.pack.list", "cow.world.pack.load", "cow.world.pack.clear", "cow.world.startstate.load",
        "cow.world.startstate.clear", "cow.world.terrain.list", "cow.world.terrain.load", "cow.world.bundle.describe" };
    for (const char* n : names)
    {
        Dia::API::CommandInfoJson info;
        Dia::Core::Containers::DynamicArrayC<Dia::API::CommandInfoJson, 256> all;
        Dia::API::ListJsonCommandInfos(all);
        bool found = false;
        for (unsigned i = 0; i < all.Size(); ++i) if (all[i].name == Dia::Core::StringCRC(n)) found = true;
        EXPECT_TRUE(found) << n;
    }
    EXPECT_TRUE(Ok(r.Run("cow.world.bundle.describe")));
    r.commands->Unregister();
    EXPECT_FALSE(r.commands->IsRegistered());
    EXPECT_FALSE(Ok(r.Run("cow.world.status")));
}

TEST(WorldBundleCommands, StatusIdleNoneShape)
{
    WorldCommandRig r;
    const Json::Value res = r.Run("cow.world.status");
    ASSERT_TRUE(Ok(res));
    const Json::Value& d = res["data"];
    EXPECT_EQ("none", d["bundle"].asString());
    EXPECT_EQ("idle", d["loadState"].asString());
    EXPECT_EQ("", d["lastError"].asString());
    EXPECT_EQ("", d["terrain"]["source"].asString());
    EXPECT_EQ("", d["weather"]["pack"].asString());
    EXPECT_FALSE(d["weather"]["stale"].asBool());
    EXPECT_EQ("", d["startState"]["id"].asString());
    EXPECT_TRUE(d["skipped"].isArray());
    ASSERT_TRUE(d["participants"].isArray());
    EXPECT_EQ(5u, d["participants"].size());
    EXPECT_TRUE(d["actions"]["bundle.load"]["enabled"].asBool());
    EXPECT_TRUE(d["actions"]["pack.load"]["enabled"].asBool());
    EXPECT_TRUE(d["actions"]["terrain.load"]["enabled"].asBool());
    for (const char* a : { "bundle.save_as", "terrain.bake", "set_default" })
    {
        ASSERT_TRUE(d["actions"].isMember(a)) << a;
        EXPECT_FALSE(d["actions"][a]["enabled"].asBool()) << a;
        EXPECT_EQ("saving needs a dev launch", d["actions"][a]["reason"].asString()) << a;
    }
}

TEST(WorldBundleCommands, StatusReportsMissingParticipants)
{
    WorldCommandRig r("wh");
    const Json::Value d = r.Run("cow.world.status")["data"];
    ASSERT_EQ(3u, d["participants"].size());
    for (const auto& p : d["participants"]) { EXPECT_NE("weather", p.asString()); EXPECT_NE("hydro", p.asString()); }
}

TEST(WorldBundleCommands, BundleListHasIdAndDisplayName)
{
    WorldCommandRig r;
    r.f.AddFullBundle("atoll");
    r.f.files.Add("Worlds/notes.txt", "x");
    const Json::Value res = r.Run("cow.world.bundle.list");
    ASSERT_TRUE(Ok(res));
    const Json::Value& list = res["data"]["bundles"];
    ASSERT_EQ(2u, list.size());
    EXPECT_EQ("atoll", list[0]["id"].asString());
    EXPECT_EQ("Isle", list[0]["displayName"].asString());
    EXPECT_EQ("isle", list[1]["id"].asString());
}

TEST(WorldBundleCommands, BundleLoadRunsAndStatusShowsBundle)
{
    WorldCommandRig r;
    const Json::Value res = r.RunNamed("cow.world.bundle.load", { { "id", "isle" } });
    ASSERT_TRUE(Ok(res)) << res.toStyledString();
    EXPECT_EQ("isle", res["data"]["id"].asString());
    EXPECT_NE("idle", r.Run("cow.world.status")["data"]["loadState"].asString());   // step name while loading
    r.Finish();
    const Json::Value d = r.Run("cow.world.status")["data"];
    EXPECT_EQ("isle", d["bundle"].asString());
    EXPECT_EQ("idle", d["loadState"].asString());
    EXPECT_EQ("Worlds/t.terrain", d["terrain"]["source"].asString());
    EXPECT_EQ("Worlds/w.pack", d["weather"]["pack"].asString());
    EXPECT_EQ("Worlds/s.state", d["startState"]["id"].asString());
}

TEST(WorldBundleCommands, BundleLoadPositionalArgsMapToSameParam)
{
    WorldCommandRig r;
    ASSERT_TRUE(Ok(r.RunArgs("cow.world.bundle.load", { "isle" })));
    r.Finish();
    EXPECT_EQ("isle", r.loader->LoadedBundleId());
}

TEST(WorldBundleCommands, BundleLoadRefusals)
{
    WorldCommandRig r;
    Json::Value res = r.Run("cow.world.bundle.load");
    EXPECT_FALSE(Ok(res));
    EXPECT_EQ("bundle id is required", res["error"].asString());

    ASSERT_TRUE(Ok(r.RunArgs("cow.world.bundle.load", { "isle" })));
    res = r.RunArgs("cow.world.bundle.load", { "isle" });
    EXPECT_FALSE(Ok(res));
    EXPECT_EQ("a bundle is loading", res["error"].asString());
}

TEST(WorldBundleCommands, BundleLoadMissingFileFailsInStatus)
{
    WorldCommandRig r;
    ASSERT_TRUE(Ok(r.RunArgs("cow.world.bundle.load", { "nope" })));
    r.Finish();
    const Json::Value d = r.Run("cow.world.status")["data"];
    EXPECT_EQ("failed", d["loadState"].asString());
    EXPECT_NE("", d["lastError"].asString());
}

TEST(WorldBundleCommands, ActionsDisabledWithSameReasonWhileLoading)
{
    WorldCommandRig r;
    ASSERT_TRUE(Ok(r.RunArgs("cow.world.bundle.load", { "isle" })));
    const Json::Value d = r.Run("cow.world.status")["data"];
    const Json::Value refused = r.RunArgs("cow.world.pack.clear", { "weather" });
    ASSERT_FALSE(Ok(refused));
    for (const char* a : { "bundle.load", "pack.load", "pack.clear", "startstate.load", "startstate.clear", "terrain.load" })
    {
        EXPECT_FALSE(d["actions"][a]["enabled"].asBool()) << a;
        EXPECT_EQ(refused["error"].asString(), d["actions"][a]["reason"].asString()) << a;
    }
    EXPECT_EQ("a bundle is loading", refused["error"].asString());
}

TEST(WorldBundleCommands, SessionHintWritesCurrentStageAsFromStage)
{
    WorldCommandRig r;
    r.f.clock.now = 500.0;
    const Json::Value res = r.RunArgs("cow.world.session.hint", { "isle" });
    ASSERT_TRUE(Ok(res)) << res.toStyledString();
    EXPECT_EQ("isle", res["data"]["bundle"].asString());
    EXPECT_EQ("WeatherTestbed", res["data"]["from_stage"].asString());
    Json::Value v; Json::Reader rd;
    ASSERT_TRUE(rd.parse(r.sessionFiles.files[kSessionHintPath], v));
    EXPECT_EQ("isle", v["bundle"].asString());
    EXPECT_EQ("WeatherTestbed", v["from_stage"].asString());

    r.stage = "OtherStage";
    r.RunNamed("cow.world.session.hint", { { "id", "atoll" } });
    ASSERT_TRUE(rd.parse(r.sessionFiles.files[kSessionHintPath], v));
    EXPECT_EQ("atoll", v["bundle"].asString());
    EXPECT_EQ("OtherStage", v["from_stage"].asString());
}

TEST(WorldBundleCommands, SessionHintRefusals)
{
    WorldCommandRig r;
    EXPECT_EQ("bundle id is required", r.Run("cow.world.session.hint")["error"].asString());
    r.sessionFiles.failWrite = true;
    const Json::Value res = r.RunArgs("cow.world.session.hint", { "isle" });
    EXPECT_FALSE(Ok(res));
    EXPECT_EQ("cannot write the session hint", res["error"].asString());
}
