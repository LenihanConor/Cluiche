// A4 Weather Influence Task 2: reject-reason names and InfluenceRules from the shipped sidecar defaults.
#include <gtest/gtest.h>

#include <DiaAttribute/ParamBinding.h>
#include <DiaAttribute/ParameterFile.h>
#include <DraoiHexWorld/BiomeRegistry.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldWeather/Testing/RegistryMapKeys.h>
#include <DraoiHexWorldWeather/WeatherInfluence.h>
#include <DraoiHexWorldWeather/WeatherParameters.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>

namespace
{
    using namespace Draoi::HexWorld;
    using namespace Draoi::HexWorld::Weather;
    namespace T = Draoi::HexWorld::Testing;

    std::string ReadShippedSidecar()
    {
        const char* rel = "Cluiche/Assets/CoW/Global/Weather/weather_parameters.schema.json";
        std::error_code ec;
        std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
        while (!dir.empty())
        {
            const std::filesystem::path candidate = dir / rel;
            if (std::filesystem::is_regular_file(candidate, ec))
            {
                std::ifstream in(candidate, std::ios::binary);
                std::stringstream ss;
                ss << in.rdbuf();
                return ss.str();
            }
            const std::filesystem::path parent = dir.parent_path();
            if (parent == dir) break;
            dir = parent;
        }
        ADD_FAILURE() << "sidecar not found: " << rel;
        return std::string();
    }
}

TEST(WeatherInfluenceNames, EveryRejectReasonHasADistinctNonEmptyName)
{
    std::set<std::string> seen;
    for (uint32_t i = 0; i <= static_cast<uint32_t>(InfluenceRejectReason::ActiveCapReached); ++i)
    {
        const char* name = InfluenceRejectReasonName(static_cast<InfluenceRejectReason>(i));
        ASSERT_NE(name, nullptr) << i;
        EXPECT_GT(std::strlen(name), 0u) << i;
        EXPECT_NE(std::string(name), "Unknown") << i;
        EXPECT_TRUE(seen.insert(name).second) << "duplicate name " << name;
    }
    EXPECT_EQ(seen.size(), 11u);
}

TEST(WeatherInfluenceRules, ShippedSidecarDefaultsMatchTheGddLiterals)
{
    const std::string text = ReadShippedSidecar();
    const BiomeRegistry& reg = T::ShippedBiomeRegistry();
    static const Weather::Testing::RegistryMapKeySource keys(reg);

    Dia::Attribute::ParameterFile file;
    Dia::Attribute::ParamError err;
    ASSERT_TRUE(file.Load(text.c_str(), "weather_parameters", &keys, err));
    Dia::Attribute::ParamBinding<WeatherParameters> binding;
    Dia::Attribute::BindingReport report;
    BindWeatherParameters(binding, reg.Count());
    ASSERT_TRUE(binding.Resolve(file.Schema(), report));
    WeatherParameters params;
    binding.Snapshot(file.Values(), params);

    const InfluenceRules r = RulesFrom(params);
    EXPECT_FLOAT_EQ(r.maxStrength, 1.0f);
    EXPECT_EQ(r.maxLifetimeWeeks, 13u);
    EXPECT_EQ(r.maxActive, 64u);
    EXPECT_FLOAT_EQ(r.maxDeltaPressure, 0.3f);
    EXPECT_FLOAT_EQ(r.maxDeltaMoisture, 0.3f);
    EXPECT_FLOAT_EQ(r.maxDeltaTemperature, 0.15f);
    EXPECT_FLOAT_EQ(r.capWater, 1.0f);
    EXPECT_EQ(r.maxRadius, 32u);
    EXPECT_EQ(r.maxSetCells, 8192u);
    EXPECT_FLOAT_EQ(r.groundWaterFactor, 0.05f);
    EXPECT_FLOAT_EQ(r.pressureAnomalyMax, 0.5f);
}
