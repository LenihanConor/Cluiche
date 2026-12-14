// A4 Living Weather: the one deterministic source of variety. A pure integer mix of (seed, stepDay, cell) to [0, 1).
// No runtime random state: the same saved inputs always give the same value, on every platform and iteration order.
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/living-weather.md ("Storm genesis")
#pragma once

#include <cstdint>

namespace Draoi {
namespace HexWorld {
namespace Weather {

// SplitMix64 finaliser: a bijective 64-bit avalanche.
inline uint64_t WeatherMix64(uint64_t z)
{
    z += 0x9E3779B97F4A7C15ull;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

// Hash of (seed, stepDay, cell). Each input goes through a full mix before the next is folded in, so changing any one
// of them changes the result.
inline uint64_t WeatherHash64(uint64_t seed, uint64_t stepDay, uint64_t cell)
{
    uint64_t h = WeatherMix64(seed);
    h = WeatherMix64(h ^ stepDay);
    h = WeatherMix64(h ^ cell);
    return h;
}

// The top 53 bits as a double in [0, 1): exactly representable, so no rounding and never 1.0.
inline double WeatherHashUnit(uint64_t seed, uint64_t stepDay, uint64_t cell)
{
    return static_cast<double>(WeatherHash64(seed, stepDay, cell) >> 11) * (1.0 / 9007199254740992.0);
}

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
