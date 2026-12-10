$input v_texcoord0

#include <bgfx_shader.sh>

// Cook-check fragment shader for toon/ink.sh (goldens are Ink and Lines Task 4). R = iso ink on v_texcoord0.y,
// G = edge ink on v_texcoord0.x. u_toonInkCfg = level, widthPx, weight.
#include <toon/common.sh>
#include <toon/ink.sh>

uniform vec4 u_toonInk[1];
uniform vec4 u_toonInkCfg;

void main()
{
    InkParams p = toonInkParams(u_toonInk[0]);
    float iso = toonIsoInk(v_texcoord0.y, u_toonInkCfg.x, u_toonInkCfg.y, u_toonInkCfg.z, v_texcoord0, p);
    float edge = toonEdgeInk(v_texcoord0.x, u_toonInkCfg.y, u_toonInkCfg.z, v_texcoord0, p);
    gl_FragColor = vec4(iso, edge, 0.0, 1.0);
}
