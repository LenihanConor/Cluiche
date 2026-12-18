// A4 weather presets: the data model of a scenario preset file and its strict loader.
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/presets-and-regression.md ("Preset file")
//
// A preset is a scenario (forced state), not a parameter pack. Loading is pure: it touches no WeatherSimulation.
// Selectors are the kit's ConditionExpr blocks (DraoiHexWorld/CellSelector.h); this file adds no clause grammar.
#pragma once

#include <DiaCore/Json/external/json/json.h>
#include <DiaCore/Strings/String128.h>
#include <DiaCore/Strings/String256.h>
#include <DiaCore/Strings/String64.h>
#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DiaCore/CRC/StringCRC.h>
#include <utility>
#include <DraoiHexWorld/CellSelector.h>
#include <DraoiHexWorldWeather/WeatherForcing.h>
#include <DraoiHexWorldWeather/WeatherTypes.h>

#include <cstdint>

namespace Draoi {
namespace HexWorld {

class WorldCellFields;

namespace Weather {

constexpr const char* kWeatherPresetFormat = "draoi.weather_preset";
constexpr int32_t     kWeatherPresetVersion = 1;

// The ten per-cell weather fields a fill can set (the WeatherFields members, in declaration order).
enum class WeatherField : uint8_t
{
    Moisture, Temperature, Pressure, WindDirection, WindSpeed, Precipitation, CloudCover, WaterToGround, SnowPack,
    PressureAnomaly
};
constexpr uint32_t kWeatherFieldCount = 10;

// JSON name of a field ("moisture", ..., "pressureAnomaly").
const char* WeatherFieldName(WeatherField field);

// Inclusive value range of a fill on `field`. windDirection's upper bound is exclusive (2pi): see FillValueInRange.
// TODO: read these from the weather layer sidecar (Global/Weather/weather_layers.schema.json) once Draoi has an accessor.
void  WeatherFieldRange(WeatherField field, float& outMin, float& outMax);
bool  FillValueInRange(WeatherField field, float value);

enum class WindDirectionSpec : uint8_t { Absolute, Inland, Seaward };

// Sets one field to `value` on the cells of selector `selector` (an index into WeatherPreset::selectors).
struct PresetFill
{
    WeatherField                    field = WeatherField::Moisture;
    float                           value = 0.0f;
    uint32_t                        selector = 0;
    Dia::Core::Containers::String64 selectorName;
};

// One scripted forcing over a selector. kind WindOverride: `direction` Absolute uses angleRadians (on-screen
// counter-clockwise, y-down world space, as SnapWindDirection), Inland / Seaward are resolved by the applier from the
// terrain; speed in [0, 1]; weeks 0 = until cleared. Every other kind: value in [0, 1], weeks >= 1.
struct PresetForcing
{
    ForcingKind                     kind = ForcingKind::PressureHold;
    uint32_t                        selector = 0;
    Dia::Core::Containers::String64 selectorName;
    WindDirectionSpec               direction = WindDirectionSpec::Absolute;
    float                           angleRadians = 0.0f;   // [0, 2pi), WindOverride + Absolute only
    float                           speed = 0.0f;          // WindOverride only
    float                           value = 0.0f;          // non-wind kinds only
    uint16_t                        weeks = 0;
};

// One cycle entry of the preset `climate` block: `"<id>": { "enabled": true, "pinned_phase_days": 364 }` (climate-cycles AC 32/33).
struct PresetCycle
{
    Dia::Core::StringCRC id;
    char                 idText[32] = { 0 };   // 1-31 characters
    bool                 enabled = true;
    bool                 hasPinned = false;
    uint32_t             pinnedPhaseDays = 0;
};

// First failure of a load. key: the offending path ("fills[1].value", "climate", "selectors.high"); reason: why.
struct PresetError
{
    Dia::Core::Containers::String128 key;
    Dia::Core::Containers::String256 reason;
};

struct WeatherPreset
{
    WeatherPreset() = default;
    WeatherPreset(WeatherPreset&&) = default;
    // DynamicArray's operator=/Assign truncate to the destination's capacity (and Assign asserts on an empty source),
    // so the arrays are cleared, grown if needed, then refilled element by element.
    WeatherPreset& operator=(WeatherPreset&& rhs)
    {
        if (this == &rhs) return *this;
        name = rhs.name;
        season = rhs.season;
        selectors = std::move(rhs.selectors);
        CopyArray(fills, rhs.fills);
        CopyArray(forcings, rhs.forcings);
        parameters = std::move(rhs.parameters);
        hasClimate = rhs.hasClimate;
        CopyArray(cycles, rhs.cycles);
        return *this;
    }
    WeatherPreset(const WeatherPreset&) = delete;   // the selector set is move-only
    WeatherPreset& operator=(const WeatherPreset&) = delete;

    Dia::Core::Containers::String64                  name;
    Season                                           season = Season::Spring;
    CellSelectorSet                                  selectors;   // the preset's own derived + selectors block; `all` predefined
    Dia::Core::Containers::DynamicArray<PresetFill>    fills;
    Dia::Core::Containers::DynamicArray<PresetForcing> forcings;
    Json::Value                                      parameters;  // optional sparse pack, opaque here (null when absent); for ApplyPack
    bool                                             hasClimate = false;   // a `climate` block was present (it may list no cycles)
    Dia::Core::Containers::DynamicArray<PresetCycle> cycles;               // the block's entries, in file order

private:
    template <class T>
    static void CopyArray(Dia::Core::Containers::DynamicArray<T>& dst, const Dia::Core::Containers::DynamicArray<T>& src)
    {
        dst.RemoveAll();
        if (dst.Capacity() < src.Size()) dst.Reserve(src.Size());
        for (unsigned int i = 0; i < src.Size(); ++i) dst.Add(src[i]);
    }
};

// Registers placeholder readers for the terrain fields presets may select on (terrain.elevation / latitude /
// water_source / is_river / is_protected / flow_direction) so a preset can be validated without a world.
void RegisterPresetFieldVocabulary(WorldCellFields& fields);

// Strict load (unknown key invalid at every level, all-or-nothing). Envelope {"format":"draoi.weather_preset","version":1}.
// Selectors validate against `baseFields`. On failure `out` is untouched and `err` names the first offending key.
bool LoadWeatherPreset(const Json::Value& doc, const WorldCellFields& baseFields, WeatherPreset& out, PresetError& err);

// As above, validating selectors against the default vocabulary (RegisterPresetFieldVocabulary).
bool LoadWeatherPreset(const Json::Value& doc, WeatherPreset& out, PresetError& err);

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
