#pragma once

// CPU reference of Shaders/toon/grade.sh. Same maths line for line; this is the contract the shader is checked
// against. Header-only.

#include <algorithm>
#include <cmath>

#include <DiaToonShading/BandGradeParams.h>
#include <DiaToonShading/GradePresetsParams.h>
#include <DiaToonShading/Testing/ColourReference.h>
#include <DiaToonShading/Testing/LightReference.h>

namespace Dia::ToonShading::Reference
{
    struct ToonVec4 { float x, y, z, w; };

    inline float ToonBandStep(float value, float threshold, float width)
    {
        if (width <= 1e-6f)
        {
            return value >= threshold ? 1.0f : 0.0f;
        }
        const float x = std::min(std::max((value - (threshold - 0.5f * width)) / width, 0.0f), 1.0f);
        return x * x * (3.0f - 2.0f * x);
    }

    inline ToonVec3 ToonBandGrade(ToonVec3 base, float value, ToonVec3 bare, const BandGradeParams& p)
    {
        const float change = p.sat0 * ToonBandStep(value, p.threshold0, p.width)
                           + (p.sat1 - p.sat0) * ToonBandStep(value, p.threshold1, p.width)
                           + (p.sat2 - p.sat1) * ToonBandStep(value, p.threshold2, p.width)
                           + (p.sat3 - p.sat2) * ToonBandStep(value, p.threshold3, p.width);
        const ToonRgb g = ToonSaturate({ base.x, base.y, base.z }, change);
        const float amount = ToonBandStep(value, p.bareThreshold, p.width) * p.bareStrength;
        return { g.r + (bare.x - g.r) * amount, g.g + (bare.y - g.g) * amount, g.b + (bare.z - g.b) * amount };
    }

    inline ToonVec3 ToonGradePreset(ToonVec3 base, float mode, ToonVec3 colour, float strength)
    {
        const int m = static_cast<int>(std::floor(mode + 0.5f));
        ToonRgb t = { base.x, base.y, base.z };
        if (m == 0)
        {
            t = ToonBlendScreen({ base.x, base.y, base.z }, { colour.x, colour.y, colour.z });
        }
        else if (m == 1)
        {
            t = ToonBlendMultiply({ base.x, base.y, base.z }, { colour.x, colour.y, colour.z });
        }
        else
        {
            return base;
        }
        return { base.x + (t.r - base.x) * strength, base.y + (t.g - base.y) * strength, base.z + (t.b - base.z) * strength };
    }

    inline ToonVec3 ToonGradeCrossFade(ToonVec3 base, ToonVec4 weights, const GradePresetsParams& p)
    {
        ToonVec3 r = base;
        const ToonVec3 a[4] = {
            ToonGradePreset(base, p.preset0Mode, { p.preset0R, p.preset0G, p.preset0B }, p.preset0Strength),
            ToonGradePreset(base, p.preset1Mode, { p.preset1R, p.preset1G, p.preset1B }, p.preset1Strength),
            ToonGradePreset(base, p.preset2Mode, { p.preset2R, p.preset2G, p.preset2B }, p.preset2Strength),
            ToonGradePreset(base, p.preset3Mode, { p.preset3R, p.preset3G, p.preset3B }, p.preset3Strength) };
        const float w[4] = { weights.x, weights.y, weights.z, weights.w };
        for (int i = 0; i < 4; ++i)
        {
            r.x += (a[i].x - base.x) * w[i];
            r.y += (a[i].y - base.y) * w[i];
            r.z += (a[i].z - base.z) * w[i];
        }
        return r;
    }
}
