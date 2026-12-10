$input v_texcoord0

#include <bgfx_shader.sh>

// Test fragment shader for toon/ink.sh (cook check and the Ink and Lines goldens). Ink colour over paper colour.
// u_toonInkCfg = x level, y widthPx, z weight, w mode (0 = iso ink on a tilted linear ramp, two levels around the
// configured one; 1 = edge ink on a ring margin field, abs(distance from centre - 0.3)).
#include <toon/common.sh>
#include <toon/ink.sh>

uniform vec4 u_toonInk[1];
uniform vec4 u_toonInkCfg;

void main()
{
    InkParams p = toonInkParams(u_toonInk[0]);
    vec2 uv = v_texcoord0.xy;
    float ink;
    if (u_toonInkCfg.w < 0.5)
    {
        float field = 0.6 * uv.x + 0.8 * uv.y;
        float a = toonIsoInk(field, u_toonInkCfg.x - 0.2, u_toonInkCfg.y, u_toonInkCfg.z, uv, p);
        float b = toonIsoInk(field, u_toonInkCfg.x + 0.2, u_toonInkCfg.y, u_toonInkCfg.z, uv, p);
        ink = max(a, b);
    }
    else
    {
        float margin = abs(length(uv - vec2(0.5, 0.5)) - 0.3);
        ink = toonEdgeInk(margin, u_toonInkCfg.y, u_toonInkCfg.z, uv, p);
    }
    vec3 paper = vec3(0.9, 0.85, 0.75);
    vec3 inkCol = vec3(0.1, 0.08, 0.1);
    gl_FragColor = vec4(mix(paper, inkCol, ink), 1.0);
}
