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

// Scene inputs:
//   u_toonScene[0] = (frequency, timeOffsetX, timeOffsetY, octaves)
//   u_toonScene[1] = (lacunarity, gain, ridgedMix, unused)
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
    vec2 e = 1.0 / res;

    float h = toonStageHeight(uv);
    float hx = toonStageHeight(uv + vec2(e.x, 0.0)) - toonStageHeight(uv - vec2(e.x, 0.0));
    float hy = toonStageHeight(uv + vec2(0.0, e.y)) - toonStageHeight(uv - vec2(0.0, e.y));
    vec2 grad = vec2(hx / (2.0 * e.x), hy / (2.0 * e.y));

    LightParams lp = toonLightParams(u_toonLight[0]);
    HatchParams hp = toonHatchParams(u_toonHatch[0], u_toonHatch[1]);
    InkParams ip = toonInkParams(u_toonInk[0]);
    LineParams lnp = toonLineParams(u_toonLine[0]);

    bool rampOn = toonParamBool(u_toonToggles[0].x);
    bool hatchOn = toonParamBool(u_toonToggles[0].y);
    bool inkOn = toonParamBool(u_toonToggles[0].z);
    bool contoursOn = toonParamBool(u_toonToggles[0].w);

    vec3 n = toonNormalFromGradient(grad, u_toonCompose[0].w);
    float ramp = toonRamp(n, u_toonCompose[0].xyz, lp);
    float slope = toonSlope(n, lp);

    // Paper level where the ramp is off; the ramp shades it where on.
    float lit = rampOn ? ramp : u_toonCompose[3].w;
    vec3 col = vec3(lit, lit, lit);

    if (hatchOn)
    {
        // Coverage from the dark side of the ramp, raised by slope.
        float coverage = clamp((1.0 - lit) + u_toonCompose[2].x * slope, 0.0, 1.0);
        vec2 worldUv = uv * res * u_toonCompose[2].y;
        float hatch = toonHatch(worldUv, coverage, lit, u_toonCompose[2].y, hp);
        col *= 1.0 - u_toonCompose[2].z * hatch;
    }

    float ink = 0.0;
    if (inkOn)
    {
        ink = toonIsoInk(h, u_toonCompose[1].x, u_toonCompose[1].y, u_toonCompose[2].w, uv, ip);
    }
    if (contoursOn)
    {
        ink = max(ink, toonContour(h, u_toonCompose[1].z, u_toonCompose[1].w, lnp));
    }
    col = mix(col, u_toonCompose[3].xyz, ink);

    gl_FragColor = vec4(col, 1.0);
}
