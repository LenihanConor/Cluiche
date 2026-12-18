$input v_texcoord0

#include <bgfx_shader.sh>

// Test fragment shader for toon/palette.sh (cook check and the Colour and Surface goldens). Splits the uv square
// between three fixed colours. u_toonPaletteCfg.x = uv units across the uv square.
#include <toon/common.sh>
#include <toon/palette.sh>

uniform vec4 u_toonPalette[2];
uniform vec4 u_toonPaletteCfg;
uniform vec4 u_toonPaletteColours[3];

void main()
{
    PaletteParams p = toonPaletteParams(u_toonPalette[0], u_toonPalette[1]);
    vec3 c = toonPaletteSlots(u_toonPaletteColours[0].xyz, u_toonPaletteColours[1].xyz, u_toonPaletteColours[2].xyz,
                              v_texcoord0.xy * u_toonPaletteCfg.x, p);
    gl_FragColor = vec4(c, 1.0);
}
