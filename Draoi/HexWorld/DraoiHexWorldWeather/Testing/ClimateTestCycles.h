// A4 Climate Cycles test helpers: hand-built cycle defs. Ships with the library (no gtest dependency).
#pragma once

#include <DraoiHexWorldWeather/ClimateCycles.h>

#include <cstdint>
#include <cstring>
#include <initializer_list>

namespace Draoi {
namespace HexWorld {
namespace Weather {
namespace Testing {

// A SINE cycle (warm point at day 0, wave = cos(2*pi*day/period)) with the given amplitudes and a GLOBAL pattern.
inline ClimateCycleDef MakeSineCycle(const char* name, uint32_t period, float ampTemperature, float ampEvaporation = 0.0f,
                                     float ampWind = 0.0f)
{
    ClimateCycleDef d;
    d.id = Dia::Core::StringCRC(name);
    std::strncpy(d.idText, name, sizeof(d.idText) - 1);
    d.periodDays = period;
    d.shape = CycleShape::Sine;
    d.amplitude.temperature = ampTemperature;
    d.amplitude.evaporation = ampEvaporation;
    d.amplitude.windLatitudeShift = ampWind;
    return d;
}

inline ClimateCycleDef MakeLatitudeCycle(const char* name, uint32_t period, float ampTemperature, float atEquator, float atPole)
{
    ClimateCycleDef d = MakeSineCycle(name, period, ampTemperature);
    d.pattern.type = CyclePatternType::Latitude;
    d.pattern.a = atEquator;
    d.pattern.b = atPole;
    return d;
}

inline ClimateCycleDef MakeCoastInlandCycle(const char* name, uint32_t period, float ampTemperature, float coast, float inland)
{
    ClimateCycleDef d = MakeSineCycle(name, period, ampTemperature);
    d.pattern.type = CyclePatternType::CoastInland;
    d.pattern.a = coast;
    d.pattern.b = inland;
    return d;
}

inline ClimateCycleDef MakeRegionsCycle(const char* name, uint32_t period, float ampTemperature, float weight,
                                        std::initializer_list<uint16_t> regionIds)
{
    ClimateCycleDef d = MakeSineCycle(name, period, ampTemperature);
    d.pattern.type = CyclePatternType::Regions;
    d.pattern.a = weight;
    for (uint16_t r : regionIds) { d.pattern.regionIds.Add(r); }
    return d;
}

}  // namespace Testing
}  // namespace Weather
}  // namespace HexWorld
}  // namespace Draoi
