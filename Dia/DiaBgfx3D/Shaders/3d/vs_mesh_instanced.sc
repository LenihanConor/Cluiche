$input a_position, a_normal, a_tangent, a_texcoord0, a_color0, i_data0, i_data1
$output v_worldPos, v_normal, v_texcoord0, v_color0, v_shadowCoord, v_tangent, v_bitangent

// Instanced Meshes vertex shader (Feature G). Instanced twin of vs_mesh.sc: same attributes, same varyings
// and the same fragment shader (fs_mesh.sc), so lit pixels match a non-instanced MeshRenderer draw (AC 5,
// proven by the render-vs-render E2E in task 5). Only the world transform and the vertex colour differ.
// Mirrors Dia/DiaBgfx3D/MeshInstanceMath.cpp exactly; change them together. u_model is NOT used.
//
// Instance record (MeshInstance, 32 bytes) = two vec4 lanes (16 B each), a straight copy:
//   i_data0 = (x, y, z, scale)                 world position, uniform scale
//   i_data1 = (yaw, tint, variant|flags<<16, reserved)
//             yaw is a float (radians about +Y). tint is an RGBA8 word, variant|flags and reserved are
//             raw words; words are read with floatBitsToUint (as in vs_sprite_instanced.sc).
//   RGBA8 word: r = bits 0-7, g = 8-15, b = 16-23, a = 24-31 (ABGR as a little-endian uint32).
//
// model = T(x,y,z) * Ry(yaw) * S(scale), Ry right-handed about +Y: x' = x*cos + z*sin, z' = -x*sin + z*cos.
// Normals and tangents rotate by yaw only (uniform scale) and are normalised.
// v_color0 = a_color0 * unpacked tint (per channel, alpha included). The variant is NOT read here: the
// renderer resolves the variant colour table to the per-instance tint on the CPU before upload (task 3),
// keeping this shader free of table lookups.

#include <bgfx_shader.sh>

uniform mat4 u_lightViewProj;

vec4 unpackRgba8(float lane)
{
    uint bits = floatBitsToUint(lane);
    return vec4(float(bits & 0xFFu),
                float((bits >> 8u) & 0xFFu),
                float((bits >> 16u) & 0xFFu),
                float((bits >> 24u) & 0xFFu)) * (1.0 / 255.0);
}

vec3 rotateYaw(vec3 v, float c, float s)
{
    return vec3(v.x * c + v.z * s, v.y, -v.x * s + v.z * c);
}

void main()
{
    float c = cos(i_data1.x);
    float s = sin(i_data1.x);

    vec3 worldPos3 = i_data0.xyz + rotateYaw(a_position * i_data0.w, c, s);
    vec4 worldPos  = vec4(worldPos3, 1.0);
    gl_Position    = mul(u_viewProj, worldPos);

    v_worldPos    = worldPos3;
    v_normal      = normalize(rotateYaw(a_normal, c, s));
    v_texcoord0   = a_texcoord0;
    v_color0      = a_color0 * unpackRgba8(i_data1.y);
    v_shadowCoord = mul(u_lightViewProj, worldPos);

    vec3 worldTangent  = normalize(rotateYaw(a_tangent.xyz, c, s));
    float bitangentSign = a_tangent.w;
    v_tangent   = worldTangent;
    v_bitangent = cross(v_normal, worldTangent) * bitangentSign;
}
