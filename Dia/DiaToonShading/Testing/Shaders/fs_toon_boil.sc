$input v_texcoord0

#include <bgfx_shader.sh>

// Cook-check fragment shader for toon/boil.sh. RG = boil offset of v_texcoord0 remapped to [0, 1] by the amplitude.
// u_toonBoilCfg.x = boil frame.
#include <toon/common.sh>
#include <toon/boil.sh>

uniform vec4 u_toonBoil[1];
uniform vec4 u_toonBoilCfg;

void main()
{
    BoilParams p = toonBoilParams(u_toonBoil[0]);
    vec2 o = toonBoilOffset(v_texcoord0.xy, u_toonBoilCfg.x, p);
    float a = max(p.amplitude, 1e-6);
    gl_FragColor = vec4(0.5 + 0.5 * o / a, 0.0, 1.0);
}
