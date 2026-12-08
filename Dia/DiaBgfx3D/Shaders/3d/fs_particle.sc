$input v_texcoord0, v_color0

// Ambient particles fragment shader: one shader, the shape picked by u_particleShape.x (the draw is
// per kind, so the branch is uniform). No look number is a literal here; see vs_particle.sc for the
// uniform set. uv is in [-1, 1] across the quad.
//   0 Streak: soft thin quad (soft edge across and at both ends)
//   1 Flake : disc with an ink ring of u_particleLook.x of the radius, soft edge u_particleLook.y
//   2 Puff  : radial alpha (1 - r) ^ u_particleLook.z
#include <bgfx_shader.sh>

uniform vec4 u_particleShape;
uniform vec4 u_particleLook;   // ringWidth, softEdge, puffFalloff, alpha
uniform vec4 u_particleInk;

void main()
{
    vec2 uv = v_texcoord0;
    float soft = max(u_particleLook.y, 1e-4);
    float shape = u_particleShape.x;
    vec3 colour = v_color0.rgb;
    float a = 1.0;

    if (shape < 0.5)
    {
        a = (1.0 - smoothstep(1.0 - soft, 1.0, abs(uv.x))) * (1.0 - smoothstep(1.0 - soft, 1.0, abs(uv.y)));
    }
    else if (shape < 1.5)
    {
        float r = length(uv);
        a = 1.0 - smoothstep(1.0 - soft, 1.0, r);
        float ringStart = 1.0 - u_particleLook.x;
        colour = mix(v_color0.rgb, u_particleInk.rgb, smoothstep(ringStart - soft, ringStart, r));
    }
    else
    {
        float r = clamp(length(uv), 0.0, 1.0);
        a = pow(1.0 - r, u_particleLook.z);
    }
    gl_FragColor = vec4(colour, a * v_color0.a * u_particleLook.w);
}
