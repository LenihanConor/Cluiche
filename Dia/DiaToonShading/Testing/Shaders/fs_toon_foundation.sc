$input v_texcoord0

#include <bgfx_shader.sh>

// Test shader: includes every toon/ library file that exists (proves the shader root is an include path)
// and calls every function so the whole include set compiles on all backends.
#include <toon/common.sh>
#include <toon/noise.sh>
#include <toon/colour.sh>
#include <toon/params.sh>

uniform vec4 u_toonParams[2];

void main()
{
    vec2 p = v_texcoord0 * 16.0;
    float n = toonHash(p) + toonValueNoise(p) + toonFbm(p, 4, 2.0, 0.5) + toonRidged(p, 4, 2.0, 0.5);
    n *= 0.25;
    vec3 c = vec3(n, v_texcoord0);
    c = toonSrgbToLinear(c);
    c = toonSaturate(c, 0.1);
    c = toonLightness(c, 0.05);
    c = toonBlendScreen(c, vec3_splat(0.25));
    c = toonBlendMultiply(c, vec3_splat(0.9));
    c = toonLinearToSrgb(c);
    float l = toonLuma(c);
    float s = toonSlotFloat(u_toonParams[0], 0) + toonSlotFloat(u_toonParams[0], 1) + toonSlotFloat(u_toonParams[0], 2);
    if (toonParamBool(toonSlotFloat(u_toonParams[0], 3)))
    {
        c *= s;
    }
    c *= float(toonParamInt(toonSlotFloat(u_toonParams[1], 0))) + toonSlotFloat(u_toonParams[1], 1);
    gl_FragColor = vec4(c * l, 1.0);
}
