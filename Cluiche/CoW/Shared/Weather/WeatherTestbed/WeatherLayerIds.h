// Weather testbed layer ids (Feature 2): the ten WeatherFields layers as an enum and their SimRunner layer ids.
#pragma once

#include <DraoiHexWorldSimRunner/WorldSimTrace.h>

#include <cstdint>

namespace CoW {
namespace WeatherTestbed {

// The ten per-cell fields of Draoi::HexWorld::Weather::WeatherFields, in declaration order.
enum class WeatherLayer : uint8_t
{
    Moisture, Temperature, Pressure, WindDirection, WindSpeed, Precipitation, CloudCover, WaterToGround, SnowPack,
    PressureAnomaly
};
constexpr uint32_t kWeatherLayerCount = 10;

// One table: enum value -> layer name "weather.<field>". The id is the StringCRC of the name.
constexpr const char* kWeatherLayerNames[kWeatherLayerCount] = {
    "weather.moisture", "weather.temperature", "weather.pressure", "weather.wind_direction", "weather.wind_speed",
    "weather.precipitation", "weather.cloud_cover", "weather.water_to_ground", "weather.snow_pack",
    "weather.pressure_anomaly"};

constexpr const char* NameOf(WeatherLayer layer) { return kWeatherLayerNames[static_cast<uint32_t>(layer)]; }

inline Draoi::HexWorld::SimRunner::LayerId IdOf(WeatherLayer layer)
{
    return Draoi::HexWorld::SimRunner::LayerId(NameOf(layer));
}

}  // namespace WeatherTestbed
}  // namespace CoW
