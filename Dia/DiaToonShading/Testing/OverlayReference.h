#pragma once

// CPU reference of Shaders/toon/overlay.sh. Same maths line for line; this is the contract the shader is checked
// against. Header-only.

#include <algorithm>
#include <cmath>

#include <DiaToonShading/OverlayParams.h>
#include <DiaToonShading/Testing/LightReference.h>

namespace Dia::ToonShading::Reference
{
    inline float ToonOverlayCoverage(float mask, float biasA, float biasB, const OverlayParams& p)
    {
        const float eff = mask + biasA * p.weightA + biasB * p.weightB;
        if (p.falloff <= 1e-6f)
        {
            return eff >= p.threshold ? 1.0f : 0.0f;
        }
        const float x = std::min(std::max((eff - p.threshold) / p.falloff, 0.0f), 1.0f);
        return x * x * (3.0f - 2.0f * x);
    }

    inline ToonVec3 ToonOverlay(ToonVec3 base, float mask, float biasA, float biasB, ToonVec3 colour, const OverlayParams& p)
    {
        const float amount = ToonOverlayCoverage(mask, biasA, biasB, p) * p.strength;
        const int m = static_cast<int>(std::floor(p.mode + 0.5f));
        if (m == 0)
        {
            return { base.x + (colour.x - base.x) * amount, base.y + (colour.y - base.y) * amount, base.z + (colour.z - base.z) * amount };
        }
        if (m == 1)
        {
            return { base.x + (base.x * colour.x - base.x) * amount, base.y + (base.y * colour.y - base.y) * amount, base.z + (base.z * colour.z - base.z) * amount };
        }
        if (m == 2)
        {
            return { base.x + std::max(colour.x, 0.0f) * amount, base.y + std::max(colour.y, 0.0f) * amount, base.z + std::max(colour.z, 0.0f) * amount };
        }
        return base;
    }
}
