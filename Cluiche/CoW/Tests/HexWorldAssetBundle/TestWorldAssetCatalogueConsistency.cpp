#include "pch.h"
#include <gtest/gtest.h>
#include <Modules/HexWorldAssetBundle/WorldAssetCatalogueCheck.h>
#include <Modules/HexWorldAssetBundle/Testing/AssetLocatorFakes.h>

#include <filesystem>
#include <string>
#include <vector>

using namespace CoW;

namespace {
    const std::string kSrc = "Assets/CoW";

    std::string Rec(const char* id, const char* type, const char* path, const char* tag = "world")
    {
        return std::string("{\"id\":\"") + id + "\",\"type\":\"" + type + "\",\"source_path\":\"" + path +
               "\",\"scope\":\"global\",\"tags\":[\"" + tag + "\"]}";
    }
    std::string Cat(const std::vector<std::string>& recs)
    {
        std::string s = "{\"assets\":[";
        for (size_t i = 0; i < recs.size(); ++i) { if (i) s += ","; s += recs[i]; }
        return s + "]}";
    }
    bool Has(const std::vector<std::string>& f, const char* needle)
    {
        for (const auto& x : f) if (x.find(needle) != std::string::npos) return true;
        return false;
    }
    // Walks up from the working directory to find the repo-relative source root.
    std::string FindSourceRoot()
    {
        std::error_code ec;
        std::filesystem::path dir = std::filesystem::current_path(ec);
        while (!dir.empty())
        {
            const std::filesystem::path c = dir / "Cluiche/Assets/CoW/assets.catalogue.json";
            if (std::filesystem::exists(c, ec)) return (dir / "Cluiche/Assets/CoW").generic_string();
            if (dir.parent_path() == dir) break;
            dir = dir.parent_path();
        }
        return std::string();
    }
    const char* kPack = "Global/Weather/Packs/a.weather.json";
}

TEST(TestWorldAssetCatalogueConsistency, PassingFixture_NoFindings)
{
    FakeAssetFileSystem fs;
    fs.AddFile(kSrc + "/" + kPack, "{}");
    auto f = CheckWorldAssetCatalogue(Cat({ Rec("cow.weather_params_a", "cow.weather_params", kPack) }), fs, kSrc);
    EXPECT_TRUE(f.empty());
}

TEST(TestWorldAssetCatalogueConsistency, RecordOutsideGlobal_Flagged)
{
    FakeAssetFileSystem fs;
    fs.AddFile(kSrc + "/Weather/Packs/a.weather.json", "{}");
    auto f = CheckWorldAssetCatalogue(Cat({ Rec("r", "cow.weather_params", "Weather/Packs/a.weather.json") }), fs, kSrc);
    EXPECT_TRUE(Has(f, "outside Global/"));
}

TEST(TestWorldAssetCatalogueConsistency, WrongExtensionForType_Flagged)
{
    FakeAssetFileSystem fs;
    fs.AddFile(kSrc + "/Global/Weather/Packs/a.ecology.json", "{}");
    auto f = CheckWorldAssetCatalogue(Cat({ Rec("r", "cow.weather_params", "Global/Weather/Packs/a.ecology.json") }), fs, kSrc);
    EXPECT_TRUE(Has(f, "extension does not match type"));
}

TEST(TestWorldAssetCatalogueConsistency, MissingSourceFile_Flagged)
{
    FakeAssetFileSystem fs;
    auto f = CheckWorldAssetCatalogue(Cat({ Rec("r", "cow.weather_params", kPack) }), fs, kSrc);
    EXPECT_TRUE(Has(f, "source file missing"));
}

TEST(TestWorldAssetCatalogueConsistency, UnknownType_Flagged)
{
    FakeAssetFileSystem fs;
    fs.AddFile(kSrc + "/" + kPack, "{}");
    auto f = CheckWorldAssetCatalogue(Cat({ Rec("r", "json", kPack) }), fs, kSrc);
    EXPECT_TRUE(Has(f, "unknown type"));
}

TEST(TestWorldAssetCatalogueConsistency, UnrecordedFileInKindFolder_Flagged)
{
    FakeAssetFileSystem fs;
    fs.AddFile(kSrc + "/" + kPack, "{}");
    fs.AddFile(kSrc + "/Global/Weather/Packs/b.weather.json", "{}");
    fs.AddFile(kSrc + "/Global/Weather/Packs/notes.txt", "x");
    auto f = CheckWorldAssetCatalogue(Cat({ Rec("r", "cow.weather_params", kPack) }), fs, kSrc);
    EXPECT_TRUE(Has(f, "no catalogue record"));
    EXPECT_TRUE(Has(f, "b.weather.json"));
    EXPECT_FALSE(Has(f, "notes.txt"));
    EXPECT_FALSE(Has(f, "a.weather.json"));
}

TEST(TestWorldAssetCatalogueConsistency, CapitalWorldTag_OutOfScope)
{
    FakeAssetFileSystem fs;
    fs.AddFile(kSrc + "/Global/World/biomes.json", "{}");
    auto f = CheckWorldAssetCatalogue(Cat({ Rec("json.biomes", "json", "Global/World/biomes.json", "World") }), fs, kSrc);
    EXPECT_TRUE(f.empty());
}

TEST(TestWorldAssetCatalogueConsistency, RealCatalogueAndSourceTree_Passes)
{
    RealAssetFileSystem fs;
    std::string text;
    const std::string root = FindSourceRoot();
    ASSERT_FALSE(root.empty());
    ASSERT_TRUE(fs.Read(root + "/assets.catalogue.json", text));
    auto f = CheckWorldAssetCatalogue(text, fs, root);
    for (const auto& x : f) ADD_FAILURE() << x;
}
