// vignette.sh - vignette include (DiaBgfx3D Feature D). Requires params.sh.
// strength = u_postMisc.x. Off (strength <= 0) returns the colour unchanged.
vec4 postVignette(vec4 c, vec2 uv, float strength)
{
    if (strength <= 0.0)
        return c;
    // TODO task 5: c.rgb * (1 - strength * |uv - 0.5|^2).
    return c;
}
