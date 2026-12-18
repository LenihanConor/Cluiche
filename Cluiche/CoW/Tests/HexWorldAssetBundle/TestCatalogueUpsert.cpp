#include "pch.h"
#include <gtest/gtest.h>
#include <World/AssetBundle/Pure/CatalogueFile.h>

#include <string>

using namespace CoW;

namespace {
    const char* kEmpty = "{\n    \"assets\": []\n}\n";

    CatalogueRecordSpec Spec(const std::string& format, const std::string& asset, const std::string& path)
    {
        CatalogueRecordSpec s;
        s.id = MakeRecordId(format, asset);
        s.type = format;
        s.sourcePath = path;
        return s;
    }

    std::string UpsertOne(const CatalogueRecordSpec& s)
    {
        CatalogueFile f;
        EXPECT_TRUE(f.Parse(kEmpty));
        std::string err;
        EXPECT_TRUE(f.Upsert(s, &err)) << err;
        return f.Write();
    }

    const char* kHand =
        "{\n    \"assets\": [\n        {\n            \"id\": \"draoi.weather_params_legacy\",\n"
        "            \"type\": \"draoi.weather_params\"\n        }\n    ]\n}\n";
}

TEST(TestCatalogueUpsert, MakeRecordIdUsesOneDot)
{
    EXPECT_EQ(MakeRecordId("draoi.weather_params", "lush"), "draoi.weather_params_lush");
    EXPECT_EQ(MakeRecordId("cow.world_bundle", "a1"), "cow.world_bundle_a1");
}

TEST(TestCatalogueUpsert, AddsAbsentRecordAtEnd)
{
    CatalogueFile f;
    ASSERT_TRUE(f.Parse(kEmpty));
    ASSERT_TRUE(f.Upsert(Spec("draoi.weather_params", "a", "Global/Weather/Packs/a.weather.json")));
    ASSERT_TRUE(f.Upsert(Spec("draoi.weather_params", "b", "Global/Weather/Packs/b.weather.json")));
    const auto& items = f.Root().members.at("assets").items;
    ASSERT_EQ(items.size(), 2u);
    EXPECT_EQ(items[0].members.at("id").text, "draoi.weather_params_a");
    EXPECT_EQ(items[1].members.at("id").text, "draoi.weather_params_b");
}

TEST(TestCatalogueUpsert, UpdatesGameRecordInPlace)
{
    CatalogueFile f;
    ASSERT_TRUE(f.Parse(kEmpty));
    ASSERT_TRUE(f.Upsert(Spec("draoi.weather_params", "a", "Global/Weather/Packs/a.weather.json")));
    ASSERT_TRUE(f.Upsert(Spec("draoi.weather_params", "b", "Global/Weather/Packs/b.weather.json")));
    CatalogueRecordSpec changed = Spec("draoi.weather_params", "a", "Global/Weather/Packs/moved.weather.json");
    ASSERT_TRUE(f.Upsert(changed));
    const auto& items = f.Root().members.at("assets").items;
    ASSERT_EQ(items.size(), 2u);
    EXPECT_EQ(items[0].members.at("source_path").text, "Global/Weather/Packs/moved.weather.json");
    EXPECT_EQ(items[1].members.at("id").text, "draoi.weather_params_b");
}

TEST(TestCatalogueUpsert, ReUpsertIsByteIdentical)
{
    CatalogueRecordSpec s = Spec("cow.world_bundle", "w", "Global/Worlds/w.cowworld");
    s.displayName = "W";
    s.contains = { "cow.world_a", "draoi.weather_params_a" };
    CatalogueFile f;
    ASSERT_TRUE(f.Parse(kEmpty));
    ASSERT_TRUE(f.Upsert(s));
    const std::string once = f.Write();
    ASSERT_TRUE(f.Upsert(s));
    EXPECT_EQ(f.Write(), once);
}

TEST(TestCatalogueUpsert, HandAuthoredIsRefusedAndUnchanged)
{
    CatalogueFile f;
    ASSERT_TRUE(f.Parse(kHand));
    std::string err;
    EXPECT_FALSE(f.Upsert(Spec("draoi.weather_params", "legacy", "Global/Weather/Packs/legacy.weather.json"), &err));
    EXPECT_NE(err.find("draoi.weather_params_legacy"), std::string::npos);
    EXPECT_EQ(f.Write(), std::string(kHand));
}

TEST(TestCatalogueUpsert, OwnershipResults)
{
    CatalogueFile f;
    ASSERT_TRUE(f.Parse(kHand));
    ASSERT_TRUE(f.Upsert(Spec("draoi.weather_params", "mine", "Global/Weather/Packs/mine.weather.json")));
    EXPECT_EQ(f.Ownership("draoi.weather_params_legacy"), CatalogueOwnership::HandAuthored);
    EXPECT_EQ(f.Ownership("draoi.weather_params_mine"), CatalogueOwnership::GameOwned);
    EXPECT_EQ(f.Ownership("cow.nothing"), CatalogueOwnership::NoRecord);
}

TEST(TestCatalogueUpsert, WeatherPackGolden)
{
    const std::string expected =
        "{\n    \"assets\": [\n        {\n"
        "            \"author\": \"game\",\n"
        "            \"content_hash\": 0,\n"
        "            \"id\": \"draoi.weather_params_lush\",\n"
        "            \"references\": [],\n"
        "            \"scope\": \"global\",\n"
        "            \"source_path\": \"Global/Weather/Packs/lush.weather.json\",\n"
        "            \"stage_name\": \"\",\n"
        "            \"status\": \"active\",\n"
        "            \"tags\": [\n                \"world\"\n            ],\n"
        "            \"type\": \"draoi.weather_params\"\n"
        "        }\n    ]\n}\n";
    EXPECT_EQ(UpsertOne(Spec("draoi.weather_params", "lush", "Global/Weather/Packs/lush.weather.json")), expected);
}

TEST(TestCatalogueUpsert, EcologyAndHydroPackRecords)
{
    const std::string e = UpsertOne(Spec("cow.ecology_params", "wet", "Global/Ecology/Packs/wet.ecology.json"));
    EXPECT_NE(e.find("\"id\": \"cow.ecology_params_wet\""), std::string::npos);
    EXPECT_NE(e.find("\"type\": \"cow.ecology_params\""), std::string::npos);
    EXPECT_EQ(e.find("validated"), std::string::npos);
    EXPECT_EQ(e.find("display_name"), std::string::npos);
    const std::string h = UpsertOne(Spec("draoi.hydro_params", "rivers", "Global/Hydrology/Packs/rivers.hydro.json"));
    EXPECT_NE(h.find("\"id\": \"draoi.hydro_params_rivers\""), std::string::npos);
    EXPECT_NE(h.find("\"source_path\": \"Global/Hydrology/Packs/rivers.hydro.json\""), std::string::npos);
}

TEST(TestCatalogueUpsert, BakedWorldValidatedAndTerrainHash)
{
    CatalogueRecordSpec s = Spec("cow.world", "coast", "Global/WorldGen/Baked/coast.wld.json");
    s.hasValidated = true;
    s.validated = true;
    s.terrainHash = "18446744073709551615";
    const std::string t = UpsertOne(s);
    EXPECT_NE(t.find("            \"terrain_hash\": \"18446744073709551615\",\n"), std::string::npos);
    EXPECT_NE(t.find("            \"validated\": true\n"), std::string::npos);
    s.validated = false;
    s.terrainHash.clear();
    const std::string f = UpsertOne(s);
    EXPECT_NE(f.find("\"validated\": false"), std::string::npos);
    EXPECT_EQ(f.find("terrain_hash"), std::string::npos);
}

TEST(TestCatalogueUpsert, StartStateRecord)
{
    const std::string t = UpsertOne(Spec("cow.ecology_start", "s1", "Global/Ecology/StartStates/s1.ecostate.json"));
    EXPECT_NE(t.find("\"id\": \"cow.ecology_start_s1\""), std::string::npos);
    EXPECT_NE(t.find("\"type\": \"cow.ecology_start\""), std::string::npos);
    EXPECT_EQ(t.find("validated"), std::string::npos);
}

TEST(TestCatalogueUpsert, BundleContainsReferencesAndDisplayName)
{
    CatalogueRecordSpec s = Spec("cow.world_bundle", "w", "Global/Worlds/w.cowworld");
    s.displayName = "Wild";
    s.contains = { "cow.world_coast", "draoi.weather_params_lush" };
    const std::string expected =
        "{\n    \"assets\": [\n        {\n"
        "            \"author\": \"game\",\n"
        "            \"content_hash\": 0,\n"
        "            \"display_name\": \"Wild\",\n"
        "            \"id\": \"cow.world_bundle_w\",\n"
        "            \"references\": [\n"
        "                {\n                    \"target\": \"cow.world_coast\",\n                    \"type\": \"contains\"\n                },\n"
        "                {\n                    \"target\": \"draoi.weather_params_lush\",\n                    \"type\": \"contains\"\n                }\n"
        "            ],\n"
        "            \"scope\": \"global\",\n"
        "            \"source_path\": \"Global/Worlds/w.cowworld\",\n"
        "            \"stage_name\": \"\",\n"
        "            \"status\": \"active\",\n"
        "            \"tags\": [\n                \"world\"\n            ],\n"
        "            \"type\": \"cow.world_bundle\"\n"
        "        }\n    ]\n}\n";
    EXPECT_EQ(UpsertOne(s), expected);
}
