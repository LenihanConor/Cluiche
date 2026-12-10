// toon/ink.sh - constant pixel width ink drawn from fields (iso-line and edge). Include as #include <toon/ink.sh>.
// Fragment shader only: derivatives (fwidth) of the field or margin are taken inside, so the field must be continuous
// across the surface (linear-filtered). Returns ink coverage in [0, 1]; the consumer mixes the ink colour by it.
// The CPU reference in Testing/InkReference.h reproduces this maths; parameter layout: InkParams.h. No world vocabulary.
#ifndef DIA_TOON_INK_SH
#define DIA_TOON_INK_SH

#include <toon/noise.sh>
#include <toon/params.sh>

// Derivative magnitudes at or below this count as a flat field: no ink (no false lines).
#define TOON_INK_FLAT_EPS 1e-7

struct InkParams
{
    float widthVariation;
    float noiseScale;
    float edgeThreshold;
    float softness;
};

// Build InkParams from slot 0 of the consumer's `uniform vec4 u_toonInk[1];` (layout in InkParams.h):
//   InkParams p = toonInkParams(u_toonInk[0]);
InkParams toonInkParams(vec4 slot0)
{
    InkParams p;
    p.widthVariation = toonSlotFloat(slot0, 0);
    p.noiseScale     = toonSlotFloat(slot0, 1);
    p.edgeThreshold  = toonSlotFloat(slot0, 2);
    p.softness       = toonSlotFloat(slot0, 3);
    return p;
}

// Coverage of a line of base width widthPx * weight (noise varied), at distPx pixels from the line centre.
// The antialias ramp is centred on the half width, so the integrated coverage across the line equals its width.
float toonInkCoverage(float distPx, float widthPx, float weight, vec2 noiseUv, InkParams p)
{
    float n = toonValueNoise(noiseUv * p.noiseScale);
    float w = widthPx * weight * (1.0 + p.widthVariation * (2.0 * n - 1.0));
    if (w <= 0.0)
    {
        return 0.0;
    }
    float halfW = 0.5 * w;
    float s = 0.5 * p.softness;
    return 1.0 - smoothstep(halfW - s, halfW + s, distPx);
}

// Line where `field` crosses `level`, widthPx wide on screen at any zoom or tilt. Flat field gives exactly 0.
float toonIsoInk(float field, float level, float widthPx, float weight, vec2 noiseUv, InkParams p)
{
    float fw = fwidth(field);
    if (fw <= TOON_INK_FLAT_EPS)
    {
        return 0.0;
    }
    float distPx = abs(field - level) / fw;
    return toonInkCoverage(distPx, widthPx, weight, noiseUv, p);
}

// Line where `margin` approaches 0 (at and below 0 is full ink), only where margin < p.edgeThreshold. Flat margin gives 0.
float toonEdgeInk(float margin, float widthPx, float weight, vec2 noiseUv, InkParams p)
{
    float fw = fwidth(margin);
    if (fw <= TOON_INK_FLAT_EPS || margin >= p.edgeThreshold)
    {
        return 0.0;
    }
    float distPx = max(margin, 0.0) / fw;
    return toonInkCoverage(distPx, widthPx, weight, noiseUv, p);
}

#endif // DIA_TOON_INK_SH
