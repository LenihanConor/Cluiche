// toon/palette.sh - palette slots: split a surface between primary, secondary and accent colours by two noise bands.
// Include as #include <toon/palette.sh>. Inputs are plain colours and a noise uv (no world vocabulary). The CPU
// reference in Testing/PaletteReference.h reproduces this maths line for line; parameter layout: PaletteParams.h.
#ifndef DIA_TOON_PALETTE_SH
#define DIA_TOON_PALETTE_SH

#include <toon/params.sh>
#include <toon/noise.sh>

struct PaletteParams
{
    float noiseScale;
    float secondaryThreshold;
    float accentThreshold;
    float edgeSoftness;
    float seed;
};

// Build PaletteParams from the consumer's `uniform vec4 u_toonPalette[2];` (layout in PaletteParams.h):
//   PaletteParams p = toonPaletteParams(u_toonPalette[0], u_toonPalette[1]);
PaletteParams toonPaletteParams(vec4 slot0, vec4 slot1)
{
    PaletteParams p;
    p.noiseScale         = toonSlotFloat(slot0, 0);
    p.secondaryThreshold = toonSlotFloat(slot0, 1);
    p.accentThreshold    = toonSlotFloat(slot0, 2);
    p.edgeSoftness       = toonSlotFloat(slot0, 3);
    p.seed               = toonSlotFloat(slot1, 0);
    return p;
}

// 1 where the noise value n is at or above threshold t, ramping over `soft` (0 = hard edge). Never 1 for t = 1.
float toonPaletteBand(float n, float t, float soft)
{
    if (soft <= 1e-6)
    {
        return n >= t ? 1.0 : 0.0;
    }
    float x = clamp((n - t) / soft, 0.0, 1.0);
    return x * x * (3.0 - 2.0 * x);
}

// Primary colour, with secondary where band A (value noise) is above secondaryThreshold, then accent where band B
// (value noise of an offset lattice) is above accentThreshold. Accent is laid over secondary. At the default
// thresholds (1) the result is `primary`.
vec3 toonPaletteSlots(vec3 primary, vec3 secondary, vec3 accent, vec2 noiseUv, PaletteParams p)
{
    vec2 q = noiseUv * p.noiseScale + vec2(p.seed, p.seed);
    float nA = toonValueNoise(q);
    float nB = toonValueNoise(q + vec2(31.7, 17.3));
    float sA = toonPaletteBand(nA, p.secondaryThreshold, p.edgeSoftness);
    float sB = toonPaletteBand(nB, p.accentThreshold, p.edgeSoftness);
    vec3 c = mix(primary, secondary, sA);
    return mix(c, accent, sB);
}

// Primary colour, with secondary where the scalar `value` (any caller-chosen input: a height, a slope, a moisture)
// is at or above secondaryThreshold, then accent where it is at or above accentThreshold, with edges blended by
// edgeSoftness (the same bands as toonPaletteSlots). At the default thresholds (1) the result is `primary` for any
// value below 1.
vec3 toonPaletteByValue(vec3 primary, vec3 secondary, vec3 accent, float value, PaletteParams p)
{
    float sA = toonPaletteBand(value, p.secondaryThreshold, p.edgeSoftness);
    float sB = toonPaletteBand(value, p.accentThreshold, p.edgeSoftness);
    vec3 c = mix(primary, secondary, sA);
    return mix(c, accent, sB);
}

#endif // DIA_TOON_PALETTE_SH
