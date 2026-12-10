$input v_texcoord0

#include <bgfx_shader.sh>

// ToonShadingTestStage composed shader. Stage-owned (not a library material): it only includes the
// DiaToonShading library. Task 2: height field from the foundation noise, shown as grey levels.
#include <toon/common.sh>
#include <toon/noise.sh>

// Scene inputs, written by ToonShadingRenderModule (no look literals in this file):
//   u_toonScene[0] = (frequency, timeOffsetX, timeOffsetY, octaves)
//   u_toonScene[1] = (lacunarity, gain, ridgedMix, unused)
uniform vec4 u_toonScene[2];

float toonStageHeight(vec2 uv)
{
    vec2 p = uv * u_toonScene[0].x + u_toonScene[0].yz;
    int octaves = int(u_toonScene[0].w);
    float fbm = toonFbm(p, octaves, u_toonScene[1].x, u_toonScene[1].y);
    float ridged = toonRidged(p, octaves, u_toonScene[1].x, u_toonScene[1].y);
    return mix(fbm, ridged, u_toonScene[1].z);
}

void main()
{
    float h = toonStageHeight(v_texcoord0);
    gl_FragColor = vec4(h, h, h, 1.0);
}
