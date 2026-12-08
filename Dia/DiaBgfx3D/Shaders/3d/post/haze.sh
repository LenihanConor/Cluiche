// haze.sh - aerial haze include (DiaBgfx3D Feature D). Requires params.sh.
// rawDepth = the scene depth sample, depthParams = u_depthParams, haze = u_postHaze, hazeColour = u_postHazeColour.
// Off (strength <= 0) returns the colour unchanged.
vec4 postHaze(vec4 c, float rawDepth, vec4 depthParams, vec4 haze, vec4 hazeColour)
{
    if (haze.x <= 0.0)
        return c;
    // TODO task 3: t = 1 - exp(-max(0, z - haze.y) / haze.z); mix toward hazeColour by clamp(t * haze.x, 0, haze.w); skip sky pixels.
    return c;
}
