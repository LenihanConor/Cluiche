// toon/grade.sh - band grade and grade cross-fade. Include as #include <toon/grade.sh>. Inputs are plain colours and
// values (no world vocabulary, TOON-001). The CPU reference in Testing/GradeReference.h reproduces this maths line for
// line; parameter layouts: BandGradeParams.h, GradePresetsParams.h.
//
// Band grade (toonBandGrade): a saturation change that depends on which band a scalar `value` falls in, plus a blend
// toward a "bare" colour.
//   step_i = toonBandStep(value, threshold_i, width)   smoothstep centred on the threshold, width 0 is a hard step
//   change = sat0 * step0 + (sat1 - sat0) * step1 + (sat2 - sat1) * step2 + (sat3 - sat2) * step3
//            (so inside band k the change is sat_k, below threshold0 it is 0, and it is continuous across thresholds)
//   graded = toonSaturate(base, change)
//   bare   = toonBandStep(value, bareThreshold, width) * bareStrength
//   result = mix(graded, bare colour, bare)           (bareStrength defaults 0, so the default is the identity)
// Thresholds should ascend; the changes are applied additively in the order given.
//
// Grade cross-fade (toonGradeCrossFade): four grade presets (blend mode, colour, strength) mixed by weights.
//   preset_i(base) = mix(base, blend_i(base, colour_i), strength_i)     blend: 0 screen, 1 multiply
//   result = base + sum_i (preset_i(base) - base) * weight_i
// Weights are used as given, NOT normalised: they summing below 1 gives a partial grade, above 1 over-applies.
// Strengths default 0, so the default is the identity.
#ifndef DIA_TOON_GRADE_SH
#define DIA_TOON_GRADE_SH

#include <toon/params.sh>
#include <toon/colour.sh>

#define TOON_GRADE_SCREEN   0
#define TOON_GRADE_MULTIPLY 1

struct BandGradeParams
{
    float threshold0;
    float threshold1;
    float threshold2;
    float threshold3;
    float sat0;
    float sat1;
    float sat2;
    float sat3;
    float width;
    float bareThreshold;
    float bareStrength;
};

// Build BandGradeParams from the consumer's `uniform vec4 u_toonBandGrade[3];` (layout in BandGradeParams.h).
BandGradeParams toonBandGradeParams(vec4 slot0, vec4 slot1, vec4 slot2)
{
    BandGradeParams p;
    p.threshold0    = toonSlotFloat(slot0, 0);
    p.threshold1    = toonSlotFloat(slot0, 1);
    p.threshold2    = toonSlotFloat(slot0, 2);
    p.threshold3    = toonSlotFloat(slot0, 3);
    p.sat0          = toonSlotFloat(slot1, 0);
    p.sat1          = toonSlotFloat(slot1, 1);
    p.sat2          = toonSlotFloat(slot1, 2);
    p.sat3          = toonSlotFloat(slot1, 3);
    p.width         = toonSlotFloat(slot2, 0);
    p.bareThreshold = toonSlotFloat(slot2, 1);
    p.bareStrength  = toonSlotFloat(slot2, 2);
    return p;
}

// 0 below threshold - width/2, 1 above threshold + width/2, smooth between; width 0 is a hard step (value >= threshold).
float toonBandStep(float value, float threshold, float width)
{
    if (width <= 1e-6)
    {
        return value >= threshold ? 1.0 : 0.0;
    }
    float x = clamp((value - (threshold - 0.5 * width)) / width, 0.0, 1.0);
    return x * x * (3.0 - 2.0 * x);
}

vec3 toonBandGrade(vec3 base, float value, vec3 bare, BandGradeParams p)
{
    float change = p.sat0 * toonBandStep(value, p.threshold0, p.width)
                 + (p.sat1 - p.sat0) * toonBandStep(value, p.threshold1, p.width)
                 + (p.sat2 - p.sat1) * toonBandStep(value, p.threshold2, p.width)
                 + (p.sat3 - p.sat2) * toonBandStep(value, p.threshold3, p.width);
    vec3 graded = toonSaturate(base, change);
    float amount = toonBandStep(value, p.bareThreshold, p.width) * p.bareStrength;
    return mix(graded, bare, amount);
}

struct GradePresetsParams
{
    float mode0;
    float mode1;
    float mode2;
    float mode3;
    vec3  colour0;
    vec3  colour1;
    vec3  colour2;
    vec3  colour3;
    float strength0;
    float strength1;
    float strength2;
    float strength3;
};

// Build GradePresetsParams from the consumer's `uniform vec4 u_toonGradePresets[5];` (layout in GradePresetsParams.h).
GradePresetsParams toonGradePresetsParams(vec4 s0, vec4 s1, vec4 s2, vec4 s3, vec4 modes)
{
    GradePresetsParams p;
    p.colour0   = s0.xyz;
    p.colour1   = s1.xyz;
    p.colour2   = s2.xyz;
    p.colour3   = s3.xyz;
    p.strength0 = toonSlotFloat(s0, 3);
    p.strength1 = toonSlotFloat(s1, 3);
    p.strength2 = toonSlotFloat(s2, 3);
    p.strength3 = toonSlotFloat(s3, 3);
    p.mode0     = toonSlotFloat(modes, 0);
    p.mode1     = toonSlotFloat(modes, 1);
    p.mode2     = toonSlotFloat(modes, 2);
    p.mode3     = toonSlotFloat(modes, 3);
    return p;
}

// One grade preset applied to base: mix(base, blend(base, colour), strength). An unknown mode returns base.
vec3 toonGradePreset(vec3 base, float mode, vec3 colour, float strength)
{
    int m = int(floor(mode + 0.5));
    if (m == TOON_GRADE_SCREEN)
    {
        return mix(base, toonBlendScreen(base, colour), strength);
    }
    if (m == TOON_GRADE_MULTIPLY)
    {
        return mix(base, toonBlendMultiply(base, colour), strength);
    }
    return base;
}

vec3 toonGradeCrossFade(vec3 base, vec4 weights, GradePresetsParams p)
{
    vec3 r = base;
    r += (toonGradePreset(base, p.mode0, p.colour0, p.strength0) - base) * weights.x;
    r += (toonGradePreset(base, p.mode1, p.colour1, p.strength1) - base) * weights.y;
    r += (toonGradePreset(base, p.mode2, p.colour2, p.strength2) - base) * weights.z;
    r += (toonGradePreset(base, p.mode3, p.colour3, p.strength3) - base) * weights.w;
    return r;
}

#endif // DIA_TOON_GRADE_SH
