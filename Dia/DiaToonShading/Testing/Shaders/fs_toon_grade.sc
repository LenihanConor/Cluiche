$input v_texcoord0

#include <bgfx_shader.sh>

// Test fragment shader for toon/grade.sh (cook check and the Colour and Surface goldens). The left half of the uv
// square shows toonBandGrade with the uv y axis as the value; the right half shows toonGradeCrossFade with the weights
// swept from preset 0 (top) to preset 1 (bottom). u_toonGradeColours[0] = base (w = view: 0 split halves, 1 band grade
// over the whole square, 2 cross-fade over the whole square), [1] = bare colour.
#include <toon/common.sh>
#include <toon/grade.sh>

uniform vec4 u_toonBandGrade[3];
uniform vec4 u_toonGradePresets[5];
uniform vec4 u_toonGradeColours[2];

void main()
{
    vec3 c;
    float view = u_toonGradeColours[0].w;
    float x = view < 0.5 ? v_texcoord0.x : (view < 1.5 ? 0.0 : 1.0);
    if (x < 0.5)
    {
        BandGradeParams p = toonBandGradeParams(u_toonBandGrade[0], u_toonBandGrade[1], u_toonBandGrade[2]);
        c = toonBandGrade(u_toonGradeColours[0].xyz, v_texcoord0.y, u_toonGradeColours[1].xyz, p);
    }
    else
    {
        GradePresetsParams g = toonGradePresetsParams(u_toonGradePresets[0], u_toonGradePresets[1], u_toonGradePresets[2],
                                                      u_toonGradePresets[3], u_toonGradePresets[4]);
        c = toonGradeCrossFade(u_toonGradeColours[0].xyz, vec4(1.0 - v_texcoord0.y, v_texcoord0.y, 0.0, 0.0), g);
    }
    gl_FragColor = vec4(c, 1.0);
}
