$input v_texcoord0

#include <bgfx_shader.sh>

// Read-back probe for the fixed uniform layout (toon/params.sh). Output is an 8 x 2 target: column = slot * 4 + component
// of u_toonParams[2]. Row 0 = toonSlotFloat, row 1 = decoded (component 3 of slot 0 through toonParamBool, the other
// components through toonParamInt). Values are /16 then written as a 24 bit integer in RGB (see fs_toon_probe.sc).
#include <toon/common.sh>
#include <toon/params.sh>

uniform vec4 u_toonParams[2];

void main()
{
    int col = int(gl_FragCoord.x);
    int row = int(gl_FragCoord.y);
    int slot = col / 4;
    int comp = col - slot * 4;
    float raw = 0.0;
    if (slot == 0) { raw = toonSlotFloat(u_toonParams[0], comp); }
    else           { raw = toonSlotFloat(u_toonParams[1], comp); }
    float v = raw;
    if (row == 1)
    {
        if (slot == 0 && comp == 3) { v = toonParamBool(raw) ? 1.0 : 0.0; }
        else                        { v = float(toonParamInt(raw)); }
    }
    uint q = uint(clamp(v / 16.0, 0.0, 1.0) * 16777215.0 + 0.5);
    gl_FragColor = vec4(float(q & 255u), float((q >> 8) & 255u), float((q >> 16) & 255u), 255.0) / 255.0;
}
