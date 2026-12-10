$input v_texcoord0

#include <bgfx_shader.sh>

// Test fragment shader for toon/grain.sh (cook check and the Colour and Surface goldens). Grains a flat base colour
// across the uv square. u_toonGrainColour.xyz = base colour.
#include <toon/common.sh>
#include <toon/grain.sh>

uniform vec4 u_toonGrain;
uniform vec4 u_toonGrainColour;

void main()
{
    GrainParams p = toonGrainParams(u_toonGrain);
    vec3 c = toonGrain(u_toonGrainColour.xyz, v_texcoord0.xy, p);
    gl_FragColor = vec4(c, 1.0);
}
