#pragma once

#include <cstdint>

// Internal noise implementation for domain warp. Integer-hash value noise matching the prototype formula
// with constants 374761393, 668265263, etc. Deterministic across runs and thread counts (no global state).
namespace Dia::CellFieldBake::Detail
{
    // Integer hash to [0, 1). x, y are integers (from lattice coordinates).
    float Hash2(int32_t x, int32_t y, uint32_t seed);

    // Value noise: bilinearly interpolated hash values at the 4 lattice corners. Result in [0, 1).
    float ValueNoise(float x, float y, uint32_t seed);

    // fBm: 3 octaves (0.6, 0.3, 0.1 weights) with frequencies and offsets. Result in [0, 1).
    float Fbm2(float x, float y, uint32_t seed);
}
