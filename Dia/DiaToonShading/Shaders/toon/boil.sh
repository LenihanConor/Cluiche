// toon/boil.sh - frame-stepped wobble for line-noise coordinates. Include as #include <toon/boil.sh>.
// The consumer adds the returned offset to the noise coordinates it feeds the ink and line functions, and steps
// boilFrame itself (for example at 12 Hz). Pure function, no uniforms read; deterministic on dx11, dx12 and vulkan.
// The CPU reference in Testing/BoilReference.h reproduces this maths; parameter layout: BoilParams.h. No world vocabulary.
#ifndef DIA_TOON_BOIL_SH
#define DIA_TOON_BOIL_SH

#include <toon/noise.sh>
#include <toon/params.sh>

struct BoilParams
{
    float on;
    float amplitude;
    float frequency;
};

// Build BoilParams from slot 0 of the consumer's `uniform vec4 u_toonBoil[1];` (layout in BoilParams.h):
//   BoilParams p = toonBoilParams(u_toonBoil[0]);
BoilParams toonBoilParams(vec4 slot0)
{
    BoilParams p;
    p.on        = toonParamBool(toonSlotFloat(slot0, 0)) ? 1.0 : 0.0;
    p.amplitude = toonSlotFloat(slot0, 1);
    p.frequency = toonSlotFloat(slot0, 2);
    return p;
}

// Offset in [-amplitude, amplitude] per axis. Constant within a frame (only floor(boilFrame) is used), different
// between frames, and exactly vec2(0) when p.on == 0.
vec2 toonBoilOffset(vec2 uv, float boilFrame, BoilParams p)
{
    if (p.on < 0.5)
    {
        return vec2(0.0, 0.0);
    }
    float f = floor(boilFrame);
    vec2 q = uv * p.frequency;
    float nx = toonValueNoise(q + vec2(f * 37.1, f * 11.3));
    float ny = toonValueNoise(q + vec2(f * 17.9 + 53.7, f * 29.3 + 7.1));
    return (vec2(nx, ny) * 2.0 - 1.0) * p.amplitude;
}

#endif // DIA_TOON_BOIL_SH
