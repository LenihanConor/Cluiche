#pragma once

#include <cstdint>

// DiaCellFieldBake: data-only library that turns per-cell layers on a hex grid into continuous per-texel fields.
// Smooth scalar fields, majority class, owner cell, margin field, queries. No GPU code.
namespace Dia::CellFieldBake
{
    // Sentinel for no owner cell
    static constexpr uint16_t kNoOwner = 0xFFFF;

    // Maximum number of primary class values
    static constexpr uint32_t kMaxPrimary = 4;

    // Maximum number of secondary class values
    static constexpr uint32_t kMaxSecondary = 32;

    // Maximum number of texels in a baked field
    static constexpr uint32_t kMaxTexels = 1u << 24;
}
