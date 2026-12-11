$input v_texcoord0, v_color0, v_paletteSecondary, v_paletteAccent

// Instanced Sprites fragment shader, Translucent layer: same palette decode, no discard,
// output alpha = texel alpha * style.alpha. See vs_sprite_instanced.sc for the uniform set.
#include <bgfx_shader.sh>

SAMPLER2D(s_spriteAtlas, 0);
uniform vec4 u_spriteAtlas; // w = alpha
uniform vec4 u_spriteInk;

void main()
{
    vec4 t = texture2D(s_spriteAtlas, v_texcoord0);
    if (v_paletteSecondary.a > 0.5)
    {
        // directColour (task 14): texel rgb * tint, no ink. Mirrors DecodeDirectColour.
        gl_FragColor = vec4(t.rgb * v_color0.rgb, t.a * v_color0.a * u_spriteAtlas.w);
        return;
    }
    float ink = clamp(1.0 - (t.r + t.g + t.b), 0.0, 1.0);
    vec3 colour = v_color0.rgb * t.r + v_paletteSecondary.rgb * t.g + v_paletteAccent.rgb * t.b;
    vec3 final = mix(colour, u_spriteInk.rgb, ink);
    gl_FragColor = vec4(final, t.a * u_spriteAtlas.w);
}
