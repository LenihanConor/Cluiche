#pragma once

// CPU reference of Shaders/toon/palette.sh. Same maths line for line; this is the contract the shader is checked
// against. Header-only.

#include <algorithm>

#include <DiaToonShading/PaletteParams.h>
#include <DiaToonShading/Testing/LightReference.h>
#include <DiaToonShading/Testing/NoiseReference.h>

namespace Dia::ToonShading::Reference
{
    inline float ToonPaletteBand(float n, float t, float soft)
    {
        if (soft <= 1e-6f)
        {
            return n >= t ? 1.0f : 0.0f;
        }
        const float x = std::min(std::max((n - t) / soft, 0.0f), 1.0f);
        return x * x * (3.0f - 2.0f * x);
    }

    inline ToonVec3 ToonPaletteSlots(ToonVec3 primary, ToonVec3 secondary, ToonVec3 accent, float uvx, float uvy, const PaletteParams& p)
    {
        const float qx = uvx * p.noiseScale + p.seed;
        const float qy = uvy * p.noiseScale + p.seed;
        const float nA = ToonValueNoise(qx, qy);
        const float nB = ToonValueNoise(qx + 31.7f, qy + 17.3f);
        const float sA = ToonPaletteBand(nA, p.secondaryThreshold, p.edgeSoftness);
        const float sB = ToonPaletteBand(nB, p.accentThreshold, p.edgeSoftness);
        const ToonVec3 c = { primary.x + (secondary.x - primary.x) * sA, primary.y + (secondary.y - primary.y) * sA, primary.z + (secondary.z - primary.z) * sA };
        return { c.x + (accent.x - c.x) * sB, c.y + (accent.y - c.y) * sB, c.z + (accent.z - c.z) * sB };
    }

    inline ToonVec3 ToonPaletteByValue(ToonVec3 primary, ToonVec3 secondary, ToonVec3 accent, float value, const PaletteParams& p)
    {
        const float sA = ToonPaletteBand(value, p.secondaryThreshold, p.edgeSoftness);
        const float sB = ToonPaletteBand(value, p.accentThreshold, p.edgeSoftness);
        const ToonVec3 c = { primary.x + (secondary.x - primary.x) * sA, primary.y + (secondary.y - primary.y) * sA, primary.z + (secondary.z - primary.z) * sA };
        return { c.x + (accent.x - c.x) * sB, c.y + (accent.y - c.y) * sB, c.z + (accent.z - c.z) * sB };
    }
}
