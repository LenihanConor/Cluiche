$input v_texcoord0

#include <bgfx_shader.sh>

// Read-back probe for toon/noise.sh. Output is a w x 4 target: column = point index (u_toonProbePts[i].xy),
// row = function (0 hash, 1 value noise, 2 fbm, 3 ridged). The value in [0,1] is written as a 24 bit integer
// in R (low byte), G, B so the CPU can compare at 1e-4 through an RGBA8 target. u_toonProbeCfg = octaves, lacunarity, gain.
#include <toon/common.sh>
#include <toon/noise.sh>

uniform vec4 u_toonProbePts[16];
uniform vec4 u_toonProbeCfg;

void main()
{
    int col = int(gl_FragCoord.x);
    int row = int(gl_FragCoord.y);
    vec2 p = u_toonProbePts[col].xy;
    int octaves = int(u_toonProbeCfg.x + 0.5);
    float v = 0.0;
    if (row == 0)      { v = toonHash(p); }
    else if (row == 1) { v = toonValueNoise(p); }
    else if (row == 2) { v = toonFbm(p, octaves, u_toonProbeCfg.y, u_toonProbeCfg.z); }
    else               { v = toonRidged(p, octaves, u_toonProbeCfg.y, u_toonProbeCfg.z); }
    uint q = uint(clamp(v, 0.0, 1.0) * 16777215.0 + 0.5);
    gl_FragColor = vec4(float(q & 255u), float((q >> 8) & 255u), float((q >> 16) & 255u), 255.0) / 255.0;
}
