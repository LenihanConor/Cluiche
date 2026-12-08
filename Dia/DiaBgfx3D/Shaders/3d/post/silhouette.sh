// silhouette.sh - depth-edge ink silhouette include (DiaBgfx3D Feature D). Requires params.sh.
// sil = u_postSil, sil2 = u_postSil2, ink = u_postSilInk, texel = (1/width, 1/height), time = seconds.
// Off (enabled < 0.5) returns the colour unchanged.
vec4 postSilhouette(vec4 c, vec2 uv, vec4 depthParams, vec4 sil, vec4 sil2, vec4 ink, vec2 texel, float time)
{
    if (sil.x < 0.5)
        return c;
    // TODO task 5: ink where the linear depth gradient exceeds sil.y (softness sil.z), edge wobbled by sil.w px at sil2.x Hz.
    return c;
}
