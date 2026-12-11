#pragma once

#include <cstdint>

namespace Dia::Graphics { struct CellGridDesc; }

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

    // Bake parameters
    struct BakeParams
    {
        float    texelsPerUnit = 14.0f;
        float    sigma2 = 0.7f;
        float    warpAmplitude = 0.5f;
        uint8_t  primaryMajorityClass = 0;
        uint8_t  outsidePrimary = 1;
        uint32_t seed = 0;                 // offsets the warp noise
    };

    // Plain per-cell arrays, each width*height entries; borrowed, not owned.
    struct BakeInputs
    {
        const Dia::Graphics::CellGridDesc* grid = nullptr;
        const uint8_t*  primaryClass = nullptr;       // 0..kMaxPrimary-1
        const uint8_t*  secondaryClass = nullptr;     // 0..kMaxSecondary-1
        const float* const* scalarLayers = nullptr;   // scalarCount arrays
        const float*    outsideScalars = nullptr;     // scalarCount values, or null for 0
        uint32_t        scalarCount = 0;
    };

    // The warped sample point the bake uses for texel-space point (x, y), cell units. Exposed so extensions
    // sample at exactly the point the class decision used.
    void WarpedPoint(const BakeParams& params, float x, float y, float& wx, float& wy);
}
