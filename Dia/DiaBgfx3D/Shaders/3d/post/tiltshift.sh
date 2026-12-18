// tiltshift.sh - tilt-shift blur include (DiaBgfx3D Feature D). Requires params.sh (reads s_prev).
// tilt = u_postTilt (strength, focusY, bandHalfWidth, maxBlurPx), texel = (1/width, 1/height),
// rect = u_postRect (viewport rect in uv: u0, v0, u1, v1).
// Vertical position is relative to the rect (0 at its top, 1 at its bottom). Inside the band (focusY +- bandHalfWidth)
// the colour is unchanged; outside it the blur radius grows linearly with distance from the band to maxBlurPx
// (scaled by strength) at the farthest rect edge. 16 golden-angle disc taps, each clamped to the rect.
// Off (strength <= 0) returns the colour unchanged.

// Blur amount 0..1 at uv (0 in the band or when off). The silhouette ink fades where it is high.
float postTiltBlurAmount(vec2 uv, vec4 tilt, vec2 texel, vec4 rect)
{
    if (tilt.x <= 0.0)
        return 0.0;
    float rectH = max(rect.w - rect.y, texel.y);
    float v = (uv.y - rect.y) / rectH;
    float dist = max(abs(v - tilt.y) - tilt.z, 0.0);
    float span = max(max(tilt.y, 1.0 - tilt.y) - tilt.z, texel.y);
    return clamp(dist / span, 0.0, 1.0) * clamp(tilt.x, 0.0, 1.0);
}

vec4 postTiltShift(vec4 c, vec2 uv, vec4 tilt, vec2 texel, vec4 rect)
{
    float amount = postTiltBlurAmount(uv, tilt, texel, rect);
    if (amount <= 0.0)
        return c;
    float radius = amount * tilt.w;
    // Taps stay inside the rect, half a texel in so point sampling never reads a neighbour's texel.
    vec2 lo = rect.xy + 0.5 * texel;
    vec2 hi = rect.zw - 0.5 * texel;
    const int kTaps = 16;
    const float kGoldenAngle = 2.39996323;
    vec4 sum = c;
    for (int i = 0; i < kTaps; ++i)
    {
        float r = sqrt((float(i) + 0.5) / float(kTaps));
        float a = float(i) * kGoldenAngle;
        vec2 offs = vec2(cos(a), sin(a)) * r * radius * texel;
        sum += texture2D(s_prev, clamp(uv + offs, lo, hi));
    }
    return sum / float(kTaps + 1);
}
