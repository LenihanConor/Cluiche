// toon/overlay.sh - masked overlay: lay a colour, tint or emissive glow over a surface where a mask is above a
// threshold, with a soft falloff. Include as #include <toon/overlay.sh>. Inputs are plain colours and values (no
// world vocabulary, TOON-001). The CPU reference in Testing/OverlayReference.h reproduces this maths line for line;
// parameter layout: OverlayParams.h.
//
// Design:
//   effective = mask + biasA * weightA + biasB * weightB     (weights default 0, so bias inputs are inert by default)
//   coverage  = smoothstep(threshold, threshold + falloff, effective); falloff 0 is a hard step (effective >= threshold)
//   amount    = coverage * strength                           (strength defaults 0, so the default is the identity)
//   mode 0 replace : mix(base, colour, amount)
//   mode 1 tint    : mix(base, base * colour, amount)         (multiplies toward the colour; can darken, by design)
//   mode 2 emissive: base + max(colour, 0) * amount           (adds; never darkens)
//   any other mode: base unchanged
// With positive weights coverage is monotonic non-decreasing in mask, biasA and biasB.
#ifndef DIA_TOON_OVERLAY_SH
#define DIA_TOON_OVERLAY_SH

#include <toon/params.sh>

#define TOON_OVERLAY_REPLACE  0
#define TOON_OVERLAY_TINT     1
#define TOON_OVERLAY_EMISSIVE 2

struct OverlayParams
{
    float mode;
    float threshold;
    float falloff;
    float strength;
    float weightA;
    float weightB;
};

// Build OverlayParams from the consumer's `uniform vec4 u_toonOverlay[2];` (layout in OverlayParams.h):
//   OverlayParams p = toonOverlayParams(u_toonOverlay[0], u_toonOverlay[1]);
OverlayParams toonOverlayParams(vec4 slot0, vec4 slot1)
{
    OverlayParams p;
    p.mode      = toonSlotFloat(slot0, 0);
    p.threshold = toonSlotFloat(slot0, 1);
    p.falloff   = toonSlotFloat(slot0, 2);
    p.strength  = toonSlotFloat(slot0, 3);
    p.weightA   = toonSlotFloat(slot1, 0);
    p.weightB   = toonSlotFloat(slot1, 1);
    return p;
}

// Coverage 0..1 of the overlay for a mask and its two bias inputs.
float toonOverlayCoverage(float mask, float biasA, float biasB, OverlayParams p)
{
    float eff = mask + biasA * p.weightA + biasB * p.weightB;
    if (p.falloff <= 1e-6)
    {
        return eff >= p.threshold ? 1.0 : 0.0;
    }
    float x = clamp((eff - p.threshold) / p.falloff, 0.0, 1.0);
    return x * x * (3.0 - 2.0 * x);
}

vec3 toonOverlay(vec3 base, float mask, float biasA, float biasB, vec3 colour, OverlayParams p)
{
    float amount = toonOverlayCoverage(mask, biasA, biasB, p) * p.strength;
    int m = int(floor(p.mode + 0.5));
    if (m == TOON_OVERLAY_REPLACE)
    {
        return mix(base, colour, amount);
    }
    if (m == TOON_OVERLAY_TINT)
    {
        return mix(base, base * colour, amount);
    }
    if (m == TOON_OVERLAY_EMISSIVE)
    {
        return base + max(colour, vec3(0.0, 0.0, 0.0)) * amount;
    }
    return base;
}

#endif // DIA_TOON_OVERLAY_SH
