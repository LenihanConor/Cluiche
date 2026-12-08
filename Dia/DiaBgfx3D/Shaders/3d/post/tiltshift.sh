// tiltshift.sh - tilt-shift blur include (DiaBgfx3D Feature D). Requires params.sh (reads s_prev).
// tilt = u_postTilt (strength, focusY, bandHalfWidth, maxBlurPx), texel = (1/width, 1/height).
// Off (strength <= 0) returns the colour unchanged.
vec4 postTiltShift(vec4 c, vec2 uv, vec4 tilt, vec2 texel)
{
    if (tilt.x <= 0.0)
        return c;
    // TODO task 2: blur c by distance of uv.y from tilt.y outside the band (tilt.z), up to tilt.w pixels, scaled by tilt.x.
    return c;
}
