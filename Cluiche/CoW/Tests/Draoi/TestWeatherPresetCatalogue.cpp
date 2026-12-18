// CoW shipped-data check: the CoW asset catalogue lists the five weather presets (split out of the former
// TestWeatherPreset.cpp when the Draoi weather tests moved to DraoiTests; DraoiTestDatasets Feature 2).
#include <gtest/gtest.h>

#include <DiaCore/Json/external/json/json.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace
{
    std::string FindShippedFile(const char* relative)
    {
        std::error_code ec;
        std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
        while (!dir.empty())
        {
            const std::filesystem::path candidate = dir / "Cluiche/Assets/CoW" / relative;
            if (std::filesystem::is_regular_file(candidate, ec)) { return candidate.string(); }
            const std::filesystem::path parent = dir.parent_path();
            if (parent == dir) { break; }
            dir = parent;
        }
        return {};
    }

    bool ReadJsonFile(const char* relative, Json::Value& out, std::string& path)
    {
        path = FindShippedFile(relative);
        std::ifstream in(path, std::ios::binary);
        if (path.empty() || !in.good()) return false;
        std::stringstream ss;
        ss << in.rdbuf();
        Json::Reader reader;
        return reader.parse(ss.str(), out);
    }

    const char* const kShipped[] = { "coastal_storm", "rain_shadow", "winter_snow", "spring_melt", "drought" };
}

TEST(WeatherPresetShipped, CatalogueListsAllFivePresets)
{
    Json::Value catalogue;
    std::string path;
    ASSERT_TRUE(ReadJsonFile("assets.catalogue.json", catalogue, path)) << path;
    for (const char* name : kShipped)
    {
        const std::string id = std::string("json.weather_preset_") + name;
        const std::string source = std::string("Global/Weather/Presets/") + name + ".weather_preset.json";
        bool found = false;
        for (const Json::Value& asset : catalogue["assets"])
        {
            if (asset["id"].asString() == id)
            {
                found = true;
                EXPECT_EQ(source, asset["source_path"].asString());
                EXPECT_EQ("json", asset["type"].asString());
            }
        }
        EXPECT_TRUE(found) << id;
    }
}
