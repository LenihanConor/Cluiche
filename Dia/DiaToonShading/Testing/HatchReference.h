#pragma once

// CPU reference of Shaders/toon/hatch.sh. Same maths line for line; this is the contract the shader is checked
// against. Header-only.

#include <algorithm>
#include <cmath>

#include <DiaToonShading/HatchParams.h>
#include <DiaToonShading/Testing/NoiseReference.h>

namespace Dia::ToonShading::Reference
{
    struct ToonVec2 { float x, y; };

    constexpr float kToonHatchDeg2Rad = 0.017453292519943295f;

    inline float ToonHatchClamp(float v, float lo, float hi) { return std::min(std::max(v, lo), hi); }

    // One family of parallel strokes at angleDeg; width = ink fraction of the spacing.
    inline float ToonHatchStrokes(ToonVec2 uv, float angleDeg, float width, float spacingWorld, float spacingPx,
                                  float noiseAmount, float seed)
    {
        if (width <= 0.0f) return 0.0f;
        if (width >= 1.0f) return 1.0f;
        const float a = angleDeg * kToonHatchDeg2Rad;
        const float across = (-std::sin(a) * uv.x + std::cos(a) * uv.y) / spacingWorld;
        const float along = (std::cos(a) * uv.x + std::sin(a) * uv.y) / spacingWorld;
        const float id = std::floor(across);
        const float n = ToonValueNoise(along / 3.0f + seed, id + seed * 0.37f);
        const float w = ToonHatchClamp(width * (1.0f + (n - 0.5f) * 2.0f * ToonHatchClamp(noiseAmount, 0.0f, 1.0f)), 0.0f, 1.0f);
        const float distPx = std::fabs(across - id - 0.5f) * spacingPx;
        return ToonHatchClamp(w * spacingPx * 0.5f - distPx + 0.5f, 0.0f, 1.0f);
    }

    // The two stroke layers blended at a pixel scale. Spacing steps in powers of two of world units (doubling as the view
    // zooms out, halving as it zooms in) so the pixel spacing stays in [spacingMinPx, max(spacingMaxPx, 2 x spacingMinPx)];
    // the layer pair (A, B = 2 x A) is cross-faded over fadeOctaves before each step so nothing pops. A and B each hold the
    // target coverage, so the blend does too. The fade window is half the log2 of the allowed pixel range.
    struct ToonHatchLod
    {
        float worldA, pxA;   // layer A: spacing in world units and pixels
        float worldB, pxB;   // layer B (twice A's spacing)
        float weightB;       // blend weight of B (A gets 1 - weightB)
        float fadeOctaves;   // width of the cross-fade window in octaves
    };

    inline ToonHatchLod ToonHatchLodAt(float pixelScale, const HatchParams& p)
    {
        const float ps = std::max(pixelScale, 1e-6f);
        const float lo = std::max(p.spacingMinPx, 1.0f);
        const float hi = std::max(p.spacingMaxPx, 2.0f * lo);
        const float h = ToonHatchClamp(0.5f * std::log2(hi / lo), 1e-3f, 1.0f);
        const float s = std::log2(ps);
        const float k = std::ceil(s);
        const float d = k - s;
        const float t = ToonHatchClamp(1.0f - d / h, 0.0f, 1.0f);
        const float worldA = lo * std::exp2(-0.5f * h) * std::exp2(k);
        const float pxA = worldA / ps;
        return { worldA, pxA, worldA * 2.0f, pxA * 2.0f, t * t * (3.0f - 2.0f * t), h };
    }

    // Ink of one stroke layer (primary + cross) holding the target coverage at the given spacing.
    inline float ToonHatchLayer(ToonVec2 uv, float target, float spacingWorld, float spacingPx, const HatchParams& p)
    {
        const float thr = ToonHatchClamp(p.crossHatchThreshold, 0.0f, 0.999f);
        float primary = target;
        float crossCov = 0.0f;
        if (target > thr)
        {
            primary = thr;
            crossCov = 1.0f - (1.0f - target) / (1.0f - thr);
        }
        const float ink1 = ToonHatchStrokes(uv, p.strokeAngle, primary, spacingWorld, spacingPx, p.noiseAmount, 0.0f);
        if (crossCov <= 0.0f) return ink1;
        const float ink2 = ToonHatchStrokes(uv, p.strokeAngle + p.crossAngleOffset, crossCov, spacingWorld, spacingPx, p.noiseAmount, 57.3f);
        return 1.0f - (1.0f - ink1) * (1.0f - ink2);
    }

    inline float ToonHatch(ToonVec2 uv, float coverage, float shade, float pixelScale, const HatchParams& p)
    {
        const float target = ToonHatchClamp(coverage + p.shadeGain * (0.5f - shade), 0.0f, 1.0f);
        const ToonHatchLod lod = ToonHatchLodAt(pixelScale, p);
        const float inkA = ToonHatchLayer(uv, target, lod.worldA, lod.pxA, p);
        if (lod.weightB <= 0.0f) return inkA;
        const float inkB = ToonHatchLayer(uv, target, lod.worldB, lod.pxB, p);
        return inkA + (inkB - inkA) * lod.weightB;
    }

    // Mean ink over a flat width x height pixel patch (pixel centres, world uv = pixel * pixelScale). The ink is the
    // anti-aliased value, so partial pixels count by their area.
    inline float MeasureHatchCoverage(float coverage, float shade, float pixelScale, const HatchParams& p,
                                      int width = 256, int height = 256)
    {
        double sum = 0.0;
        for (int y = 0; y < height; ++y)
        {
            for (int x = 0; x < width; ++x)
            {
                const ToonVec2 uv = { (static_cast<float>(x) + 0.5f) * pixelScale, (static_cast<float>(y) + 0.5f) * pixelScale };
                sum += ToonHatch(uv, coverage, shade, pixelScale, p);
            }
        }
        return static_cast<float>(sum / (static_cast<double>(width) * static_cast<double>(height)));
    }
}
