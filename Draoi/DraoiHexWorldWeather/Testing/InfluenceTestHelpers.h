// A4 weather influence test helpers: descriptor builders, rules and an in-memory fixture catalogue.
// Ships with the library (no gtest dependency).
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/weather-influence.md
#pragma once

#include <DraoiHexWorldWeather/InfluenceKindCatalogue.h>
#include <DraoiHexWorldWeather/WeatherInfluence.h>

#include <DiaCore/CRC/StringCRC.h>

#include <initializer_list>
#include <sstream>
#include <string>

namespace Draoi {
namespace HexWorld {
namespace Weather {
namespace Testing {

// Fixture kind ids (the five shipped kinds plus one sustained fixture kind).
inline Dia::Core::StringCRC KindId(const char* text) { return Dia::Core::StringCRC(text); }

inline Json::Value ParseJsonText(const std::string& text)
{
    Json::Value v;
    Json::CharReaderBuilder b;
    std::string errs;
    std::istringstream in(text);
    Json::parseFromStream(b, in, &v, &errs);
    return v;
}

// The five shipped rows (GDD values) plus "steady" (sustained, temperature +0.05), built in memory.
inline bool BuildFixtureCatalogue(InfluenceKindCatalogue& out)
{
    const Json::Value sidecar = ParseJsonText(
        "{\"format\":\"dia.value_schema\",\"version\":1,\"for\":\"draoi.weather_influence_kinds\",\"entries\":["
        "{\"key\":\"kinds[].pressure\",\"min\":-0.5,\"max\":0.5,\"default\":0.0},"
        "{\"key\":\"kinds[].temperature\",\"min\":-0.5,\"max\":0.5,\"default\":0.0},"
        "{\"key\":\"kinds[].moisture\",\"min\":-0.5,\"max\":0.5,\"default\":0.0},"
        "{\"key\":\"kinds[].water\",\"min\":-1.0,\"max\":1.0,\"default\":0.0}]}");
    const Json::Value data = ParseJsonText(
        "{\"format\":\"draoi.weather_influence_kinds\",\"version\":1,\"kinds\":["
        "{\"id\":\"storm\",\"name\":\"Storm\",\"mode\":\"impulse\",\"pressure\":-0.3,\"moisture\":0.2},"
        "{\"id\":\"warmer\",\"name\":\"Warmer\",\"mode\":\"sustained\",\"temperature\":0.1},"
        "{\"id\":\"cooler\",\"name\":\"Cooler\",\"mode\":\"sustained\",\"temperature\":-0.1},"
        "{\"id\":\"wetter\",\"name\":\"Wetter\",\"mode\":\"sustained\",\"moisture\":0.15,\"water\":1.0},"
        "{\"id\":\"drier\",\"name\":\"Drier\",\"mode\":\"sustained\",\"moisture\":-0.15,\"water\":-1.0},"
        "{\"id\":\"steady\",\"name\":\"Steady\",\"mode\":\"sustained\",\"temperature\":0.05},"
        "{\"id\":\"heat_wave\",\"name\":\"Heat wave\",\"mode\":\"sustained\",\"temperature\":0.2,\"moisture\":-0.1}]}");
    InfluenceKindError err;
    return out.Load(data, sidecar, "fixture", err);
}

// Generic caps in the shape of the shipped defaults.
inline InfluenceRules DefaultTestRules()
{
    InfluenceRules r;
    r.maxStrength = 1.0f;
    r.maxLifetimeWeeks = 13;
    r.maxActive = 64;
    r.maxDeltaPressure = 0.3f;
    r.maxDeltaMoisture = 0.3f;
    r.maxDeltaTemperature = 0.15f;
    r.capWater = 1.0f;
    r.maxRadius = 32;
    r.maxSetCells = 8192;
    r.groundWaterFactor = 0.05f;
    r.pressureAnomalyMax = 0.5f;
    return r;
}

inline InfluenceDesc MakeCircleDesc(const char* kind, uint32_t centre, uint16_t radius, float strength = 0.5f,
                                    uint16_t lifetimeWeeks = 4, InfluenceFalloff falloff = InfluenceFalloff::Smooth,
                                    const char* sourceSystem = "test", uint32_t sourceEntity = 0)
{
    InfluenceDesc d;
    d.kind = KindId(kind);
    d.source.system = Dia::Core::StringCRC(sourceSystem);
    d.source.entity = sourceEntity;
    d.region.isCircle = true;
    d.region.centre = centre;
    d.region.radius = radius;
    d.strength = strength;
    d.lifetimeWeeks = lifetimeWeeks;
    d.falloff = falloff;
    return d;
}

inline InfluenceDesc MakeSetDesc(const char* kind, std::initializer_list<uint32_t> cells, float strength = 0.5f,
                                 uint16_t lifetimeWeeks = 4, const char* sourceSystem = "test")
{
    InfluenceDesc d;
    d.kind = KindId(kind);
    d.source.system = Dia::Core::StringCRC(sourceSystem);
    d.region.isCircle = false;
    if (cells.size() > 0) { d.region.cells.Reserve(static_cast<unsigned int>(cells.size())); }
    for (uint32_t c : cells) { d.region.cells.Add(c); }
    d.strength = strength;
    d.lifetimeWeeks = lifetimeWeeks;
    d.falloff = InfluenceFalloff::None;
    return d;
}

} // namespace Testing
} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
