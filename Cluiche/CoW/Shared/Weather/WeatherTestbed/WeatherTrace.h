// Weather testbed trace interface (Feature 2). Features 3-4 implement IWeatherTrace (RecordedTrace, HistoryTrace).
#pragma once

#include <DraoiHexWorldWeather/WeatherParameters.h>
#include <DraoiHexWorldWeather/WeatherTypes.h>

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

// Region of every cell (World Generation Cell::region). A trace without regions reports a single region.
class IRegionMap
{
public:
    virtual ~IRegionMap() = default;
    virtual uint32_t RegionCount() const = 0;                  // always >= 1
    virtual uint32_t RegionOf(uint32_t cell) const = 0;        // < RegionCount()
};

// Weeks are 1-based: week 1 = first published week.
class IWeatherTrace
{
public:
    virtual ~IWeatherTrace() = default;
    virtual uint32_t WeekCount() const = 0;
    virtual bool     Has(WeatherLayer layer, uint32_t week) const = 0;
    virtual float    Cell(WeatherLayer layer, uint32_t week, uint32_t cell) const = 0;
    virtual const Draoi::HexWorld::Weather::WeatherTerrain&    Terrain() const = 0;
    virtual const IRegionMap&                                  Regions() const = 0;
    virtual const Draoi::HexWorld::Weather::WeatherParameters& Parameters() const = 0;
};

}  // namespace WeatherTestbed
}  // namespace CoW
