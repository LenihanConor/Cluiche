#include "DiaBgfx3D/SpriteStyleLimits.h"

namespace Dia
{
    namespace Bgfx3D
    {
        bool ClampToRange(float& value, const SpriteFieldRange& range)
        {
            if (value != value)
            {
                value = range.defaultValue;
                return true;
            }
            if (value < range.minValue) { value = range.minValue; return true; }
            if (value > range.maxValue) { value = range.maxValue; return true; }
            return false;
        }

        uint32_t ClampSpriteStyle(SpriteStyle& s)
        {
            uint32_t n = 0;
            n += ClampToRange(s.alpha,           kSpriteStyleRanges[0]) ? 1u : 0u;
            n += ClampToRange(s.uprightBlend,    kSpriteStyleRanges[1]) ? 1u : 0u;
            n += ClampToRange(s.cutoff,          kSpriteStyleRanges[2]) ? 1u : 0u;
            n += ClampToRange(s.groundDepthBias, kSpriteStyleRanges[3]) ? 1u : 0u;
            return n;
        }

        uint32_t ClampSwayParams(SwayParams& p)
        {
            uint32_t n = 0;
            n += ClampToRange(p.swayFreq,         kSwayParamRanges[0]) ? 1u : 0u;
            n += ClampToRange(p.swayBaseAmp,      kSwayParamRanges[1]) ? 1u : 0u;
            n += ClampToRange(p.swayGustAmp,      kSwayParamRanges[2]) ? 1u : 0u;
            n += ClampToRange(p.swayPhaseScale,   kSwayParamRanges[3]) ? 1u : 0u;
            n += ClampToRange(p.swayFalloffPower, kSwayParamRanges[4]) ? 1u : 0u;
            return n;
        }
    } // namespace Bgfx3D
} // namespace Dia
