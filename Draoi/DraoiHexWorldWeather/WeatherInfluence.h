#pragma once
// A4 weather influence: per-cell influence state from passes, committed on step completion.
// Spec: docs/specs/applications/cow/systems/a4-weather/weather-influence.md

#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DiaCore/CRC/StringCRC.h>

#include <cstdint>

namespace Draoi {
namespace HexWorld {
namespace Weather {

struct WeatherParameters;

enum class InfluenceFalloff : uint8_t { None, Linear, Smooth };

enum class InfluenceRejectReason : uint8_t
{
    None, NotReady, BadKind, BadStrength, BadLifetime, EmptyRegion, CellOutOfRange, RadiusTooLarge,
    FalloffOnCellSet, RegionStorageFull, ActiveCapReached
};

enum class InfluenceState : uint8_t { Pending, InFlight, Active };

using InfluenceId = uint32_t;
constexpr uint32_t kNotLanded = 0xFFFFFFFFu;

struct InfluenceSource
{
    Dia::Core::StringCRC system;
    uint32_t             entity = 0;
};

struct InfluenceRegion
{
    bool                          isCircle = true;
    uint32_t                      centre = 0;
    uint16_t                      radius = 0;
    Dia::Core::Containers::DynamicArray<uint32_t> cells;
};

struct InfluenceDesc
{
    Dia::Core::StringCRC kind;   // catalogue id: kinds are data, not an enum
    InfluenceSource      source;
    InfluenceRegion      region;
    float                strength = 0.0f;
    uint16_t             lifetimeWeeks = 0;
    InfluenceFalloff     falloff = InfluenceFalloff::Smooth;
};

struct InfluenceResult
{
    InfluenceId           id = 0;
    InfluenceRejectReason reason = InfluenceRejectReason::None;
    bool Ok() const { return reason == InfluenceRejectReason::None; }
};

struct InfluenceInfo
{
    InfluenceId    id = 0;
    InfluenceDesc  desc;
    uint32_t       addedDay = 0;
    uint32_t       weeksApplied = 0;
    uint32_t       weeksRemaining = 0;
    InfluenceState state = InfluenceState::Pending;
    uint32_t       landedDay = kNotLanded;
};

const char* InfluenceRejectReasonName(InfluenceRejectReason reason);

// Caps from the sidecar (GDD section 14), copied out of WeatherParameters once per step.
struct InfluenceRules
{
    float    maxStrength = 0.0f;
    uint32_t maxLifetimeWeeks = 0;
    uint32_t maxActive = 0;
    float    maxDeltaPressure = 0.0f;
    float    maxDeltaMoisture = 0.0f;
    float    maxDeltaTemperature = 0.0f;
    float    capWater = 0.0f;
    uint32_t maxRadius = 0;
    uint32_t maxSetCells = 0;
    float    groundWaterFactor = 0.0f;
    float    pressureAnomalyMax = 0.0f;
};

InfluenceRules RulesFrom(const WeatherParameters& params);

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
