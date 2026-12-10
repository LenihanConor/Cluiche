$input v_texcoord0

#include <bgfx_shader.sh>

// ToonShadingTestStage composed shader. Stage-owned (not a library material): it only includes the
// DiaToonShading library. Height field from the foundation noise; its gradient gives a normal that feeds the
// light ramp, slope, hatch, iso-line ink and contours. Every look number arrives in a uniform written by
// ToonShadingRenderModule (no look literals in this file).
#include <toon/common.sh>
#include <toon/noise.sh>
#include <toon/light.sh>
#include <toon/hatch.sh>
#include <toon/ink.sh>
#include <toon/lines.sh>
#include <toon/palette.sh>
#include <toon/grade.sh>
#include <toon/grain.sh>

// Scene inputs:
//   u_toonScene[0] = (frequency, timeOffsetX, timeOffsetY, octaves)
//   u_toonScene[1] = (lacunarity, gain, ridgedMix, hatchThreshold)
uniform vec4 u_toonScene[2];

// Composition inputs (stage-owned layout):
//   u_toonCompose[0] = (lightDir.xyz, heightScale)
//   u_toonCompose[1] = (isoLevel, isoWidthPx, contourInterval, contourWidthPx)
//   u_toonCompose[2] = (hatchSlopeGain, hatchPixelScale, hatchStrength, inkWeight)
//   u_toonCompose[3] = (inkColour.rgb, paperLevel)
uniform vec4 u_toonCompose[4];

// Technique toggles (1 = on): [0] = (ramp, hatch, ink, contours), [1] = (palette, grade, grain, unused).
uniform vec4 u_toonToggles[2];

// Library parameter groups, packed by the library's Pack() helpers (layouts in the *Params.h headers).
uniform vec4 u_toonLight[1];
uniform vec4 u_toonHatch[2];
uniform vec4 u_toonInk[1];
uniform vec4 u_toonLine[1];
uniform vec4 u_toonPalette[2];
uniform vec4 u_toonBandGrade[3];
uniform vec4 u_toonGrain[1];

// Palette colours written by the render module: [0] = primary.rgb, [1] = secondary.rgb, [2] = accent.rgb.
uniform vec4 u_toonPaletteColours[3];

float toonStageHeight(vec2 uv)
{
    vec2 p = uv * u_toonScene[0].x + u_toonScene[0].yz;
    int octaves = int(u_toonScene[0].w);
    float fbm = toonFbm(p, octaves, u_toonScene[1].x, u_toonScene[1].y);
    float ridged = toonRidged(p, octaves, u_toonScene[1].x, u_toonScene[1].y);
    return mix(fbm, ridged, u_toonScene[1].z);
}

void main()
{
    vec2 uv = v_texcoord0;
    vec2 res = u_viewRect.zw;
    // Scene space: uv with x scaled by the aspect ratio, so noise cells are square on screen. One pixel is
    // 1 / res.y in both axes.
    vec2 suv = vec2(uv.x * res.x / res.y, uv.y);
    float e = 1.0 / res.y;

    float h = toonStageHeight(suv);
    float hx = toonStageHeight(suv + vec2(e, 0.0)) - toonStageHeight(suv - vec2(e, 0.0));
    float hy = toonStageHeight(suv + vec2(0.0, e)) - toonStageHeight(suv - vec2(0.0, e));
    vec2 grad = vec2(hx, hy) / (2.0 * e);

    LightParams lp = toonLightParams(u_toonLight[0]);
    HatchParams hp = toonHatchParams(u_toonHatch[0], u_toonHatch[1]);
    InkParams ip = toonInkParams(u_toonInk[0]);
    LineParams lnp = toonLineParams(u_toonLine[0]);
    PaletteParams pp = toonPaletteParams(u_toonPalette[0], u_toonPalette[1]);
    BandGradeParams gp = toonBandGradeParams(u_toonBandGrade[0], u_toonBandGrade[1], u_toonBandGrade[2]);
    GrainParams grp = toonGrainParams(u_toonGrain[0]);

    bool rampOn = toonParamBool(u_toonToggles[0].x);
    bool hatchOn = toonParamBool(u_toonToggles[0].y);
    bool inkOn = toonParamBool(u_toonToggles[0].z);
    bool contoursOn = toonParamBool(u_toonToggles[0].w);
    bool paletteOn = toonParamBool(u_toonToggles[1].x);
    bool gradeOn = toonParamBool(u_toonToggles[1].y);
    bool grainOn = toonParamBool(u_toonToggles[1].z);

    vec3 n = toonNormalFromGradient(grad, u_toonCompose[0].w);
    float ramp = toonRamp(n, u_toonCompose[0].xyz, lp);
    float slope = toonSlope(n, lp);

    // Paper level where the ramp is off; the ramp shades it where on.
    float lit = rampOn ? ramp : u_toonCompose[3].w;
    vec3 col = vec3(lit, lit, lit);

    // Palette: the lit value tints the palette colour chosen by the noise bands; grade then shifts saturation by height.
    if (paletteOn)
    {
        col *= toonPaletteSlots(u_toonPaletteColours[0].xyz, u_toonPaletteColours[1].xyz, u_toonPaletteColours[2].xyz, suv, pp);
    }
    if (gradeOn)
    {
        col = toonBandGrade(col, h, col, gp);
    }

    if (hatchOn)
    {
        // Coverage from the dark side of the ramp past hatchThreshold, raised by slope.
        float coverage = clamp((1.0 - lit) - u_toonScene[1].w + u_toonCompose[2].x * slope, 0.0, 1.0);
        vec2 worldUv = uv * res * u_toonCompose[2].y;
        float hatch = toonHatch(worldUv, coverage, lit, u_toonCompose[2].y, hp);
        col *= 1.0 - u_toonCompose[2].z * hatch;
    }

    float ink = 0.0;
    if (inkOn)
    {
        ink = toonIsoInk(h, u_toonCompose[1].x, u_toonCompose[1].y, u_toonCompose[2].w, suv, ip);
    }
    if (contoursOn)
    {
        ink = max(ink, toonContour(h, u_toonCompose[1].z, u_toonCompose[1].w, lnp));
    }
    col = mix(col, u_toonCompose[3].xyz, ink);

    // Grain last, over everything.
    if (grainOn)
    {
        // Screen uv, not suv: per-pixel paper noise needs no aspect fix, and the wider cells keep floor() stable
        // run to run (suv made cells ~2 px and the golden flickered).
        col = toonGrain(col, uv, grp);
    }

    gl_FragColor = vec4(col, 1.0);
}
