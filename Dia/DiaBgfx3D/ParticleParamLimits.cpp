#include "DiaBgfx3D/ParticleParamLimits.h"

namespace Dia
{
    namespace Bgfx3D
    {
        bool ClampToRange(float& value, const ParticleFieldRange& range)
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

        uint32_t ClampParticleKindParams(ParticleKindParams& p)
        {
            uint32_t n = 0;
            float maxLiveF = static_cast<float>(p.maxLive);
            n += ClampToRange(maxLiveF, kParticleKindRanges[0]) ? 1u : 0u;
            p.maxLive = static_cast<uint32_t>(maxLiveF);

            float spawnPerStepF = static_cast<float>(p.spawnPerStep);
            n += ClampToRange(spawnPerStepF, kParticleKindRanges[1]) ? 1u : 0u;
            p.spawnPerStep = static_cast<uint32_t>(spawnPerStepF);

            n += ClampToRange(p.spawnRate, kParticleKindRanges[2]) ? 1u : 0u;
            n += ClampToRange(p.spawnHeight[0], kParticleKindRanges[3]) ? 1u : 0u;
            n += ClampToRange(p.spawnHeight[1], kParticleKindRanges[4]) ? 1u : 0u;

            float spawnAbsoluteF = p.spawnAbsolute ? 1.0f : 0.0f;
            n += ClampToRange(spawnAbsoluteF, kParticleKindRanges[5]) ? 1u : 0u;
            p.spawnAbsolute = spawnAbsoluteF >= 0.5f;

            n += ClampToRange(p.wobbleAmount, kParticleKindRanges[6]) ? 1u : 0u;
            n += ClampToRange(p.fallSpeed, kParticleKindRanges[7]) ? 1u : 0u;
            n += ClampToRange(p.riseSpeed, kParticleKindRanges[8]) ? 1u : 0u;
            n += ClampToRange(p.windScale, kParticleKindRanges[9]) ? 1u : 0u;
            n += ClampToRange(p.sizeStart, kParticleKindRanges[10]) ? 1u : 0u;
            n += ClampToRange(p.sizeEnd, kParticleKindRanges[11]) ? 1u : 0u;
            n += ClampToRange(p.lifeMax, kParticleKindRanges[12]) ? 1u : 0u;
            n += ClampToRange(p.streakLength, kParticleKindRanges[13]) ? 1u : 0u;

            float shapeF = static_cast<float>(p.shape);
            n += ClampToRange(shapeF, kParticleKindRanges[14]) ? 1u : 0u;
            p.shape = static_cast<ParticleShape>(static_cast<uint8_t>(shapeF));

            return n;
        }

        uint32_t ClampParticleLook(ParticleLook& l)
        {
            uint32_t n = 0;
            n += ClampToRange(l.ringWidth, kParticleLookRanges[0]) ? 1u : 0u;
            n += ClampToRange(l.softEdge, kParticleLookRanges[1]) ? 1u : 0u;
            n += ClampToRange(l.puffFalloff, kParticleLookRanges[2]) ? 1u : 0u;
            n += ClampToRange(l.alpha, kParticleLookRanges[3]) ? 1u : 0u;
            n += ClampToRange(l.cullMargin, kParticleLookRanges[4]) ? 1u : 0u;
            return n;
        }
    } // namespace Bgfx3D
} // namespace Dia
