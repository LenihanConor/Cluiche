// A4 weather data types: season, per-cell fields, hand-off structs, terrain input.
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/weather-data.md (Feature 1, Draoi layer amendment)
#pragma once

#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DraoiHexWorld/CellVocabulary.h>
#include <DraoiHexWorldWeather/WeatherInfluence.h>

#include <cstdint>

namespace Draoi {
namespace HexWorld {
namespace Weather {

enum class Season : uint8_t { Spring, Summer, Autumn, Winter };
constexpr uint32_t kSeasonCount = 4;

// Structure-of-arrays weather state, one entry per cell. Radians [0, 2pi) for windDirection, [0, 1] for most others,
// pressureAnomaly is signed in [-0.5, 0.5] (0 = none).
struct WeatherFields
{
    Dia::Core::Containers::DynamicArray<float> moisture, temperature, pressure, windDirection, windSpeed,
                                               precipitation, cloudCover, waterToGround, snowPack, pressureAnomaly;

    // Fully replaces every array with n zeros (a smaller second Resize leaves no stale values).
    void Resize(uint32_t n);
    uint32_t CellCount() const { return moisture.Size(); }
};

// Per-week values A4 hands to A5. Types only here; Feature 2 fills them. Not saved.
struct WeatherHandoff
{
    Dia::Core::Containers::DynamicArray<float> glacierInput;     // [0, 2]
    Dia::Core::Containers::DynamicArray<float> influenceWater;   // Feature 7's signed water weight
    void Resize(uint32_t n);
};

// A5's previous committed week, fed back to A4. `present` is false when no A5 is attached.
struct HydrologyInputs
{
    Dia::Core::Containers::DynamicArray<float>   surfaceWetness, openWater;
    Dia::Core::Containers::DynamicArray<uint8_t> glacierEligible;
    uint32_t glacierCheckWeek = 26;
    float    glacierSnowFloor = 0.2f;   // the defaults are test values; A5's sidecar is the source
    bool     present = false;
    void Resize(uint32_t n);
};

// Read-only after Initialise.
struct WeatherTerrain
{
    Dia::Core::Containers::DynamicArray<float>       elevation, latitude;   // [0, 1]; latitude 0 = equator, 1 = pole
    Dia::Core::Containers::DynamicArray<WaterSource> waterSource;
    Dia::Core::Containers::DynamicArray<BiomeIndex>  biome;
    uint32_t width = 0, height = 0;
    uint64_t worldSeed = 0;   // the world's generation seed (0 = none: StormGenesis::SeedFor falls back to a terrain hash)

    // True when every array has width*height entries and the cell count is non-zero.
    bool IsConsistent() const;
};

// Optional per-cell baseline temperature for one season ([0, 1]); A1's package supplies the fill. When absent, the
// baseline comes from the sidecar table carried in WeatherParameters.
struct SeasonalBaselineInput
{
    Dia::Core::Containers::DynamicArray<float> temperature;
    // Living Weather (season.curve = smooth): `temperature` is the baseline of SeasonBlendFor(...).a and this is the one
    // of .b, so Capture can blend between them. Empty (or the wrong length) means `temperature` is used as given.
    Dia::Core::Containers::DynamicArray<float> temperatureNext;
};

// Feature 8 climate offset arrays per zone: temperature, evaporation, and wind adjustments.
struct ClimateOffsets
{
    Dia::Core::Containers::DynamicArray<float> tempOffset, evapMultiplier, windShift;
    bool active = false;   // set by ClimateCycles::Evaluate: true when at least one cycle contributed
    // Set by Evaluate when ANY cell was clamped in that field (a value exactly at the bound is not a hit); reset by each
    // Evaluate that writes. The caller logs (Draoi stays free of module wiring).
    bool tempClamped = false, evapClamped = false, windClamped = false;

    // Fully replaces each array with n entries: tempOffset 0, evapMultiplier 1, windShift 0.
    void Resize(uint32_t n);
};

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
