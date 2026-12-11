$input v_worldPos, v_normal

// Default flat-lit heightfield material (Feature E): one directional light, ambient + diffuse, a base
// colour. Every number is a uniform (HeightfieldMaterial); no shadow sampling.
//   u_heightBase  = (rgba)
//   u_heightLight = (normalised direction toward the light xyz, ambient)
//   u_heightShade = (diffuse, 0, 0, 0)
#include <bgfx_shader.sh>

uniform vec4 u_heightBase;
uniform vec4 u_heightLight;
uniform vec4 u_heightShade;

void main()
{
    vec3 n = normalize(v_normal);
    float ndl = max(dot(n, u_heightLight.xyz), 0.0);
    float lit = u_heightLight.w + u_heightShade.x * ndl;
    gl_FragColor = vec4(u_heightBase.rgb * lit, u_heightBase.a);
}
