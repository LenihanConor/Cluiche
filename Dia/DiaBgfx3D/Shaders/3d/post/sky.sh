// sky.sh - procedural sky include (DiaBgfx3D Feature D). Requires params.sh.
// depthParams = u_depthParams, sky = u_postSky (enabled, cloudAmount, cloudScale, cloudDriftSpeed),
// sky2 = u_postSky2 (cloudEdgeInk, depthThreshold, cloudEdgeWidth), horizon/zenith/cloud = colours, ink = edge ink colour
// (u_postSilInk), rect = u_postRect, texel = (1/width, 1/height), time = seconds.
// Only pixels with depth >= depthThreshold are painted: a horizon-to-zenith gradient by height inside the viewport
// rect (horizon at the rect bottom, zenith at its top), fBm value-noise cloud bands drifting with time, and a thin
// ink line along the band edges. Perspective only: an orthographic camera (depthParams.z) leaves the colour unchanged.
// Off (enabled < 0.5) returns the colour unchanged.

float postSkyHash(vec2 p)
{
    return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
}

float postSkyValueNoise(vec2 p)
{
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    float a = postSkyHash(i);
    float b = postSkyHash(i + vec2(1.0, 0.0));
    float c = postSkyHash(i + vec2(0.0, 1.0));
    float d = postSkyHash(i + vec2(1.0, 1.0));
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

// 0..1; the amplitudes sum to 1.
float postSkyFbm(vec2 p)
{
    float sum = 0.0;
    float amp = 0.5;
    for (int i = 0; i < 4; ++i)
    {
        sum += amp * postSkyValueNoise(p);
        p = p * 2.0 + vec2(17.0, 31.0);
        amp *= 0.5;
    }
    return sum;
}

vec4 postSky(vec4 c, vec2 uv, float rawDepth, vec4 depthParams, vec4 sky, vec4 sky2, vec4 horizon, vec4 zenith,
             vec4 cloud, vec4 ink, vec4 rect, vec2 texel, float time)
{
    if (sky.x < 0.5 || depthParams.z > 0.5 || rawDepth < sky2.y)
        return c;
    float rectW = max(rect.z - rect.x, texel.x);
    float rectH = max(rect.w - rect.y, texel.y);
    float height = 1.0 - clamp((uv.y - rect.y) / rectH, 0.0, 1.0);
    vec3 col = mix(horizon.rgb, zenith.rgb, height);
    if (sky.y > 0.0)
    {
        // Noise space is height-based on both axes so a cloud is not stretched by the viewport aspect.
        float aspect = (rectW / texel.x) / (rectH / texel.y);
        vec2 p = vec2((uv.x - rect.x) / rectW * aspect + time * sky.w, height) * sky.z;
        float n = postSkyFbm(p);
        float edge = max(sky2.z, 0.0001); // cloudEdgeWidth: soft width of the band edge and its ink line, noise units
        float threshold = 1.0 - clamp(sky.y, 0.0, 1.0);
        float band = smoothstep(threshold - edge, threshold + edge, n);
        col = mix(col, cloud.rgb, band * cloud.a);
        float inkLine = 1.0 - smoothstep(0.0, edge, abs(n - threshold));
        col = mix(col, ink.rgb, inkLine * clamp(sky2.x, 0.0, 1.0) * ink.a);
    }
    return vec4(col, c.a);
}
