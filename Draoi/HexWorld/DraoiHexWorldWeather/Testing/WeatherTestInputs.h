// A4 weather test input: owning, defaulted builders for what Weather reads from and hands to its neighbours.
// Ships with the library (no gtest dependency). Same shape as every world-sim package's `Testing/<Package>TestInputs.h`
// (see DraoiHexWorldHydrology/Testing/HydrologyTestInputs.h): uniform fills, defaults documented, no sidecar loads.
//   StubHydrologyInputs  A5's feedback to A4 (the "hydro input" Weather reads); `present` false = no A5 attached.
//   UniformWeatherFields A4's fields as a downstream package (A5, ecology) reads them, every cell the same.
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/ca-pipeline.md
#pragma once

#include <DraoiHexWorldWeather/WeatherTypes.h>

#include <cstdint>

namespace Draoi {
namespace HexWorld {
namespace Weather {
namespace Testing {

// No A5 attached: every array zero, `present` false.
inline HydrologyInputs AbsentHydrologyInputs(uint32_t cellCount)
{
    HydrologyInputs h;
    h.Resize(cellCount);
    h.present = false;
    return h;
}

// A5 attached with a uniform surface wetness / open water and every cell glacier-eligible or not.
inline HydrologyInputs StubHydrologyInputs(uint32_t cellCount, float surfaceWetness = 0.0f, float openWater = 0.0f,
                                           bool glacierEligible = false)
{
    HydrologyInputs h;
    h.Resize(cellCount);
    for (uint32_t i = 0; i < cellCount; ++i)
    {
        h.surfaceWetness[i] = surfaceWetness;
        h.openWater[i] = openWater;
        h.glacierEligible[i] = glacierEligible ? 1 : 0;
    }
    h.present = true;
    return h;
}

// Every cell: the given precipitation, temperature and snow pack; waterToGround equals precipitation; all else zero.
inline WeatherFields UniformWeatherFields(uint32_t cellCount, float precipitation = 0.0f, float temperature = 0.5f,
                                          float snowPack = 0.0f)
{
    WeatherFields f;
    f.Resize(cellCount);
    for (uint32_t i = 0; i < cellCount; ++i)
    {
        f.precipitation[i] = precipitation;
        f.waterToGround[i] = precipitation;
        f.temperature[i] = temperature;
        f.snowPack[i] = snowPack;
    }
    return f;
}

} // namespace Testing
} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
