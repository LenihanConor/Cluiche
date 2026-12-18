////////////////////////////////////////////////////////////////////////////////
// Filename: SpriteStyleLimits.h
//
// Ranges and defaults of SpriteStyle and SwayParams, and the clamp helpers Draw applies. These
// constants mirror the shipped sidecars Data/sprite_style.schema.json and Data/sprite_sway.schema.json
// (a unit test cross-checks them); DiaBgfx3D has no DiaAttribute dependency, so the application binds
// the sidecar with ParamBinding and passes the plain structs to Draw each frame.
// inkColour is packed RGBA8, so the sidecar carries it as four int channels (inkColourR/G/B/A, 0-255);
// any 32-bit word is valid, so it is never clamped.
// No bgfx types (RB-006); no STL (PD-004).
////////////////////////////////////////////////////////////////////////////////
#pragma once

#include <cstdint>

#include "DiaBgfx3D/SpriteInstance.h"
#include "DiaBgfx3D/SpriteInstanceRenderer.h"

namespace Dia
{
    namespace Bgfx3D
    {
        struct SpriteFieldRange
        {
            const char* key;      // sidecar key (equals the struct member name)
            float       minValue;
            float       maxValue;
            float       defaultValue;
        };

        // Float fields, in sidecar order.
        constexpr SpriteFieldRange kSpriteStyleRanges[] =
        {
            { "alpha",           0.0f, 1.0f, 1.0f },
            { "uprightBlend",    0.0f, 1.0f, 0.35f },
            { "cutoff",          0.0f, 1.0f, 0.5f },
            { "groundDepthBias", 0.0f, 2.0f, 0.05f },
        };
        constexpr uint32_t kSpriteStyleRangeCount = sizeof(kSpriteStyleRanges) / sizeof(kSpriteStyleRanges[0]);

        constexpr SpriteFieldRange kSwayParamRanges[] =
        {
            { "swayFreq",         0.0f, 20.0f,  1.6f },
            { "swayBaseAmp",      0.0f, 1.0f,   0.0f },
            { "swayGustAmp",      0.0f, 1.0f,   0.0f },
            { "swayPhaseScale",   0.0f, 200.0f, 40.0f },
            { "swayFalloffPower", 0.1f, 8.0f,   2.0f },
        };
        constexpr uint32_t kSwayParamRangeCount = sizeof(kSwayParamRanges) / sizeof(kSwayParamRanges[0]);

        // Clamps one value into [range.minValue, range.maxValue]; NaN becomes the default. Returns true if it changed.
        bool ClampToRange(float& value, const SpriteFieldRange& range);

        // Clamp every field; return how many fields were out of range (0 = untouched).
        uint32_t ClampSpriteStyle(SpriteStyle& style);
        uint32_t ClampSwayParams(SwayParams& sway);
    } // namespace Bgfx3D
} // namespace Dia
