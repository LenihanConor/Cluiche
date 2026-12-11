$input v_texcoord0

#include <bgfx_shader.sh>

// Test fragment shader for toonShadowTint (toon/light.sh; cook check and the shadow golden). The uv x axis is the light
// value `lit` (0 dark .. 1 lit); the output is the colour multiplier toonShadowTint returns.
#include <toon/common.sh>
#include <toon/light.sh>

uniform vec4 u_toonShadow[2];

void main()
{
    ShadowParams p = toonShadowParams(u_toonShadow[0], u_toonShadow[1]);
    gl_FragColor = vec4(toonShadowTint(v_texcoord0.x, p), 1.0);
}
