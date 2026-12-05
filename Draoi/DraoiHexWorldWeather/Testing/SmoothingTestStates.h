#pragma once
// Hand-built WeatherFields states for the smoothing tests (tests ship with the library).

#include <DraoiHexWorldWeather/WeatherTypes.h>

#include <cstdint>
#include <limits>

namespace Draoi {
namespace HexWorld {
namespace Weather {
namespace Testing {

// The seven smoothed values of one cell.
struct SmoothCell
{
    float temperature = 0.5f, cloudCover = 0.0f, precipitation = 0.0f;
    float windDirection = 0.0f, windSpeed = 0.5f, snowPack = 0.0f, waterToGround = 0.0f;
};

// n cells, every smoothed field set from `cell`; moisture, pressure and pressureAnomaly get a poison value (NaN) so a
// test sees any read of them.
inline WeatherFields MakeSmoothFields(uint32_t n, const SmoothCell& cell = SmoothCell())
{
    WeatherFields f;
    f.Resize(n);
    const float nan = std::numeric_limits<float>::quiet_NaN();
    for (uint32_t i = 0; i < n; ++i)
    {
        f.temperature[i] = cell.temperature;      f.cloudCover[i] = cell.cloudCover;
        f.precipitation[i] = cell.precipitation;  f.windDirection[i] = cell.windDirection;
        f.windSpeed[i] = cell.windSpeed;          f.snowPack[i] = cell.snowPack;
        f.waterToGround[i] = cell.waterToGround;
        f.moisture[i] = nan; f.pressure[i] = nan; f.pressureAnomaly[i] = nan;
    }
    return f;
}

inline void SetSmoothCell(WeatherFields& f, uint32_t i, const SmoothCell& cell)
{
    f.temperature[i] = cell.temperature;      f.cloudCover[i] = cell.cloudCover;
    f.precipitation[i] = cell.precipitation;  f.windDirection[i] = cell.windDirection;
    f.windSpeed[i] = cell.windSpeed;          f.snowPack[i] = cell.snowPack;
    f.waterToGround[i] = cell.waterToGround;
}

}
}
}
}
