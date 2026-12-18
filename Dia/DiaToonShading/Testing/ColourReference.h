#pragma once

// CPU reference of Shaders/toon/colour.sh. Same formulas: this is the contract the shader is checked
// against. Header-only; no engine dependencies.

#include <cmath>

namespace Dia::ToonShading::Reference
{
    struct ToonRgb
    {
        float r, g, b;
    };

    inline float ToonSrgbToLinear(float c)
    {
        if (c <= 0.04045f)
        {
            return c / 12.92f;
        }
        return std::pow((std::fmax(c, 0.0f) + 0.055f) / 1.055f, 2.4f);
    }

    inline float ToonLinearToSrgb(float c)
    {
        if (c <= 0.0031308f)
        {
            return c * 12.92f;
        }
        return 1.055f * std::pow(std::fmax(c, 0.0f), 1.0f / 2.4f) - 0.055f;
    }

    inline ToonRgb ToonSrgbToLinear(const ToonRgb& c)
    {
        return { ToonSrgbToLinear(c.r), ToonSrgbToLinear(c.g), ToonSrgbToLinear(c.b) };
    }

    inline ToonRgb ToonLinearToSrgb(const ToonRgb& c)
    {
        return { ToonLinearToSrgb(c.r), ToonLinearToSrgb(c.g), ToonLinearToSrgb(c.b) };
    }

    inline float ToonClamp01(float v)
    {
        return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
    }

    // Additive HSL saturation change; 0 is the identity. See toon/colour.sh.
    inline ToonRgb ToonSaturate(const ToonRgb& c, float amount)
    {
        const float mx = std::fmax(c.r, std::fmax(c.g, c.b));
        const float mn = std::fmin(c.r, std::fmin(c.g, c.b));
        const float chroma = mx - mn;
        const float l = 0.5f * (mx + mn);
        const float d = 1.0f - std::fabs(2.0f * l - 1.0f);
        if (chroma <= 0.000001f || d <= 0.000001f)
        {
            return c;
        }
        const float s = chroma / d;
        const float s2 = ToonClamp01(s + amount);
        const float k = s2 / s;
        return { l + (c.r - l) * k, l + (c.g - l) * k, l + (c.b - l) * k };
    }

    // Additive HSL lightness change; 0 is the identity. See toon/colour.sh.
    inline ToonRgb ToonLightness(const ToonRgb& c, float amount)
    {
        const float mx = std::fmax(c.r, std::fmax(c.g, c.b));
        const float mn = std::fmin(c.r, std::fmin(c.g, c.b));
        const float chroma = mx - mn;
        const float l = 0.5f * (mx + mn);
        const float l2 = ToonClamp01(l + amount);
        if (chroma <= 0.000001f)
        {
            return { l2, l2, l2 };
        }
        const float d = 1.0f - std::fabs(2.0f * l - 1.0f);
        const float s = chroma / d;
        const float d2 = 1.0f - std::fabs(2.0f * l2 - 1.0f);
        const float ratio = (s * d2) / chroma;
        return { l2 + (c.r - l) * ratio, l2 + (c.g - l) * ratio, l2 + (c.b - l) * ratio };
    }

    inline ToonRgb ToonBlendScreen(const ToonRgb& a, const ToonRgb& b)
    {
        return { 1.0f - (1.0f - a.r) * (1.0f - b.r), 1.0f - (1.0f - a.g) * (1.0f - b.g), 1.0f - (1.0f - a.b) * (1.0f - b.b) };
    }

    inline ToonRgb ToonBlendMultiply(const ToonRgb& a, const ToonRgb& b)
    {
        return { a.r * b.r, a.g * b.g, a.b * b.b };
    }
}
