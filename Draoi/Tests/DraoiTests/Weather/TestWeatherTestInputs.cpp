// The shared world-sim test-input shape, Weather side: stub hydrology inputs and uniform weather fields.
#include <gtest/gtest.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestInputs.h>

using namespace Draoi::HexWorld::Weather;
using namespace Draoi::HexWorld::Weather::Testing;

TEST(WeatherTestInputs, AbsentHydrologyIsNotPresentAndZero)
{
    const HydrologyInputs h = AbsentHydrologyInputs(6);
    EXPECT_FALSE(h.present);
    ASSERT_EQ(h.surfaceWetness.Size(), 6u);
    EXPECT_EQ(h.surfaceWetness[5], 0.0f);
    EXPECT_EQ(h.glacierEligible[5], 0);
}

TEST(WeatherTestInputs, StubHydrologyIsPresentAndUniform)
{
    const HydrologyInputs h = StubHydrologyInputs(4, 0.6f, 0.2f, true);
    EXPECT_TRUE(h.present);
    for (uint32_t i = 0; i < 4; ++i)
    {
        EXPECT_EQ(h.surfaceWetness[i], 0.6f);
        EXPECT_EQ(h.openWater[i], 0.2f);
        EXPECT_EQ(h.glacierEligible[i], 1);
    }
}

TEST(WeatherTestInputs, UniformFieldsFillTheDownstreamArrays)
{
    const WeatherFields f = UniformWeatherFields(3, 0.5f, 0.25f, 0.1f);
    ASSERT_EQ(f.CellCount(), 3u);
    for (uint32_t i = 0; i < 3; ++i)
    {
        EXPECT_EQ(f.precipitation[i], 0.5f);
        EXPECT_EQ(f.waterToGround[i], 0.5f);
        EXPECT_EQ(f.temperature[i], 0.25f);
        EXPECT_EQ(f.snowPack[i], 0.1f);
        EXPECT_EQ(f.windSpeed[i], 0.0f);
    }
}
