$input v_texcoord0

#include <bgfx_shader.sh>

// Test shader: includes every toon/ library file that exists (proves the shader root is an include path).
#include <toon/common.sh>

void main()
{
    float l = toonLuma(vec3(v_texcoord0, 0.5));
    gl_FragColor = vec4(l, l, l, 1.0);
}
