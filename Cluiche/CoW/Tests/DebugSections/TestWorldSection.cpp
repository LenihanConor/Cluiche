// WorldSection: data-to-JSON mapping per row, detail block, unknown values, no commands.
#include <gtest/gtest.h>

#ifdef DIA_DEBUG

#include <Modules/DebugSections/WorldSection.h>

using namespace CoW::DebugSections;
using Dia::Core::StringCRC;

namespace {

WorldData FullData()
{
    WorldData d;
    d.bundleId = "starter";
    d.size = "Small";
    d.cells = 1234;
    d.hash = "abc123";
    d.parts = { { "weather", "Packs/w.json", false }, { "ecology", "Packs/e.json", true },
                { "hydro", "", false }, { "startState", "Start/s.json", true } };
    d.preset = "Archipelago";
    d.scenario = "storm";
    d.watch = "temp,rain";
    d.mode = "dev";
    d.loadState = "partial";
    d.lastError = "boom";
    d.partial = true;
    d.terrainSource = "baked:w1";
    d.worldRevision = 7;
    d.skipped = { "startState" };
    return d;
}

Json::Value Render(WorldSection& s)
{
    Json::Value out;
    s.GetJSONState(out);
    return out;
}

} // namespace

TEST(WorldSection, IdAndDisplayName)
{
    WorldSection s([] { return WorldData(); });
    EXPECT_EQ(s.GetId(), StringCRC("world"));
    EXPECT_STREQ(s.GetDisplayName(), "World");
}

TEST(WorldSection, MapsEveryRow)
{
    WorldSection s([] { return FullData(); });
    const Json::Value j = Render(s);
    EXPECT_EQ(j["bundle_id"].asString(), "starter");
    EXPECT_EQ(j["size"].asString(), "Small");
    EXPECT_EQ(j["cells"].asInt(), 1234);
    EXPECT_EQ(j["hash"].asString(), "abc123");
    EXPECT_EQ(j["preset"].asString(), "Archipelago");
    EXPECT_EQ(j["scenario"].asString(), "storm");
    EXPECT_EQ(j["watch"].asString(), "temp,rain");
    EXPECT_EQ(j["mode"].asString(), "dev");
}

TEST(WorldSection, PartsCarryStaleFlagInOrder)
{
    WorldSection s([] { return FullData(); });
    const Json::Value j = Render(s);
    ASSERT_TRUE(j["parts"].isArray());
    ASSERT_EQ(j["parts"].size(), 4u);
    EXPECT_EQ(j["parts"][0]["name"].asString(), "weather");
    EXPECT_FALSE(j["parts"][0]["stale"].asBool());
    EXPECT_EQ(j["parts"][1]["name"].asString(), "ecology");
    EXPECT_EQ(j["parts"][1]["path"].asString(), "Packs/e.json");
    EXPECT_TRUE(j["parts"][1]["stale"].asBool());
    EXPECT_EQ(j["parts"][2]["path"].asString(), "");
    EXPECT_TRUE(j["parts"][3]["stale"].asBool());
}

TEST(WorldSection, DetailIsNestedObject)
{
    WorldSection s([] { return FullData(); });
    const Json::Value j = Render(s);
    ASSERT_TRUE(j["detail"].isObject());
    const Json::Value& d = j["detail"];
    EXPECT_EQ(d["load_state"].asString(), "partial");
    EXPECT_EQ(d["last_error"].asString(), "boom");
    EXPECT_TRUE(d["partial"].asBool());
    EXPECT_EQ(d["terrain_source"].asString(), "baked:w1");
    EXPECT_EQ(d["world_revision"].asUInt(), 7u);
    ASSERT_EQ(d["skipped"].size(), 1u);
    EXPECT_EQ(d["skipped"][0].asString(), "startState");
    ASSERT_EQ(d["stale_parts"].size(), 2u);
    EXPECT_EQ(d["stale_parts"][0].asString(), "ecology");
    EXPECT_EQ(d["stale_parts"][1].asString(), "startState");
}

TEST(WorldSection, EmptyDataGivesNullCellsAndEmptyArrays)
{
    WorldSection s([] { return WorldData(); });
    const Json::Value j = Render(s);
    EXPECT_TRUE(j["cells"].isNull());
    EXPECT_EQ(j["bundle_id"].asString(), "");
    ASSERT_TRUE(j["parts"].isArray());
    EXPECT_EQ(j["parts"].size(), 0u);
    ASSERT_TRUE(j["detail"]["skipped"].isArray());
    EXPECT_EQ(j["detail"]["skipped"].size(), 0u);
    EXPECT_EQ(j["detail"]["stale_parts"].size(), 0u);
    EXPECT_FALSE(j["detail"]["partial"].asBool());
}

TEST(WorldSection, ZeroCellsIsNotUnknown)
{
    WorldSection s([] { WorldData d; d.cells = 0; return d; });
    const Json::Value j = Render(s);
    EXPECT_FALSE(j["cells"].isNull());
    EXPECT_EQ(j["cells"].asInt(), 0);
}

TEST(WorldSection, NullProviderRendersEmpty)
{
    WorldSection s{WorldDataProvider()};
    const Json::Value j = Render(s);
    EXPECT_TRUE(j.isObject());
    EXPECT_TRUE(j["cells"].isNull());
    EXPECT_EQ(j["parts"].size(), 0u);
}

TEST(WorldSection, ProviderCalledEachFrameAndOutputReplaced)
{
    int calls = 0;
    WorldSection s([&calls] { WorldData d; d.bundleId = "b" + std::to_string(++calls); return d; });
    Json::Value out;
    out["stale_key"] = 1;   // pre-existing content must be replaced
    s.GetJSONState(out);
    EXPECT_EQ(out["bundle_id"].asString(), "b1");
    EXPECT_FALSE(out.isMember("stale_key"));
    s.GetJSONState(out);
    EXPECT_EQ(out["bundle_id"].asString(), "b2");
    EXPECT_EQ(calls, 2);
}

TEST(WorldSection, CommandsAreIgnoredAndDoNotTouchProvider)
{
    int calls = 0;
    WorldSection s([&calls] { ++calls; return WorldData(); });
    Json::Value args(Json::objectValue);
    args["x"] = 1;
    s.OnCommand(StringCRC("cow.world.bundle.load"), args);
    s.OnCommand(StringCRC("anything"), Json::Value());
    EXPECT_EQ(calls, 0);
}

#endif // DIA_DEBUG
