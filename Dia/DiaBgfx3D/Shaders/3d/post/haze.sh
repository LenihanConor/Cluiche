// haze.sh - aerial haze include (DiaBgfx3D Feature D). Requires params.sh.
// rawDepth = the scene depth sample, depthParams = u_depthParams (near, far, ortho, homogeneousDepth),
// haze = u_postHaze (strength, startDistance, scaleDistance, maxBlend), hazeColour = u_postHazeColour,
// skyThreshold = u_postSky2.y (depth at or beyond it is sky and never hazed).
// t = 1 - exp(-max(0, z - start) / scale); colour = mix(colour, hazeColour, clamp(t * strength, 0, maxBlend)).
// Off (strength <= 0) returns the colour unchanged.

// View-space distance of a stored depth value; the GPU twin of LinearizeDepth in PostProcessStack.cpp.
float postLinearDepth(float d, vec4 depthParams)
{
    float n = depthParams.x;
    float f = depthParams.y;
    if (depthParams.z > 0.5)
        return depthParams.w > 0.5 ? n + (d * 0.5 + 0.5) * (f - n) : n + d * (f - n);
    return n * f / (n + (1.0 - d) * (f - n));
}

vec4 postHaze(vec4 c, float rawDepth, vec4 depthParams, vec4 haze, vec4 hazeColour, float skyThreshold)
{
    if (haze.x <= 0.0 || rawDepth >= skyThreshold)
        return c;
    float z = postLinearDepth(rawDepth, depthParams);
    float t = 1.0 - exp(-max(0.0, z - haze.y) / max(haze.z, 0.0001));
    float k = clamp(t * haze.x, 0.0, haze.w);
    return vec4(mix(c.rgb, hazeColour.rgb, k), c.a);
}
