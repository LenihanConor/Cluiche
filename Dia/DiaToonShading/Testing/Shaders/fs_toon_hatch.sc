$input v_texcoord0

#include <bgfx_shader.sh>

// Test fragment shader for toon/hatch.sh (cook check and the Light and Hatch goldens). Hatches the uv square.
// u_toonHatchCfg = x coverage, y shade, z pixelScale (world units per pixel), w world units across the uv square.
#include <toon/common.sh>
#include <toon/hatch.sh>

uniform vec4 u_toonHatch[2];
uniform vec4 u_toonHatchCfg;

void main()
{
    HatchParams p = toonHatchParams(u_toonHatch[0], u_toonHatch[1]);
    float ink = toonHatch(v_texcoord0.xy * u_toonHatchCfg.w, u_toonHatchCfg.x, u_toonHatchCfg.y, u_toonHatchCfg.z, p);
    float v = 1.0 - ink;
    gl_FragColor = vec4(v, v, v, 1.0);
}
