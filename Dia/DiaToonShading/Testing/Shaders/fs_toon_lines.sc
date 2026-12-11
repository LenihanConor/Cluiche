$input v_texcoord0

#include <bgfx_shader.sh>

// Test fragment shader for toon/lines.sh (cook check and the Ink and Lines goldens). Ink colour over paper colour.
// u_toonLineCfg = light dir xyz, w = widthPx; u_toonLineCfg2 = x interval, y mode (0 = form line on a synthetic
// hemisphere normal, 1 = contours of the hemisphere dome height).
#include <toon/common.sh>
#include <toon/lines.sh>

uniform vec4 u_toonLine[1];
uniform vec4 u_toonLineCfg;
uniform vec4 u_toonLineCfg2;

void main()
{
    LineParams p = toonLineParams(u_toonLine[0]);
    vec2 c = (v_texcoord0.xy * 2.0 - 1.0) * 1.1;
    float r2 = dot(c, c);
    float z = sqrt(max(1.0 - r2, 0.0));
    float ink = 0.0;
    if (r2 < 1.0)
    {
        if (u_toonLineCfg2.y < 0.5)
        {
            ink = toonFormLine(vec3(c, z), normalize(u_toonLineCfg.xyz), u_toonLineCfg.w, p);
        }
        else
        {
            ink = toonContour(z, u_toonLineCfg2.x, u_toonLineCfg.w, p);
        }
    }
    vec3 paper = vec3(0.9, 0.85, 0.75);
    vec3 inkCol = vec3(0.1, 0.08, 0.1);
    gl_FragColor = vec4(mix(paper, inkCol, ink), 1.0);
}
