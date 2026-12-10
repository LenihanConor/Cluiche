$input v_texcoord0

#include <bgfx_shader.sh>

// Cook-check fragment shader for toon/lines.sh (goldens are Ink and Lines Task 4). R = form line on a normal built from
// v_texcoord0, G = contour of v_texcoord0.y. u_toonLineCfg = light dir xyz, w = widthPx; u_toonLineCfg2.x = interval.
#include <toon/common.sh>
#include <toon/lines.sh>

uniform vec4 u_toonLine[1];
uniform vec4 u_toonLineCfg;
uniform vec4 u_toonLineCfg2;

void main()
{
    LineParams p = toonLineParams(u_toonLine[0]);
    vec2 c = v_texcoord0.xy * 2.0 - 1.0;
    vec3 n = vec3(c, sqrt(max(1.0 - dot(c, c), 0.0)));
    float form = toonFormLine(n, normalize(u_toonLineCfg.xyz), u_toonLineCfg.w, p);
    float contour = toonContour(v_texcoord0.y, u_toonLineCfg2.x, u_toonLineCfg.w, p);
    gl_FragColor = vec4(form, contour, 0.0, 1.0);
}
