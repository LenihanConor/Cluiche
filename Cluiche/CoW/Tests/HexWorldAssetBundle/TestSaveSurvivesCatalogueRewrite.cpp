// save-as row 18 (AC 16, C++ half): a `dia pipeline` run may touch the catalogue between two saves. Save pack A, simulate
// the pipeline (rewrite through CatalogueFile with an unrelated hand-authored record appended, or only change the mtime),
// save pack B: both game records and the hand-authored one survive. The pipeline half itself is a manual smoke test
// (`dia pipeline --target cow`) plus Dia/DiaCLI/tests/test_cow_save_survives_pipeline.py.
#include "pch.h"
#include <gtest/gtest.h>

#include <Modules/HexWorldAssetBundle/Pure/CatalogueFile.h>
#include <Modules/HexWorldAssetBundle/SaveCoordinator.h>
#include <Modules/HexWorldAssetBundle/Testing/TempSourceBuilder.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace fs = std::filesystem;
using namespace CoW;

namespace
{
const char* kStart =
    "{\n    \"assets\": [\n        {\n            \"id\": \"hand.keep\",\n"
    "            \"source_path\": \"Global/Weather/Packs/hand.weather.json\",\n"
    "            \"type\": \"weather\"\n        }\n    ]\n}\n";

std::string ReadAll(const std::string& p)
{
    std::ifstream f(p, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

void WriteAll(const std::string& p, const std::string& text)
{
    fs::create_directories(fs::path(p).parent_path());
    std::ofstream f(p, std::ios::binary);
    f << text;
}

CatalogueRecordSpec Spec(const std::string& id)
{
    CatalogueRecordSpec s;
    s.id = MakeRecordId("cow.weather_params", id);
    s.type = "cow.weather_params";
    s.sourcePath = "Global/Weather/Packs/" + id + ".weather.json";
    return s;
}

void Touch(const std::string& p)
{
    fs::last_write_time(p, fs::last_write_time(p) + std::chrono::hours(1));
}

// Stands in for the pipeline: re-parse and re-write the catalogue through CatalogueFile.
void PipelineRewrite(const std::string& path, bool appendHandRecord)
{
    CatalogueFile file;
    ASSERT_TRUE(file.Parse(ReadAll(path)));
    if (appendHandRecord)
    {
        CatalogueValue rec = CatalogueValue::MakeObject();
        rec.members["id"] = CatalogueValue::MakeString("hand.pipeline_added");
        rec.members["type"] = CatalogueValue::MakeString("weather");
        file.Root().members["assets"].items.push_back(rec);
    }
    WriteAll(path, file.Write());
    Touch(path);
}

size_t Count(const std::string& hay, const std::string& needle)
{
    size_t n = 0;
    for (size_t p = hay.find(needle); p != std::string::npos; p = hay.find(needle, p + 1)) ++n;
    return n;
}
}

TEST(TestSaveSurvivesCatalogueRewrite, PipelineAppendsHandRecordBetweenSaves)
{
    CoW::Testing::TempSourceBuilder tmp("ssc_append");
    const std::string cat = CataloguePathFor(tmp.SourceRoot());
    WriteAll(cat, kStart);

    ASSERT_TRUE(SafeSave(tmp.SourceRoot(), "weather", "a", "{\"a\":1}\n", Spec("a"), false).ok);
    PipelineRewrite(cat, true);
    const SafeSaveResult b = SafeSave(tmp.SourceRoot(), "weather", "b", "{\"b\":1}\n", Spec("b"), false);
    ASSERT_TRUE(b.ok) << b.error;

    const std::string text = ReadAll(cat);
    EXPECT_EQ(Count(text, "\"id\": \"hand.keep\""), 1u);
    EXPECT_EQ(Count(text, "\"id\": \"hand.pipeline_added\""), 1u);
    EXPECT_EQ(Count(text, "\"id\": \"cow.weather_params_a\""), 1u);
    EXPECT_EQ(Count(text, "\"id\": \"cow.weather_params_b\""), 1u);
    EXPECT_EQ(Count(text, "\"author\": \"game\""), 2u);
    EXPECT_TRUE(fs::exists(tmp.Path("Global/Weather/Packs/a.weather.json")));
    EXPECT_TRUE(fs::exists(tmp.Path("Global/Weather/Packs/b.weather.json")));
}

TEST(TestSaveSurvivesCatalogueRewrite, PipelineOnlyChangesMtimeBetweenSaves)
{
    CoW::Testing::TempSourceBuilder tmp("ssc_mtime");
    const std::string cat = CataloguePathFor(tmp.SourceRoot());
    WriteAll(cat, kStart);

    ASSERT_TRUE(SafeSave(tmp.SourceRoot(), "weather", "a", "{\"a\":1}\n", Spec("a"), false).ok);
    const std::string afterA = ReadAll(cat);
    Touch(cat);
    ASSERT_EQ(ReadAll(cat), afterA); // content untouched, mtime only
    const SafeSaveResult b = SafeSave(tmp.SourceRoot(), "weather", "b", "{\"b\":1}\n", Spec("b"), false);
    ASSERT_TRUE(b.ok) << b.error;

    const std::string text = ReadAll(cat);
    EXPECT_EQ(Count(text, "\"id\": \"hand.keep\""), 1u);
    EXPECT_EQ(Count(text, "\"id\": \"cow.weather_params_a\""), 1u);
    EXPECT_EQ(Count(text, "\"id\": \"cow.weather_params_b\""), 1u);
    // Byte-stable: everything in A's catalogue is still there, B only adds its record.
    CatalogueFile parsedA, parsedB;
    ASSERT_TRUE(parsedA.Parse(afterA));
    ASSERT_TRUE(parsedB.Parse(text));
    const auto& as = parsedA.Root().members.at("assets").items;
    const auto& bs = parsedB.Root().members.at("assets").items;
    ASSERT_EQ(bs.size(), as.size() + 1);
    for (size_t i = 0; i < as.size(); ++i)
        EXPECT_EQ(as[i].members.at("id").text, bs[i].members.at("id").text);
}

TEST(TestSaveSurvivesCatalogueRewrite, PipelineRewriteWithoutChangeIsByteStable)
{
    CoW::Testing::TempSourceBuilder tmp("ssc_stable");
    const std::string cat = CataloguePathFor(tmp.SourceRoot());
    WriteAll(cat, kStart);

    ASSERT_TRUE(SafeSave(tmp.SourceRoot(), "weather", "a", "{\"a\":1}\n", Spec("a"), false).ok);
    const std::string afterA = ReadAll(cat);
    PipelineRewrite(cat, false);
    EXPECT_EQ(ReadAll(cat), afterA); // CatalogueFile round-trips the writer's own output exactly
}
