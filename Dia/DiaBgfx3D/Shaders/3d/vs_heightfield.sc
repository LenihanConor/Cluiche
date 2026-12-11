$input a_position
$output v_worldPos, v_normal

// Default heightfield vertex shader (Feature E): displaces the shared chunk grid by the consumer's
// height texture. a_position.xy is the chunk-local grid position (the vertex buffer holds float2; z is
// not read). See heightfield.sh for the uniforms and the CPU twin.

#include <bgfx_shader.sh>
#include "heightfield.sh"

void main()
{
    vec2 xy = heightfieldWorldXY(a_position.xy);
    vec3 p = heightfieldDisplace(xy);
    gl_Position = mul(u_viewProj, vec4(p, 1.0));
    v_worldPos = p;
    v_normal = heightfieldNormal(xy);
}
