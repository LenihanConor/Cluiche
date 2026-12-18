$input v_texcoord0

#include <bgfx_shader.sh>

// Test fragment shader for toonPaletteByValue (toon/palette.sh; cook check and the palette-by-value golden). The uv x
// axis is the value (0..1) split between three fixed colours.
#include <toon/common.sh>
#include <toon/palette.sh>

uniform vec4 u_toonPalette[2];
uniform vec4 u_toonPaletteColours[3];

void main()
{
    PaletteParams p = toonPaletteParams(u_toonPalette[0], u_toonPalette[1]);
    vec3 c = toonPaletteByValue(u_toonPaletteColours[0].xyz, u_toonPaletteColours[1].xyz, u_toonPaletteColours[2].xyz,
                                v_texcoord0.x, p);
    gl_FragColor = vec4(c, 1.0);
}
