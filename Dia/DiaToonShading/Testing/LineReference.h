#pragma once

// CPU reference of Shaders/toon/lines.sh. Same maths; the shader's fwidth is modelled with finite differences on a
// pixel grid (ToonGridFwidth in InkReference.h). This is the contract the shader is checked against. Header-only.

#include <cmath>

#include <DiaToonShading/LineParams.h>
#include <DiaToonShading/Testing/InkReference.h>

namespace Dia::ToonShading::Reference
{
    constexpr float kToonLineFlatEps = 1e-7f;

    inline float ToonLineCoverage(float distPx, float widthPx, const LineParams& p)
    {
        if (widthPx <= 0.0f)
        {
            return 0.0f;
        }
        const float halfW = 0.5f * widthPx;
        const float s = 0.5f * p.softness;
        return 1.0f - ToonSmoothstep(halfW - s, halfW + s, distPx);
    }

    // nDotL is dot(normal, lightDir); nDotLFwidth its screen-space |dx| + |dy| (the shader's fwidth).
    inline float ToonFormLine(float nDotL, float nDotLFwidth, float widthPx, const LineParams& p)
    {
        const float d = nDotL - p.formLineBias;
        if (nDotLFwidth <= kToonLineFlatEps)
        {
            return 0.0f;
        }
        return ToonLineCoverage(std::fabs(d) / nDotLFwidth, widthPx, p);
    }

    inline float ToonContour(float height, float heightFwidth, float interval, float widthPx, const LineParams& p)
    {
        if (interval <= 0.0f || heightFwidth <= kToonLineFlatEps)
        {
            return 0.0f;
        }
        const float h = height - p.contourOffset;
        const float distH = std::fabs(h - interval * std::floor(h / interval + 0.5f));
        return ToonLineCoverage(distH / heightFwidth, widthPx, p);
    }
}
