$input v_texcoord0

#include <bgfx_shader.sh>

// Test fragment shader for toon/marks.sh (cook check and the Colour and Surface goldens). Draws one mark id over the
// uv square as ink on white. u_toonMarksCfg = x markId, y density, z pixelScale (world units per pixel),
// w world units across the uv square.
#include <toon/common.sh>
#include <toon/marks.sh>

uniform vec4 u_toonMarks[4];
uniform vec4 u_toonMarksCfg;

void main()
{
    MarkParams p = toonMarkParams(u_toonMarks[0], u_toonMarks[1], u_toonMarks[2], u_toonMarks[3]);
    float m = toonMarks(v_texcoord0.xy * u_toonMarksCfg.w, u_toonMarksCfg.x, u_toonMarksCfg.y, u_toonMarksCfg.z, p);
    float v = 1.0 - m;
    gl_FragColor = vec4(v, v, v, 1.0);
}
