$input v_texcoord0

#include <bgfx_shader.sh>

// Composite: outputs its "prev" input scaled by exposure (unchanged at the default 1.0) (for the first enabled pass, prev is the
// scene colour). Stage numbers match PostPassRunner: 0 scene colour, 1 scene depth, 2 prev.
SAMPLER2D(s_prev, 2);

// x = exposure (PostCompositeParams, pushed by the application each frame; default 1.0 = unchanged).
uniform vec4 u_postParams;

void main()
{
    vec4 c = texture2D(s_prev, v_texcoord0);
    gl_FragColor = vec4(c.rgb * u_postParams.x, c.a);
}
