// vignette.sh - vignette include (DiaBgfx3D Feature D). Requires params.sh.
// strength = u_postMisc.x; rect = u_postRect (the viewport rect in scene uv: xy top-left, zw bottom-right), so
// the falloff is relative to the viewport (a split-screen pane vignettes around its own centre).
// colour * (1 - strength * |r - 0.5|^2) with r the 0..1 position inside the rect. Off (strength <= 0) is identity.
vec4 postVignette(vec4 c, vec2 uv, float strength, vec4 rect)
{
    if (strength <= 0.0)
        return c;
    vec2 span = max(rect.zw - rect.xy, vec2(0.000001, 0.000001));
    vec2 d = (uv - rect.xy) / span - vec2(0.5, 0.5);
    float falloff = 1.0 - strength * dot(d, d);
    return vec4(c.rgb * max(falloff, 0.0), c.a);
}
