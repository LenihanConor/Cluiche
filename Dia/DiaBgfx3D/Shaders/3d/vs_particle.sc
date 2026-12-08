$input a_position, i_data0, i_data1, i_data2
$output v_texcoord0, v_color0

// Ambient particles vertex shader (Particles task 4). All three shapes are camera-facing quads
// (D3D11 has no point size). Mirrors AmbientParticles::BuildInstances (ParticleInstance, 48 bytes).
//
// Vertex input: a_position = unit-quad corner, x and y in [-0.5, 0.5], centred on the particle.
//
// Instance record = three vec4 lanes, a straight copy:
//   i_data0 = (x, y, z, size)                  render-space centre; size = quad edge (Flake/Puff) or
//                                              width across the streak (Streak), in world units
//   i_data1 = (colour, life01, 0, 0)           colour = RGBA8 word (r bits 0-7 .. a bits 24-31) read
//                                              through floatBitsToUint, same as the sprite shaders
//   i_data2 = (axis xyz, length)               Streak: unit direction + world length; 0 otherwise
//
// Uniforms (vec4):
//   u_particleCamRight = (camera right xyz, 0)
//   u_particleCamUp    = (camera up xyz, 0)
//   u_particleShape    = (shape, 0, 0, 0)      0 Streak, 1 Flake, 2 Puff (fragment shader)
//   u_particleLook     = (ringWidth, softEdge, puffFalloff, alpha)   fragment shader
//   u_particleInk      = (ink rgba, 0..1)                            fragment shader

#include <bgfx_shader.sh>

uniform vec4 u_particleCamRight;
uniform vec4 u_particleCamUp;

vec4 unpackRgba8(float lane)
{
    uint bits = floatBitsToUint(lane);
    return vec4(float(bits & 0xFFu),
                float((bits >> 8u) & 0xFFu),
                float((bits >> 16u) & 0xFFu),
                float((bits >> 24u) & 0xFFu)) * (1.0 / 255.0);
}

void main()
{
    vec3 centre = i_data0.xyz;
    float size  = i_data0.w;
    vec3 axis   = i_data2.xyz;
    float streakLen = i_data2.w;

    float qx = a_position.x;
    float qy = a_position.y;

    vec3 right = u_particleCamRight.xyz;
    vec3 up    = u_particleCamUp.xyz;

    vec3 worldPos = centre + right * (qx * size) + up * (qy * size);
    if (streakLen > 0.0)
    {
        // Streak: long axis along the velocity, width across it, facing the camera
        // (back = cross(right, up) = -forward).
        vec3 back = cross(right, up);
        vec3 across = cross(axis, back);
        float al = max(dot(across, across), 1e-8);
        across = across * (1.0 / sqrt(al));
        worldPos = centre + axis * (qy * streakLen) + across * (qx * size);
    }
    gl_Position = mul(u_viewProj, vec4(worldPos, 1.0));

    v_texcoord0 = vec2(qx * 2.0, qy * 2.0);   // [-1, 1] across the quad
    v_color0 = unpackRgba8(i_data1.x);
}
