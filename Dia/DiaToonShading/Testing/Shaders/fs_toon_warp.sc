$input v_texcoord0

#include <bgfx_shader.sh>

// Test fragment shader for toonWarp (toon/noise.sh; cook check and the warp golden). Warps uv * u_toonWarpCfg[0].x and
// shows the fractional part of the result (R, G), so the warp shows as bent saw-tooth lines.
// u_toonWarpCfg[0] = (scale, strength, octaves, lacunarity), u_toonWarpCfg[1].x = gain.
#include <toon/common.sh>
#include <toon/noise.sh>

uniform vec4 u_toonWarpCfg[2];

void main()
{
    vec2 p = v_texcoord0.xy * u_toonWarpCfg[0].x;
    vec2 w = toonWarp(p, u_toonWarpCfg[0].y, int(u_toonWarpCfg[0].z + 0.5), u_toonWarpCfg[0].w, u_toonWarpCfg[1].x);
    gl_FragColor = vec4(fract(w.x), fract(w.y), 0.0, 1.0);
}
