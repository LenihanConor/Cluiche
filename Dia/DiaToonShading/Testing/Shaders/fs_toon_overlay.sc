$input v_texcoord0

#include <bgfx_shader.sh>

// Test fragment shader for toon/overlay.sh (cook check and the Colour and Surface goldens). The uv x axis is the mask,
// the y axis is biasA; biasB is a constant. u_toonOverlayCfg.x = biasB. u_toonOverlayColours[0] = base,
// u_toonOverlayColours[1] = overlay colour.
#include <toon/common.sh>
#include <toon/overlay.sh>

uniform vec4 u_toonOverlay[2];
uniform vec4 u_toonOverlayCfg;
uniform vec4 u_toonOverlayColours[2];

void main()
{
    OverlayParams p = toonOverlayParams(u_toonOverlay[0], u_toonOverlay[1]);
    vec3 c = toonOverlay(u_toonOverlayColours[0].xyz, v_texcoord0.x, v_texcoord0.y, u_toonOverlayCfg.x,
                         u_toonOverlayColours[1].xyz, p);
    gl_FragColor = vec4(c, 1.0);
}
