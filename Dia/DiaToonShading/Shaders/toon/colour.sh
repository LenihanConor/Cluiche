// toon/colour.sh - colour maths for DiaToonShading. Include as #include <toon/colour.sh>.
// Pure functions: every tunable is an argument, no uniforms are read. CPU reference: Testing/ColourReference.h.
#ifndef DIA_TOON_COLOUR_SH
#define DIA_TOON_COLOUR_SH

// Standard piecewise sRGB transfer functions, per channel.
float toonSrgbToLinear1(float c)
{
    if (c <= 0.04045)
    {
        return c / 12.92;
    }
    return pow((max(c, 0.0) + 0.055) / 1.055, 2.4);
}

float toonLinearToSrgb1(float c)
{
    if (c <= 0.0031308)
    {
        return c * 12.92;
    }
    return 1.055 * pow(max(c, 0.0), 1.0 / 2.4) - 0.055;
}

vec3 toonSrgbToLinear(vec3 c)
{
    return vec3(toonSrgbToLinear1(c.x), toonSrgbToLinear1(c.y), toonSrgbToLinear1(c.z));
}

vec3 toonLinearToSrgb(vec3 c)
{
    return vec3(toonLinearToSrgb1(c.x), toonLinearToSrgb1(c.y), toonLinearToSrgb1(c.z));
}

// HSL saturation change. amount is ADDITIVE on HSL saturation S (in [0,1]): S' = clamp(S + amount, 0, 1).
// amount = 0 is the identity; amount = -1 fully desaturates to the HSL lightness; greys are unchanged.
// Hue and HSL lightness are preserved. Input and output are in [0,1].
vec3 toonSaturate(vec3 c, float amount)
{
    float mx = max(c.x, max(c.y, c.z));
    float mn = min(c.x, min(c.y, c.z));
    float chroma = mx - mn;
    float l = 0.5 * (mx + mn);
    float d = 1.0 - abs(2.0 * l - 1.0);
    if (chroma <= 0.000001 || d <= 0.000001)
    {
        return c;
    }
    float s = chroma / d;
    float s2 = clamp(s + amount, 0.0, 1.0);
    vec3 grey = vec3(l, l, l);
    return grey + (c - grey) * (s2 / s);
}

// HSL lightness change. amount is ADDITIVE on HSL lightness L: L' = clamp(L + amount, 0, 1).
// amount = 0 is the identity. Hue and HSL saturation are preserved; L' = 0 gives black, L' = 1 white.
vec3 toonLightness(vec3 c, float amount)
{
    float mx = max(c.x, max(c.y, c.z));
    float mn = min(c.x, min(c.y, c.z));
    float chroma = mx - mn;
    float l = 0.5 * (mx + mn);
    float l2 = clamp(l + amount, 0.0, 1.0);
    if (chroma <= 0.000001)
    {
        return vec3(l2, l2, l2);
    }
    float d = 1.0 - abs(2.0 * l - 1.0);
    float s = chroma / d;
    float d2 = 1.0 - abs(2.0 * l2 - 1.0);
    float ratio = (s * d2) / chroma;
    return vec3(l2, l2, l2) + (c - vec3(l, l, l)) * ratio;
}

// Screen blend: 1 - (1 - a)(1 - b).
vec3 toonBlendScreen(vec3 base, vec3 blend)
{
    return vec3(1.0, 1.0, 1.0) - (vec3(1.0, 1.0, 1.0) - base) * (vec3(1.0, 1.0, 1.0) - blend);
}

// Multiply blend: a * b.
vec3 toonBlendMultiply(vec3 base, vec3 blend)
{
    return base * blend;
}

#endif // DIA_TOON_COLOUR_SH
