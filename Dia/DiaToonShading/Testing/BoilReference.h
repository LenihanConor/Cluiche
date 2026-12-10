#pragma once

// CPU reference of Shaders/toon/boil.sh. Same maths, same constants; the contract the shader is checked against.
// Header-only.

#include <cmath>

#include <DiaToonShading/BoilParams.h>
#include <DiaToonShading/Testing/NoiseReference.h>

namespace Dia::ToonShading::Reference
{
    struct ToonVec2 { float x; float y; };

    inline ToonVec2 ToonBoilOffset(float u, float v, float boilFrame, const BoilParams& p)
    {
        if (!p.on)
        {
            return { 0.0f, 0.0f };
        }
        const float f = std::floor(boilFrame);
        const float qx = u * p.frequency, qy = v * p.frequency;
        const float nx = ToonValueNoise(qx + f * 37.1f, qy + f * 11.3f);
        const float ny = ToonValueNoise(qx + f * 17.9f + 53.7f, qy + f * 29.3f + 7.1f);
        return { (nx * 2.0f - 1.0f) * p.amplitude, (ny * 2.0f - 1.0f) * p.amplitude };
    }
}
