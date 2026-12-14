#include "pch.h"
#include <gtest/gtest.h>
#include <World/AssetBundle/WorldAssetKinds.h>

#include <set>
#include <string>
#include <utility>

using namespace CoW::HexWorldAssetBundle;

namespace {
    struct Expect { const char* folder; const char* match; const char* format; bool fixed; bool pack; };

    const Expect kExpected[] = {
        { "WorldGen/Presets/",     ".worldshape.json",             "cow.worldshape",         false, false },
        { "WorldGen/Baked/",       ".wld.json",                    "cow.world",              false, false },
        { "WorldGen/Rules/",       "terrain_rules.schema.json",    "cow.terrain_rules",      true,  false },
        { "Weather/",              "weather_parameters.schema.json","draoi.weather_params",    true,  false },
        { "Weather/Packs/",        ".weather.json",                "draoi.weather_params",     false, true  },
        { "Ecology/",              "ecology_parameters.schema.json","cow.ecology_params",    true,  false },
        { "Ecology/Packs/",        ".ecology.json",                "cow.ecology_params",     false, true  },
        { "Ecology/",              "species.json",                 "cow.species",            true,  false },
        { "Ecology/",              "biomes.json",                  "draoi.biomes",             true,  false },
        { "Ecology/StartStates/",  ".ecostate.json",               "cow.ecology_start",      false, false },
        { "Succession/",           "succession_rules.json",        "cow.succession_rules",   true,  false },
        { "Hydrology/",            "hydro_parameters.schema.json", "draoi.hydro_params",       true,  false },
        { "Hydrology/Packs/",      ".hydro.json",                  "draoi.hydro_params",       false, true  },
        { "Worlds/",               ".cowworld",                    "cow.world_bundle",       false, false },
    };
}

TEST(WorldAssetKinds, TableHasEveryRowPinned)
{
    ASSERT_EQ(std::size(kExpected), kWorldAssetKinds.size());
    for (size_t i = 0; i < std::size(kExpected); ++i)
    {
        const AssetKind& k = kWorldAssetKinds[i];
        EXPECT_STREQ(kExpected[i].folder, k.folder) << i;
        EXPECT_STREQ(kExpected[i].match, k.match) << i;
        EXPECT_STREQ(kExpected[i].format, k.formatId) << i;
        EXPECT_EQ(kExpected[i].fixed, k.fixedName) << i;
        EXPECT_EQ(kExpected[i].pack, k.isPack) << i;
        EXPECT_NE(nullptr, k.name) << i;
        EXPECT_NE(nullptr, k.owner) << i;
    }
}

TEST(WorldAssetKinds, NoDuplicateFolderAndMatch)
{
    std::set<std::pair<std::string, std::string>> seen;
    for (const AssetKind& k : kWorldAssetKinds)
        EXPECT_TRUE(seen.insert({ k.folder, k.match }).second) << k.folder << k.match;
}

TEST(WorldAssetKinds, NoDuplicateFormatIdAmongNonPackRows)
{
    std::set<std::string> seen;
    for (const AssetKind& k : kWorldAssetKinds)
        if (!k.isPack)
            EXPECT_TRUE(seen.insert(k.formatId).second) << k.formatId;
}

TEST(WorldAssetKinds, FindByFormatIdReturnsSidecarRowNotPack)
{
    const AssetKind* k = FindKindByFormatId("draoi.weather_params");
    ASSERT_NE(nullptr, k);
    EXPECT_FALSE(k->isPack);
    EXPECT_STREQ("Weather/", k->folder);
    EXPECT_STREQ("weather_parameters.schema.json", k->match);

    for (const Expect& e : kExpected)
    {
        if (e.pack) continue;
        const AssetKind* r = FindKindByFormatId(e.format);
        ASSERT_NE(nullptr, r) << e.format;
        EXPECT_STREQ(e.folder, r->folder);
        EXPECT_STREQ(e.match, r->match);
    }
}

TEST(WorldAssetKinds, FindPackByFormatId)
{
    const AssetKind* w = FindPackKindByFormatId("draoi.weather_params");
    ASSERT_NE(nullptr, w);
    EXPECT_TRUE(w->isPack);
    EXPECT_STREQ("Weather/Packs/", w->folder);
    const AssetKind* e = FindPackKindByFormatId("cow.ecology_params");
    ASSERT_NE(nullptr, e);
    EXPECT_STREQ("Ecology/Packs/", e->folder);
    const AssetKind* h = FindPackKindByFormatId("draoi.hydro_params");
    ASSERT_NE(nullptr, h);
    EXPECT_STREQ("Hydrology/Packs/", h->folder);
    EXPECT_EQ(nullptr, FindPackKindByFormatId("cow.world"));
    EXPECT_EQ(nullptr, FindPackKindByFormatId("cow.weather_pack"));
}

TEST(WorldAssetKinds, FindByFormatIdMissReturnsNull)
{
    EXPECT_EQ(nullptr, FindKindByFormatId("cow.nope"));
    EXPECT_EQ(nullptr, FindKindByFormatId(""));
    EXPECT_EQ(nullptr, FindKindByFormatId("cow.weather_pack"));
    EXPECT_EQ(nullptr, FindKindByFormatId("cow.ecology_pack"));
}

TEST(WorldAssetKinds, FindByPathSuffixRows)
{
    const AssetKind* k = FindKindByPath("WorldGen/Baked/", "isle.wld.json");
    ASSERT_NE(nullptr, k);
    EXPECT_STREQ("cow.world", k->formatId);
    k = FindKindByPath("WorldGen/Presets", "small.worldshape.json");   // no trailing slash
    ASSERT_NE(nullptr, k);
    EXPECT_STREQ("cow.worldshape", k->formatId);
    k = FindKindByPath("Worlds/", "isle.cowworld");
    ASSERT_NE(nullptr, k);
    EXPECT_STREQ("cow.world_bundle", k->formatId);
    k = FindKindByPath("Ecology/StartStates/", "a.ecostate.json");
    ASSERT_NE(nullptr, k);
    EXPECT_STREQ("cow.ecology_start", k->formatId);
}

TEST(WorldAssetKinds, JsonSchemaJsonAndWeatherJsonAreUnambiguous)
{
    const AssetKind* pack = FindKindByPath("Weather/Packs/", "storm.weather.json");
    ASSERT_NE(nullptr, pack);
    EXPECT_TRUE(pack->isPack);
    EXPECT_STREQ(".weather.json", pack->match);

    const AssetKind* sidecar = FindKindByPath("Weather/", "weather_parameters.schema.json");
    ASSERT_NE(nullptr, sidecar);
    EXPECT_FALSE(sidecar->isPack);

    // A plain .json in a pack folder matches nothing (".weather.json" needed).
    EXPECT_EQ(nullptr, FindKindByPath("Weather/Packs/", "storm.json"));
    // A .schema.json is not a pack.
    EXPECT_EQ(nullptr, FindKindByPath("Weather/Packs/", "weather_parameters.schema.json"));
    // Fixed-name rows match the whole name only.
    EXPECT_EQ(nullptr, FindKindByPath("Weather/", "other.json"));
    EXPECT_EQ(nullptr, FindKindByPath("Weather/", "x_weather_parameters.schema.json"));
}

TEST(WorldAssetKinds, FindByPathFixedNameRows)
{
    const AssetKind* k = FindKindByPath("Ecology/", "species.json");
    ASSERT_NE(nullptr, k);
    EXPECT_STREQ("cow.species", k->formatId);
    k = FindKindByPath("Ecology/", "biomes.json");
    ASSERT_NE(nullptr, k);
    EXPECT_STREQ("draoi.biomes", k->formatId);
    k = FindKindByPath("Succession/", "succession_rules.json");
    ASSERT_NE(nullptr, k);
    EXPECT_STREQ("cow.succession_rules", k->formatId);
    k = FindKindByPath("WorldGen/Rules/", "terrain_rules.schema.json");
    ASSERT_NE(nullptr, k);
    EXPECT_STREQ("cow.terrain_rules", k->formatId);
}

TEST(WorldAssetKinds, FindByPathMissesReturnNull)
{
    EXPECT_EQ(nullptr, FindKindByPath("Nowhere/", "a.json"));
    EXPECT_EQ(nullptr, FindKindByPath("WorldGen/Baked/", "isle.json"));
    EXPECT_EQ(nullptr, FindKindByPath("WorldGen/Baked/", ""));
    EXPECT_EQ(nullptr, FindKindByPath("", "isle.wld.json"));
    EXPECT_EQ(nullptr, FindKindByPath("Worlds/", ".cowworld"));  // suffix only, no stem
    EXPECT_EQ(nullptr, FindKindByPath("Ecology/", "isle.wld.json"));
}
