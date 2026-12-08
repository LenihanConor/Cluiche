// The ten weather layer ids the weather adapter records, one canonical table. Names are weather.<field> for the ten
// WeatherFields arrays in declaration order and match weather_layers.schema.json (checked by a test).
#pragma once

#include <DraoiHexWorldSimRunner/WorldSimTrace.h>

#include <DraoiHexWorldWeather/WeatherTypes.h>

#include <DiaCore/CRC/StringCRC.h>

#include <cstdint>

namespace Draoi::HexWorld::SimRunner::Weather
{
    constexpr uint32_t kWeatherLayerCount = 10;

    constexpr const char* kWeatherLayerNames[kWeatherLayerCount] = {
        "weather.moisture", "weather.temperature", "weather.pressure", "weather.wind_direction", "weather.wind_speed",
        "weather.precipitation", "weather.cloud_cover", "weather.water_to_ground", "weather.snow_pack",
        "weather.pressure_anomaly"};

    // The sim kind a weather trace and a weather world view report.
    inline Dia::Core::StringCRC WeatherSimKind() { return Dia::Core::StringCRC("sim.weather"); }

    inline LayerId WeatherLayerId(uint32_t index) { return LayerId(kWeatherLayerNames[index]); }

    // The committed array for layer `index` (declaration order of WeatherFields); null for an index out of range or an empty array.
    inline const float* WeatherLayerValues(const ::Draoi::HexWorld::Weather::WeatherFields& fields, uint32_t index)
    {
        const Dia::Core::Containers::DynamicArray<float>* arrays[kWeatherLayerCount] = {
            &fields.moisture, &fields.temperature, &fields.pressure, &fields.windDirection, &fields.windSpeed,
            &fields.precipitation, &fields.cloudCover, &fields.waterToGround, &fields.snowPack, &fields.pressureAnomaly};
        if (index >= kWeatherLayerCount || arrays[index]->Size() == 0)
        {
            return nullptr;
        }
        return &(*arrays[index])[0u];
    }
}
