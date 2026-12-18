$input v_texcoord0

#include <bgfx_shader.sh>

// Test fragment shader for toon/boil.sh (cook check and the Ink and Lines golden). Iso ink on a vertical ramp whose
// field coordinate has the boil offset added, so the lines wobble with the boil frame. Ink colour over paper colour.
// u_toonBoilCfg = x boil frame, y widthPx, z level.
#include <toon/common.sh>
#include <toon/ink.sh>
#include <toon/boil.sh>

uniform vec4 u_toonBoil[1];
uniform vec4 u_toonBoilCfg;
uniform vec4 u_toonInk[1];

void main()
{
    BoilParams b = toonBoilParams(u_toonBoil[0]);
    InkParams p = toonInkParams(u_toonInk[0]);
    vec2 uv = v_texcoord0.xy;
    vec2 o = toonBoilOffset(uv, u_toonBoilCfg.x, b);
    vec2 q = uv + o;
    float a = toonIsoInk(q.y, u_toonBoilCfg.z - 0.2, u_toonBoilCfg.y, 1.0, q, p);
    float c = toonIsoInk(q.y, u_toonBoilCfg.z + 0.2, u_toonBoilCfg.y, 1.0, q, p);
    float ink = max(a, c);
    vec3 paper = vec3(0.9, 0.85, 0.75);
    vec3 inkCol = vec3(0.1, 0.08, 0.1);
    gl_FragColor = vec4(mix(paper, inkCol, ink), 1.0);
}
