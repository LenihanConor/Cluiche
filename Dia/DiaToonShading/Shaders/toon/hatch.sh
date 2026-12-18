// toon/hatch.sh - coverage-driven pen hatching with cross-hatch. Include as #include <toon/hatch.sh>.
// Returns ink 0..1 for a world position. Procedural strokes only; every look number is a HatchParams field
// (parameter layout: HatchParams.h). The CPU reference in Testing/HatchReference.h reproduces this maths line for
// line. No world vocabulary.
#ifndef DIA_TOON_HATCH_SH
#define DIA_TOON_HATCH_SH

#include <toon/params.sh>
#include <toon/noise.sh>

// Degrees to radians (a mathematical constant, not a look value).
#define TOON_HATCH_DEG2RAD 0.017453292519943295

struct HatchParams
{
    float shadeGain;
    float noiseAmount;
    float crossHatchThreshold;
    float strokeAngle;
    float crossAngleOffset;
    float spacingMinPx;
    float spacingMaxPx;
};

// Build HatchParams from slots 0 and 1 of the consumer's `uniform vec4 u_toonHatch[2];`:
//   HatchParams p = toonHatchParams(u_toonHatch[0], u_toonHatch[1]);
HatchParams toonHatchParams(vec4 slot0, vec4 slot1)
{
    HatchParams p;
    p.shadeGain           = toonSlotFloat(slot0, 0);
    p.noiseAmount         = toonSlotFloat(slot0, 1);
    p.crossHatchThreshold = toonSlotFloat(slot0, 2);
    p.strokeAngle         = toonSlotFloat(slot0, 3);
    p.crossAngleOffset    = toonSlotFloat(slot1, 0);
    p.spacingMinPx        = toonSlotFloat(slot1, 1);
    p.spacingMaxPx        = toonSlotFloat(slot1, 2);
    return p;
}

// One family of parallel strokes at angleDeg. width = fraction of the spacing that is ink (0..1). spacingWorld is the
// spacing in world units, spacingPx the same in pixels. noiseAmount varies each stroke's width along its length.
float toonHatchStrokes(vec2 worldUv, float angleDeg, float width, float spacingWorld, float spacingPx, float noiseAmount, float seed)
{
    if (width <= 0.0)
    {
        return 0.0;
    }
    if (width >= 1.0)
    {
        return 1.0;
    }
    float a = angleDeg * TOON_HATCH_DEG2RAD;
    float across = (-sin(a) * worldUv.x + cos(a) * worldUv.y) / spacingWorld;
    float along = (cos(a) * worldUv.x + sin(a) * worldUv.y) / spacingWorld;
    float id = floor(across);
    float n = toonValueNoise(vec2(along / 3.0 + seed, id + seed * 0.37));
    float w = clamp(width * (1.0 + (n - 0.5) * 2.0 * clamp(noiseAmount, 0.0, 1.0)), 0.0, 1.0);
    float distPx = abs(across - id - 0.5) * spacingPx;
    return clamp(w * spacingPx * 0.5 - distPx + 0.5, 0.0, 1.0);
}

// One stroke layer (primary + cross) at a fixed spacing; holds the target coverage.
float toonHatchLayer(vec2 worldUv, float target, float spacingWorld, float spacingPx, HatchParams p)
{
    float thr = clamp(p.crossHatchThreshold, 0.0, 0.999);
    float primary = target;
    float crossCov = 0.0;
    if (target > thr)
    {
        primary = thr;
        crossCov = 1.0 - (1.0 - target) / (1.0 - thr);
    }
    float ink1 = toonHatchStrokes(worldUv, p.strokeAngle, primary, spacingWorld, spacingPx, p.noiseAmount, 0.0);
    if (crossCov <= 0.0)
    {
        return ink1;
    }
    float ink2 = toonHatchStrokes(worldUv, p.strokeAngle + p.crossAngleOffset, crossCov, spacingWorld, spacingPx, p.noiseAmount, 57.3);
    return 1.0 - (1.0 - ink1) * (1.0 - ink2);
}

// Ink 0..1. coverage = target ink fraction of the patch; shade 0 dark .. 1 lit shifts it by p.shadeGain; pixelScale =
// world units per pixel. Cross strokes appear only above p.crossHatchThreshold of the target coverage. Spacing steps in
// powers of two of world units as pixelScale changes (pixel spacing stays in [spacingMinPx, max(spacingMaxPx, 2 x
// spacingMinPx)]); the two neighbouring octaves are cross-faded over half the log2 of that range, so nothing pops.
float toonHatch(vec2 worldUv, float coverage, float shade, float pixelScale, HatchParams p)
{
    float target = clamp(coverage + p.shadeGain * (0.5 - shade), 0.0, 1.0);
    float ps = max(pixelScale, 1e-6);
    float lo = max(p.spacingMinPx, 1.0);
    float hi = max(p.spacingMaxPx, 2.0 * lo);
    float h = clamp(0.5 * log2(hi / lo), 1e-3, 1.0);
    float s = log2(ps);
    float k = ceil(s);
    float d = k - s;
    float t = clamp(1.0 - d / h, 0.0, 1.0);
    float weightB = t * t * (3.0 - 2.0 * t);
    float worldA = lo * exp2(-0.5 * h) * exp2(k);
    float pxA = worldA / ps;
    float inkA = toonHatchLayer(worldUv, target, worldA, pxA, p);
    if (weightB <= 0.0)
    {
        return inkA;
    }
    float inkB = toonHatchLayer(worldUv, target, worldA * 2.0, pxA * 2.0, p);
    return inkA + (inkB - inkA) * weightB;
}

#endif // DIA_TOON_HATCH_SH
