// SimRunner weather adapter (Feature 4, AC 2): CoW's layer table and sim kind must equal the DraoiHexWorldSimRunner weather
// adapter's table entry for entry, so a rename on either side fails a test (no CoW include in Draoi).
#include <gtest/gtest.h>

#include <DraoiHexWorldSimRunner/Adapters/Weather/WeatherLayerIds.h>
#include <Shared/Weather/WeatherTestbed/WeatherLayerIds.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedTrace.h>

#include <DiaCore/Json/external/json/json.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

namespace Pkg = Draoi::HexWorld::SimRunner::Weather;
namespace Cow = CoW::WeatherTestbed;

TEST(SimRunnerWeatherAdapterTables, LayerCountMatches)
{
    EXPECT_EQ(Cow::kWeatherLayerCount, Pkg::kWeatherLayerCount);
}

TEST(SimRunnerWeatherAdapterTables, EveryNameMatchesEntryForEntryAndInOrder)
{
    for (uint32_t i = 0; i < Pkg::kWeatherLayerCount; ++i)
    {
        EXPECT_STREQ(Cow::kWeatherLayerNames[i], Pkg::kWeatherLayerNames[i]) << i;
        EXPECT_EQ(Cow::IdOf(static_cast<Cow::WeatherLayer>(i)), Pkg::WeatherLayerId(i)) << i;
    }
}

TEST(SimRunnerWeatherAdapterTables, EnumNamesLineUpWithThePackageTable)
{
    EXPECT_STREQ(Cow::NameOf(Cow::WeatherLayer::Moisture), Pkg::kWeatherLayerNames[0]);
    EXPECT_STREQ(Cow::NameOf(Cow::WeatherLayer::Pressure), Pkg::kWeatherLayerNames[2]);
    EXPECT_STREQ(Cow::NameOf(Cow::WeatherLayer::SnowPack), Pkg::kWeatherLayerNames[8]);
    EXPECT_STREQ(Cow::NameOf(Cow::WeatherLayer::PressureAnomaly), Pkg::kWeatherLayerNames[9]);
}

TEST(SimRunnerWeatherAdapterTables, SimKindMatches)
{
    EXPECT_EQ(Cow::WeatherSimKind(), Pkg::WeatherSimKind());
}

// AC 1: the schema is CoW data, so the check against it lives here (Draoi tests may not name an application folder).
TEST(SimRunnerWeatherAdapterTables, EveryPackageNameMatchesTheLayerSchemaInOrder)
{
    const char* kSchema = "Cluiche/Assets/CoW/Global/Weather/weather_layers.schema.json";
    std::ifstream in;
    std::error_code ec;
    for (std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path(); !dir.empty();)
    {
        if (std::filesystem::is_regular_file(dir / kSchema, ec))
        {
            in.open(dir / kSchema, std::ios::binary);
            break;
        }
        const std::filesystem::path parent = dir.parent_path();
        if (parent == dir) break;
        dir = parent;
    }
    ASSERT_TRUE(in.good()) << "weather_layers.schema.json not found above " << __FILE__;
    Json::Value doc;
    Json::Reader reader;
    ASSERT_TRUE(reader.parse(in, doc));
    const Json::Value& entries = doc["entries"];
    ASSERT_TRUE(entries.isArray());
    // The schema also lists derived fields (climate_offset, wind_east, wind_north) and events after the ten stored fields.
    ASSERT_GE(entries.size(), static_cast<Json::ArrayIndex>(Pkg::kWeatherLayerCount));
    for (uint32_t i = 0; i < Pkg::kWeatherLayerCount; ++i)
    {
        EXPECT_EQ(entries[i]["kind"].asString(), "field") << i;
        EXPECT_EQ(std::string("weather.") + entries[i]["key"].asString(), Pkg::kWeatherLayerNames[i]) << i;
    }
}
