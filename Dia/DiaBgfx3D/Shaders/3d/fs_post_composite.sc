$input v_texcoord0

#include <bgfx_shader.sh>

// Identity composite: outputs its "prev" input unchanged (for the first enabled pass, prev is the
// scene colour). Stage numbers match PostPassRunner: 0 scene colour, 1 scene depth, 2 prev.
SAMPLER2D(s_prev, 2);

void main()
{
    gl_FragColor = texture2D(s_prev, v_texcoord0);
}
