// A4 Living Weather row 7: travelling pressure fronts. A pure function of (cell position, prevailing direction, step day,
// parameters, world seed): nothing is stored or saved. Plane waves move along the cell's prevailing wind, so a front sweeps
// across the map and carries a pressure trough (rain band) and ridge with it.
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/living-weather.md (section 4, AC 9, AC 10)
#pragma once

#include <DraoiHexWorldWeather/WeatherParameters.h>

#include <cstdint>

namespace Draoi {
namespace HexWorld {
namespace Weather {

constexpr uint32_t kMaxFronts = 4;

// The per-step wave set, built once at Capture so the pass never hashes. count 0 means fronts are off.
struct FrontWaves
{
    uint32_t count = 0;
    float    amplitude = 0.0f;
    float    wavelength[kMaxFronts] = {};   // cells
    float    period[kMaxFronts] = {};       // days
    float    phase[kMaxFronts] = {};        // radians
};

// count 0 when fronts are disabled or any shape parameter is non-positive. Wave k is slower in space and time by the same
// factor (1 + 0.35 k), so every wave travels at the same speed and the sum does not just beat in place. Phases come from
// WeatherHash(seed, k, salt).
FrontWaves MakeFrontWaves(const WeatherParameters& params, uint64_t worldSeed);

// Front pressure at hex cell (col, row) for a prevailing wind angle (on-screen counter-clockwise radians): amplitude times
// the mean of the waves, so the value stays within [-amplitude, amplitude].
float FrontValue(const FrontWaves& waves, uint32_t col, uint32_t row, float windAngle, uint64_t stepDay);

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
