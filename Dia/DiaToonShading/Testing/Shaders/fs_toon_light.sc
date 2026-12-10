$input v_texcoord0

#include <bgfx_shader.sh>

// Test fragment shader for toon/light.sh (cook check and the Light and Hatch goldens). Shades a hemisphere filling the
// uv square with toonRamp. u_toonLightCfg = xyz light direction, w mode (0 = ramp shade, 1 = slope factor as grey,
// 2 = gradient normal of a linear ramp, as colour).
#include <toon/common.sh>
#include <toon/light.sh>

uniform vec4 u_toonLight[1];
uniform vec4 u_toonLightCfg;

void main()
{
    LightParams p = toonLightParams(u_toonLight[0]);
    vec2 c = (v_texcoord0.xy - vec2(0.5, 0.5)) * 2.0;
    float r2 = dot(c, c);
    vec3 n = vec3(c, sqrt(max(1.0 - r2, 0.0)));
    float v;
    if (u_toonLightCfg.w < 0.5)
    {
        v = toonRamp(n, u_toonLightCfg.xyz, p);
    }
    else if (u_toonLightCfg.w < 1.5)
    {
        v = toonSlope(n, p);
    }
    else
    {
        n = toonNormalFromGradient(c, 1.0);
        gl_FragColor = vec4(n * 0.5 + vec3(0.5, 0.5, 0.5), 1.0);
        return;
    }
    gl_FragColor = vec4(v, v, v, 1.0);
}
