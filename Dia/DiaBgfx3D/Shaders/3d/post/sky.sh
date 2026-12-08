// sky.sh - procedural sky include (DiaBgfx3D Feature D). Requires params.sh.
// sky = u_postSky, sky2 = u_postSky2, time = seconds. Off (enabled < 0.5) returns the colour unchanged.
vec4 postSky(vec4 c, vec2 uv, float rawDepth, vec4 sky, vec4 sky2, vec4 horizon, vec4 zenith, vec4 cloud, float time)
{
    if (sky.x < 0.5)
        return c;
    // TODO task 4: where rawDepth >= sky2.y paint the horizon-to-zenith gradient with drifting clouds (sky.y/z/w, sky2.x).
    return c;
}
