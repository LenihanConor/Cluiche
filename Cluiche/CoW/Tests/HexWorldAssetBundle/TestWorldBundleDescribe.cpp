#include "pch.h"
#include <gtest/gtest.h>
#include <Modules/HexWorldAssetBundle/Testing/WorldCommandRig.h>

using namespace CoW;
using namespace CoW::Testing;

namespace {
    bool Ok(const Json::Value& r) { return r["success"].asBool(); }

    Json::Value Obj(const char* json)
    {
        Json::Value v;
        Json::Reader().parse(json, v);
        return v;
    }

    const Json::Value* FindRow(const Json::Value& rows, const char* part, const char* key)
    {
        for (const Json::Value& r : rows)
            if (r["part"].asString() == part && r["key"].asString() == key) return &r;
        return nullptr;
    }

    void LoadBundle(WorldCommandRig& r, const char* id)
    {
        ASSERT_TRUE(Ok(r.RunArgs("cow.world.bundle.load", { id })));
        r.Finish();
    }
}

TEST(WorldBundleDescribe, IdleHasNoBundleAndOnePage)
{
    WorldCommandRig r;
    const Json::Value res = r.Run("cow.world.bundle.describe");
    ASSERT_TRUE(Ok(res));
    const Json::Value& d = res["data"];
    EXPECT_EQ("", d["bundle"].asString());
    EXPECT_EQ(0u, d["page"].asUInt());
    EXPECT_EQ(1u, d["pageCount"].asUInt());
    EXPECT_EQ(0u, d["totalRows"].asUInt());
    ASSERT_EQ(4u, d["parts"].size());
    for (const Json::Value& p : d["parts"]) EXPECT_EQ("absent", p["state"].asString()) << p["name"].asString();
    EXPECT_EQ(0u, d["rows"].size());
}

TEST(WorldBundleDescribe, LoadedBundleReportsPartsAndTerrain)
{
    WorldCommandRig r;
    LoadBundle(r, "isle");
    const Json::Value d = r.Run("cow.world.bundle.describe")["data"];
    EXPECT_EQ("isle", d["bundle"].asString());
    EXPECT_FALSE(d["terrain"].asString().empty());
    EXPECT_EQ("weather", d["parts"][0u]["name"].asString());
    EXPECT_EQ("Worlds/w.pack", d["parts"][0u]["path"].asString());
    EXPECT_EQ("applied", d["parts"][0u]["state"].asString());
    EXPECT_EQ("applied", d["parts"][3u]["state"].asString());
    EXPECT_FALSE(d["stale"].asBool());
}

TEST(WorldBundleDescribe, ClampedAndDroppedRowsFromLiveCaptureAgainstDefaults)
{
    WorldCommandRig r;
    r.f.AddFullBundle("tuned", ",\"wind\":9.0,\"bogus\":4.0,\"calm\":0.5");
    r.f.weather.SetCapture(Obj("{\"format\":\"pack.w\",\"version\":1,\"wind\":3.0}"));
    r.defaults["weather"] = Obj("{\"wind\":1.0,\"calm\":0.5}");
    LoadBundle(r, "tuned");
    const Json::Value d = r.Run("cow.world.bundle.describe")["data"];

    const Json::Value* wind = FindRow(d["rows"], "weather", "wind");
    ASSERT_NE(nullptr, wind);
    EXPECT_TRUE((*wind)["clamped"].asBool());
    EXPECT_FALSE((*wind)["dropped"].asBool());
    EXPECT_DOUBLE_EQ(1.0, (*wind)["default"].asDouble());
    EXPECT_DOUBLE_EQ(3.0, (*wind)["override"].asDouble());

    const Json::Value* bogus = FindRow(d["rows"], "weather", "bogus");
    ASSERT_NE(nullptr, bogus);
    EXPECT_TRUE((*bogus)["dropped"].asBool());
    EXPECT_TRUE((*bogus)["default"].isNull());

    EXPECT_EQ(nullptr, FindRow(d["rows"], "weather", "calm")) << "a pack key equal to its default is not an override";
}

TEST(WorldBundleDescribe, StaleFlagAndReasonShowOnPartAndRows)
{
    WorldCommandRig r;
    r.f.AddFullBundle("old", ",\"wind\":2.0");
    r.f.weather.SetCapture(Obj("{\"wind\":2.0}"));
    r.defaults["weather"] = Obj("{\"wind\":1.0}");
    r.stale.insert("weather");
    LoadBundle(r, "old");
    const Json::Value d = r.Run("cow.world.bundle.describe")["data"];
    EXPECT_TRUE(d["stale"].asBool());
    EXPECT_NE(std::string::npos, d["staleReason"].asString().find("weather"));
    EXPECT_TRUE(d["parts"][0u]["stale"].asBool());
    EXPECT_FALSE(d["parts"][1u]["stale"].asBool());
    const Json::Value* wind = FindRow(d["rows"], "weather", "wind");
    ASSERT_NE(nullptr, wind);
    EXPECT_TRUE((*wind)["stale"].asBool());
}

TEST(WorldBundleDescribe, WithoutDefaultsNothingIsReportedDropped)
{
    WorldCommandRig r;
    r.f.AddFullBundle("nodef", ",\"bogus\":4.0");
    LoadBundle(r, "nodef");
    const Json::Value d = r.Run("cow.world.bundle.describe")["data"];
    EXPECT_EQ(nullptr, FindRow(d["rows"], "weather", "bogus"));
}

TEST(WorldBundleDescribe, PagesSplitRowsAndPageArgumentForms)
{
    WorldCommandRig r;
    std::string extra;
    Json::Value capture(Json::objectValue), defaults(Json::objectValue);
    const size_t total = Draoi::HexWorld::AssetBundle::kDescribeRowsPerPage * 2 + 1;
    for (size_t i = 0; i < total; ++i)
    {
        const std::string k = "k" + std::to_string(1000 + i);   // fixed width: sorted order = numeric order
        extra += ",\"" + k + "\":5.0";
        capture[k] = 5.0;
        defaults[k] = 1.0;
    }
    r.f.AddFullBundle("big", extra.c_str());
    r.f.weather.SetCapture(capture);
    r.defaults["weather"] = defaults;
    LoadBundle(r, "big");

    const Json::Value p0 = r.Run("cow.world.bundle.describe")["data"];
    EXPECT_EQ(3u, p0["pageCount"].asUInt());
    EXPECT_EQ(total, p0["totalRows"].asUInt());
    EXPECT_EQ(Draoi::HexWorld::AssetBundle::kDescribeRowsPerPage, p0["rows"].size());
    EXPECT_TRUE(p0.isMember("parts"));

    const Json::Value p2 = r.RunArgs("cow.world.bundle.describe", { "2" })["data"];
    EXPECT_EQ(2u, p2["page"].asUInt());
    EXPECT_EQ(1u, p2["rows"].size());
    EXPECT_FALSE(p2.isMember("parts"));
    EXPECT_EQ("k" + std::to_string(1000 + total - 1), p2["rows"][0u]["key"].asString());

    EXPECT_EQ(1u, r.RunNamed("cow.world.bundle.describe", { { "page", "1" } })["data"]["page"].asUInt());
    Json::Value numeric(Json::objectValue);
    numeric["page"] = 1;
    EXPECT_EQ(1u, r.Run("cow.world.bundle.describe", numeric)["data"]["page"].asUInt());
}

TEST(WorldBundleDescribe, BadPageIsRefusedWithReason)
{
    WorldCommandRig r;
    for (const char* bad : { "x", "-1", "1.5", "99" })
    {
        const Json::Value res = r.RunArgs("cow.world.bundle.describe", { bad });
        EXPECT_FALSE(Ok(res)) << bad;
        EXPECT_FALSE(res["error"].asString().empty()) << bad;
    }
    Json::Value negative(Json::objectValue);
    negative["page"] = -3;
    EXPECT_FALSE(Ok(r.Run("cow.world.bundle.describe", negative)));
    EXPECT_NE(std::string::npos, r.RunArgs("cow.world.bundle.describe", { "99" })["error"].asString().find("out of range"));
    EXPECT_GE(r.f.CountLogs(BundleLogLevel::Warning), 1);   // an out-of-range page is logged
}

TEST(WorldBundleDescribe, RefusedWhileABundleIsLoading)
{
    WorldCommandRig r;
    ASSERT_TRUE(Ok(r.RunArgs("cow.world.bundle.load", { "isle" })));
    const Json::Value res = r.Run("cow.world.bundle.describe");
    EXPECT_FALSE(Ok(res));
    EXPECT_EQ(kBundleIsLoading, res["error"].asString());
    r.Finish();
}

TEST(WorldBundleDescribe, UnreadablePackIsLoggedAndRowsStillBuild)
{
    WorldCommandRig r;
    r.f.weather.SetCapture(Obj("{\"wind\":3.0}"));
    r.defaults["weather"] = Obj("{\"wind\":1.0}");
    LoadBundle(r, "isle");
    r.f.files.Add("Worlds/w.pack", "not json");
    const int before = r.f.CountLogs(BundleLogLevel::Warning);
    const Json::Value d = r.Run("cow.world.bundle.describe")["data"];
    EXPECT_GT(r.f.CountLogs(BundleLogLevel::Warning), before);
    const Json::Value* wind = FindRow(d["rows"], "weather", "wind");
    ASSERT_NE(nullptr, wind);
    EXPECT_FALSE((*wind)["clamped"].asBool());
}
