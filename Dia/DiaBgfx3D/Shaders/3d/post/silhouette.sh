// silhouette.sh - depth-edge ink silhouette include (DiaBgfx3D Feature D). Requires params.sh and tiltshift.sh
// (the ink fades with postTiltBlurAmount).
// sil = u_postSil (enabled, threshold, softness, wobblePx), sil2 = u_postSil2 (wobbleHz), ink = u_postSilInk,
// texel = (1/width, 1/height), time = seconds, rect = u_postRect, tilt = u_postTilt, skyThreshold = u_postSky2.y.
//
// w = 1/z of a pixel (perspective); for each axis, with w1 and w2 the pixels one step either side:
//   lap = (2w - w1 - w2) / w
// 1/z is linear across any flat surface in screen space, so lap is zero on any plane at any angle (no false lines
// on water or plains); a pixel in front of its neighbours has lap > 0. ink = smoothstep(threshold, threshold +
// softness, lap), the maximum of the horizontal and vertical axes. Sky texels (depth >= skyThreshold) count as
// w = 0, and a sky pixel itself is never inked. An axis is skipped where a neighbour would lie outside the rect
// (a clamped neighbour would turn the second difference into a one-sided slope and ink flat ground at the border).
// Orthographic cameras: z is linear in screen space, so w = (far - z) / (far - near) is used instead.
// Wobble: frame = floor(time * wobbleHz); a hash of the frame gives an offset of up to wobblePx on each axis,
// applied to all five samples (bilinear in w, so the ink moves smoothly rather than in whole pixels). Deterministic
// from time alone. wobblePx 0 or wobbleHz 0 means no offset. The ink is scaled by (1 - tilt blur amount).
// Off (enabled < 0.5) returns the colour unchanged.

float postSilHash(float x)
{
    return fract(sin(x * 12.9898) * 43758.5453);
}

// w at one texel centre.
float postSilTexelW(vec2 uv, vec4 depthParams, float skyThreshold)
{
    float d = texture2D(s_sceneDepth, uv).x;
    if (d >= skyThreshold)
        return 0.0;
    float z = postLinearDepth(d, depthParams);
    if (depthParams.z > 0.5)
        return max(depthParams.y - z, 0.0) / max(depthParams.y - depthParams.x, 0.0001);
    return 1.0 / max(z, 0.0001);
}

// Bilinear w at pixel position pp (rect-local pixels; texel i has its centre at i + 0.5), taps clamped to the rect.
float postSilSampleW(vec2 pp, vec4 depthParams, float skyThreshold, vec4 rect, vec2 texel)
{
    vec2 size = (rect.zw - rect.xy) / texel;
    vec2 f = pp - 0.5;
    vec2 i0 = floor(f);
    vec2 fr = f - i0;
    vec2 a = clamp(i0, vec2(0.0, 0.0), size - 1.0);
    vec2 b = clamp(i0 + 1.0, vec2(0.0, 0.0), size - 1.0);
    vec2 o = rect.xy + 0.5 * texel;
    float w00 = postSilTexelW(o + vec2(a.x, a.y) * texel, depthParams, skyThreshold);
    float w10 = postSilTexelW(o + vec2(b.x, a.y) * texel, depthParams, skyThreshold);
    float w01 = postSilTexelW(o + vec2(a.x, b.y) * texel, depthParams, skyThreshold);
    float w11 = postSilTexelW(o + vec2(b.x, b.y) * texel, depthParams, skyThreshold);
    return mix(mix(w00, w10, fr.x), mix(w01, w11, fr.x), fr.y);
}

float postSilInside(vec2 pp, vec2 size)
{
    float e = 0.001; // structural: float slack on the pixel-centre bounds
    return (pp.x >= 0.5 - e && pp.y >= 0.5 - e && pp.x <= size.x - 0.5 + e && pp.y <= size.y - 0.5 + e) ? 1.0 : 0.0;
}

// Ink amount 0..1 along one axis (dir is the unit step), 0 where the axis is skipped.
float postSilAxis(vec2 pp, vec2 dir, float w, vec4 depthParams, float skyThreshold, vec4 rect, vec2 texel, vec2 size,
                  float threshold, float softness)
{
    vec2 p1 = pp - dir;
    vec2 p2 = pp + dir;
    if (postSilInside(p1, size) < 0.5 || postSilInside(p2, size) < 0.5)
        return 0.0;
    float w1 = postSilSampleW(p1, depthParams, skyThreshold, rect, texel);
    float w2 = postSilSampleW(p2, depthParams, skyThreshold, rect, texel);
    float lap = (2.0 * w - w1 - w2) / w;
    return smoothstep(threshold, threshold + max(softness, 0.00001), lap);
}

vec4 postSilhouette(vec4 c, vec2 uv, vec4 depthParams, vec4 sil, vec4 sil2, vec4 ink, vec2 texel, float time,
                    vec4 rect, vec4 tilt, float skyThreshold)
{
    if (sil.x < 0.5)
        return c;
    vec2 size = (rect.zw - rect.xy) / texel;
    vec2 pp = (uv - rect.xy) / texel;
    vec2 off = vec2(0.0, 0.0);
    if (sil.w > 0.0 && sil2.x > 0.0)
    {
        float frame = floor(time * sil2.x);
        off = vec2(postSilHash(frame) * 2.0 - 1.0, postSilHash(frame + 37.7) * 2.0 - 1.0) * sil.w;
    }
    vec2 pw = pp + off;
    float w = postSilSampleW(pw, depthParams, skyThreshold, rect, texel);
    if (w <= 0.0)
        return c;
    float h = postSilAxis(pw, vec2(1.0, 0.0), w, depthParams, skyThreshold, rect, texel, size, sil.y, sil.z);
    float v = postSilAxis(pw, vec2(0.0, 1.0), w, depthParams, skyThreshold, rect, texel, size, sil.y, sil.z);
    float amount = max(h, v) * (1.0 - postTiltBlurAmount(uv, tilt, texel, rect)) * ink.a;
    return vec4(mix(c.rgb, ink.rgb, amount), c.a);
}
