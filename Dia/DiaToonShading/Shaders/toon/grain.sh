// toon/grain.sh - paper grain: a fine static grain at a strength. Include as #include <toon/grain.sh>. Inputs are a
// colour and a screen uv (no world vocabulary, TOON-001). The CPU reference in Testing/GrainReference.h reproduces
// this maths line for line; parameter layout: GrainParams.h.
//
//   q      = screenUv * cellsPerUv + seed          lattice position (one grain cell per lattice cell)
//   n      = toonHash(q) - 0.5                     uniform in [-0.5, 0.5): zero mean
//   result = base + n * strength                   the same offset on all three channels (monochrome grain)
// There is no time input, so the grain is static (same inputs, same output, frame to frame). Strength defaults 0, so the
// default is the identity; the offset is bounded by +/- strength / 2.
#ifndef DIA_TOON_GRAIN_SH
#define DIA_TOON_GRAIN_SH

#include <toon/params.sh>
#include <toon/noise.sh>

struct GrainParams
{
    float strength;
    float cellsPerUv;
    float seed;
};

// Build GrainParams from the consumer's `uniform vec4 u_toonGrain;` (layout in GrainParams.h).
GrainParams toonGrainParams(vec4 slot0)
{
    GrainParams p;
    p.strength   = toonSlotFloat(slot0, 0);
    p.cellsPerUv = toonSlotFloat(slot0, 1);
    p.seed       = toonSlotFloat(slot0, 2);
    return p;
}

vec3 toonGrain(vec3 base, vec2 screenUv, GrainParams p)
{
    float n = toonHash(screenUv * p.cellsPerUv + vec2(p.seed, p.seed)) - 0.5;
    return base + vec3(n, n, n) * p.strength;
}

#endif // DIA_TOON_GRAIN_SH
