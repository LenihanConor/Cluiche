#include "pch.h"
#include <gtest/gtest.h>
#include <Modules/HexWorldAssetBundle/AssetLocator.h>
#include <Modules/HexWorldAssetBundle/Testing/AssetLocatorFakes.h>

#include <string>
#include <vector>

using namespace CoW;

namespace {
    const std::string kSrc = "Assets/CoW";
    const std::string kWorld = "global/world";
    const char* kFolder = "Weather/Packs";
    const char* kExt = ".weather.json";

    std::string S(const char* f) { return kSrc + "/Global/Weather/Packs/" + f; }
    std::string W(const char* f) { return kWorld + "/Weather/Packs/" + f; }
}

TEST(TestAssetLocatorList, Union_SortedById_EachCarriesOwnOrigin)
{
    FakeAssetFileSystem fs;
    fs.AddFile(S("c.weather.json"), "1");
    fs.AddFile(W("a.weather.json"), "1");
    fs.AddFile(W("b.weather.json"), "1");
    AssetLocator loc(fs, kSrc, kWorld);
    AssetList out;
    loc.List(kFolder, kExt, out);
    ASSERT_EQ(out.size(), 3u);
    EXPECT_EQ(out[0].id, "a"); EXPECT_EQ(out[0].origin, AssetOrigin::Deployed);
    EXPECT_EQ(out[1].id, "b"); EXPECT_EQ(out[1].origin, AssetOrigin::Deployed);
    EXPECT_EQ(out[2].id, "c"); EXPECT_EQ(out[2].origin, AssetOrigin::Source);
    EXPECT_EQ(out[2].path, S("c.weather.json"));
    EXPECT_EQ(out[0].path, W("a.weather.json"));
}

TEST(TestAssetLocatorList, SourceShadowsDeployed)
{
    FakeAssetFileSystem fs;
    fs.AddFile(S("a.weather.json"), "same");
    fs.AddFile(W("a.weather.json"), "same");
    AssetLocator loc(fs, kSrc, kWorld);
    AssetList out;
    loc.List(kFolder, kExt, out);
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].origin, AssetOrigin::Source);
    EXPECT_EQ(out[0].path, S("a.weather.json"));
}

TEST(TestAssetLocatorList, ExtensionFilter_MatchesFullSuffixWithNonEmptyId)
{
    FakeAssetFileSystem fs;
    fs.AddFile(W("a.weather.json"), "1");
    fs.AddFile(W("x.json"), "1");
    fs.AddFile(W("y.schema.json"), "1");
    fs.AddFile(W(".weather.json"), "1");
    AssetLocator loc(fs, kSrc, kWorld);
    AssetList weather, json;
    loc.List(kFolder, ".weather.json", weather);
    ASSERT_EQ(weather.size(), 1u);
    EXPECT_EQ(weather[0].id, "a");
    loc.List(kFolder, ".json", json);
    EXPECT_EQ(json.size(), 4u);   // plain suffix match: a.weather, x, y.schema and ".weather" (bare ".weather.json" has id ".weather")
}

TEST(TestAssetLocatorList, NoSource_NeverTouchesSourceRoot)
{
    FakeAssetFileSystem fs;
    fs.AddFile(W("a.weather.json"), "1");
    fs.AddFile(S("z.weather.json"), "1");
    AssetLocator loc(fs, "", kWorld);
    AssetList out;
    loc.List(kFolder, kExt, out);
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].id, "a");
    EXPECT_EQ(fs.OpensUnder(kSrc), 0u);
}

TEST(TestAssetLocatorList, RejectedFolder_ListsNothing_OpensNothing)
{
    FakeAssetFileSystem fs;
    fs.AddFile(W("a.weather.json"), "1");
    AssetLocator loc(fs, kSrc, kWorld);
    AssetList out;
    loc.List("../Weather", kExt, out);
    EXPECT_TRUE(out.empty());
    EXPECT_EQ(fs.OpenCount(), 0u);
}

TEST(TestAssetLocatorList, SizeDiffers_LogsOncePerDifferingPath)
{
    FakeAssetFileSystem fs;
    fs.AddFile(S("a.weather.json"), "source!!");
    fs.AddFile(W("a.weather.json"), "old");
    fs.AddFile(S("b.weather.json"), "same");
    fs.AddFile(W("b.weather.json"), "same");
    fs.AddFile(S("c.weather.json"), "xx");
    fs.AddFile(W("c.weather.json"), "yyyy");
    AssetLocator loc(fs, kSrc, kWorld);
    std::vector<std::string> lines;
    loc.SetInfoSink([&](const std::string& s) { lines.push_back(s); });
    AssetList out;
    loc.List(kFolder, kExt, out);
    ASSERT_EQ(lines.size(), 2u);
    EXPECT_NE(lines[0].find("Weather/Packs/a.weather.json"), std::string::npos);
    EXPECT_NE(lines[0].find("source"), std::string::npos);
    EXPECT_NE(lines[1].find("Weather/Packs/c.weather.json"), std::string::npos);
}

TEST(TestAssetLocatorList, SizeEqual_OrSingleTree_LogsNothing)
{
    FakeAssetFileSystem fs;
    fs.AddFile(S("b.weather.json"), "same");
    fs.AddFile(W("b.weather.json"), "same");
    fs.AddFile(W("d.weather.json"), "only");
    AssetLocator loc(fs, kSrc, kWorld);
    std::vector<std::string> lines;
    loc.SetInfoSink([&](const std::string& s) { lines.push_back(s); });
    AssetList out;
    loc.List(kFolder, kExt, out);
    EXPECT_TRUE(lines.empty());
}
