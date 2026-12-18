// params.sh - the uniforms and samplers every post effect include reads (DiaBgfx3D Feature D). The CPU twin is
// PackCompositeUniforms in PostProcessStack.cpp (unit tested); keep the two in step. A game pass includes this
// file, then any subset of the effect includes. No look number is a literal in these files: every tunable is a
// uniform, only structural constants live in the code.
//
// Sampler stages match PostPassRunner: 0 scene colour, 1 scene depth, 2 prev.
//
// Uniforms (all vec4, set per draw by PostProcessStack::Draw from the clamped CompositeParams):
//   u_depthParams    = (near, far, ortho 0/1, homogeneousDepth 0/1)
//   u_postParams     = (exposure, 0, 0, 0)
//   u_postRect       = viewport rect in scene uv (u0, v0, u1, v1); v0 is the top row. Set per draw, not in the
//                      CompositeParams block. Effects that sample neighbours clamp to it.
//   u_postTilt       = (strength, focusY, bandHalfWidth, maxBlurPx)
//   u_postHaze       = (strength, startDistance, scaleDistance, maxBlend)
//   u_postHazeColour = RGBA 0..1
//   u_postSky        = (enabled 0/1, cloudAmount, cloudScale, cloudDriftSpeed)
//   u_postSky2       = (cloudEdgeInk, depthThreshold, cloudEdgeWidth, 0)
//   u_postSkyHorizon / u_postSkyZenith / u_postSkyCloud = RGBA 0..1
//   u_postSil        = (enabled 0/1, threshold, softness, wobblePx)
//   u_postSil2       = (wobbleHz, 0, 0, 0)
//   u_postSilInk     = RGBA 0..1
//   u_postMisc       = (vignette, timeSeconds, 1/width, 1/height)
SAMPLER2D(s_sceneDepth, 1);
SAMPLER2D(s_prev, 2);

uniform vec4 u_depthParams;
uniform vec4 u_postParams;
uniform vec4 u_postRect;
uniform vec4 u_postTilt;
uniform vec4 u_postHaze;
uniform vec4 u_postHazeColour;
uniform vec4 u_postSky;
uniform vec4 u_postSky2;
uniform vec4 u_postSkyHorizon;
uniform vec4 u_postSkyZenith;
uniform vec4 u_postSkyCloud;
uniform vec4 u_postSil;
uniform vec4 u_postSil2;
uniform vec4 u_postSilInk;
uniform vec4 u_postMisc;

// View-space distance of a stored depth value; the GPU twin of LinearizeDepth in PostProcessStack.cpp.
// depthParams = u_depthParams (near, far, ortho 0/1, homogeneousDepth 0/1). Used by haze.sh and silhouette.sh.
float postLinearDepth(float d, vec4 depthParams)
{
    float n = depthParams.x;
    float f = depthParams.y;
    if (depthParams.z > 0.5)
        return depthParams.w > 0.5 ? n + (d * 0.5 + 0.5) * (f - n) : n + d * (f - n);
    return n * f / (n + (1.0 - d) * (f - n));
}
