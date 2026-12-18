#pragma once

// CPU reference of Shaders/toon/light.sh. Same maths line for line; this is the contract the shader is checked
// against. Header-only. "Up" is +z of the normal's frame.

#include <algorithm>
#include <cmath>

#include <DiaToonShading/LightParams.h>
#include <DiaToonShading/ShadowParams.h>

namespace Dia::ToonShading::Reference
{
    struct ToonVec3 { float x, y, z; };

    constexpr float kToonLightDeg2Rad = 0.017453292519943295f;

    inline ToonVec3 ToonLightSafeNormalize(ToonVec3 v)
    {
        const float len = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
        if (len <= 1e-12f)
        {
            return { 0.0f, 0.0f, 1.0f };
        }
        return { v.x / len, v.y / len, v.z / len };
    }

    inline float ToonRamp(ToonVec3 normal, ToonVec3 lightDir, const LightParams& p)
    {
        const ToonVec3 n = ToonLightSafeNormalize(normal);
        const ToonVec3 l = ToonLightSafeNormalize(lightDir);
        const float d = std::min(std::max(n.x * l.x + n.y * l.y + n.z * l.z, 0.0f), 1.0f);
        const float bands = std::max(std::floor(static_cast<float>(p.bandCount) + 0.5f), 1.0f);
        const float band = std::min(std::floor(d * bands), bands - 1.0f);
        const float q = (band + 0.5f) / bands;
        const float banding = std::min(std::max(p.banding, 0.0f), 1.0f);
        return d * (1.0f - banding) + q * banding;   // exact q at banding 1
    }

    inline ToonVec3 ToonNormalFromGradient(float gx, float gy, float heightScale)
    {
        const ToonVec3 v = { -gx * heightScale, -gy * heightScale, 1.0f };
        const float len = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
        return { v.x / len, v.y / len, v.z / len };
    }

    inline ToonVec3 ToonShadowTint(float lit, const ShadowParams& p)
    {
        const float shade = lit + (1.0f - lit) * p.lift;
        const float t = p.tint * (1.0f - lit);
        return { shade * (1.0f + (p.colourR - 1.0f) * t), shade * (1.0f + (p.colourG - 1.0f) * t), shade * (1.0f + (p.colourB - 1.0f) * t) };
    }

    inline float ToonSlope(ToonVec3 normal, const LightParams& p)
    {
        const ToonVec3 n = ToonLightSafeNormalize(normal);
        const float angle = std::acos(std::min(std::max(n.z, -1.0f), 1.0f));
        const float v = angle / (std::max(p.slopeMax, 1e-4f) * kToonLightDeg2Rad);
        return std::min(std::max(v, 0.0f), 1.0f);
    }
}
