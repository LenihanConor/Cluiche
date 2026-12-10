#pragma once

// CPU reference of Shaders/toon/ink.sh. Same maths; the shader's fwidth is modelled with finite differences on a
// pixel grid (fwidth ~ |dx| + |dy|). This is the contract the shader is checked against. Header-only.

#include <algorithm>
#include <cmath>
#include <functional>

#include <DiaToonShading/InkParams.h>
#include <DiaToonShading/Testing/NoiseReference.h>

namespace Dia::ToonShading::Reference
{
    constexpr float kToonInkFlatEps = 1e-7f;

    inline float ToonSmoothstep(float e0, float e1, float x)
    {
        const float t = std::min(std::max((x - e0) / (e1 - e0), 0.0f), 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }

    inline float ToonInkCoverage(float distPx, float widthPx, float weight, float noiseU, float noiseV, const InkParams& p)
    {
        const float n = ToonValueNoise(noiseU * p.noiseScale, noiseV * p.noiseScale);
        const float w = widthPx * weight * (1.0f + p.widthVariation * (2.0f * n - 1.0f));
        if (w <= 0.0f)
        {
            return 0.0f;
        }
        const float halfW = 0.5f * w;
        const float s = 0.5f * p.softness;
        return 1.0f - ToonSmoothstep(halfW - s, halfW + s, distPx);
    }

    // fieldFwidth is the screen-space |dx| + |dy| of the field (the shader's fwidth(field)).
    inline float ToonIsoInk(float field, float fieldFwidth, float level, float widthPx, float weight,
                            float noiseU, float noiseV, const InkParams& p)
    {
        if (fieldFwidth <= kToonInkFlatEps)
        {
            return 0.0f;
        }
        const float distPx = std::fabs(field - level) / fieldFwidth;
        return ToonInkCoverage(distPx, widthPx, weight, noiseU, noiseV, p);
    }

    inline float ToonEdgeInk(float margin, float marginFwidth, float widthPx, float weight,
                             float noiseU, float noiseV, const InkParams& p)
    {
        if (marginFwidth <= kToonInkFlatEps || margin >= p.edgeThreshold)
        {
            return 0.0f;
        }
        const float distPx = std::max(margin, 0.0f) / marginFwidth;
        return ToonInkCoverage(distPx, widthPx, weight, noiseU, noiseV, p);
    }

    // finite-difference fwidth of f at pixel (x, y)
    inline float ToonGridFwidth(const std::function<float(float, float)>& f, float x, float y)
    {
        const float c = f(x, y);
        return std::fabs(f(x + 1.0f, y) - c) + std::fabs(f(x, y + 1.0f) - c);
    }
}
