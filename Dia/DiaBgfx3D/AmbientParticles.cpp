////////////////////////////////////////////////////////////////////////////////
// Filename: AmbientParticles.cpp
////////////////////////////////////////////////////////////////////////////////
#include "DiaBgfx3D/AmbientParticles.h"

#include <DiaObservation/Log/DiaLog.h>

namespace Dia
{
    namespace Bgfx3D
    {
        float DensityField::Sample(float x, float y) const
        {
            if (values == nullptr || width == 0 || height == 0 || cellW <= 0.0f || cellH <= 0.0f) return 0.0f;
            const float fx = (x - originX) / cellW;
            const float fy = (y - originY) / cellH;
            if (!(fx >= 0.0f) || !(fy >= 0.0f)) return 0.0f;     // also rejects NaN
            if (fx >= static_cast<float>(width) || fy >= static_cast<float>(height)) return 0.0f;
            return values[static_cast<uint32_t>(fy) * width + static_cast<uint32_t>(fx)];
        }

        AmbientParticles::AmbientParticles() {}

        AmbientParticles::~AmbientParticles()
        {
            for (uint32_t i = 0; i < kMaxKinds; ++i) delete[] mKinds[i].pool;
        }

        void AmbientParticles::Configure(uint32_t kindId, const ParticleKindParams& params)
        {
            if (kindId >= kMaxKinds)
            {
                DIA_LOG_WARNING("BGFX", "AmbientParticles::Configure: kindId %u out of range (max %u); ignored", kindId, kMaxKinds);
                return;
            }
            Kind& kind = mKinds[kindId];
            kind.params = params;
            kind.configured = true;
            if (params.maxLive != kind.capacity)
            {
                Particle* fresh = params.maxLive > 0 ? new Particle[params.maxLive] : nullptr;
                const uint32_t keep = kind.live < params.maxLive ? kind.live : params.maxLive;
                for (uint32_t i = 0; i < keep; ++i) fresh[i] = kind.pool[i];
                delete[] kind.pool;
                kind.pool = fresh;
                kind.live = keep;
                kind.capacity = params.maxLive;
            }
        }

        void AmbientParticles::SetDensity(uint32_t kindId, const DensityField& field)
        {
            if (kindId >= kMaxKinds)
            {
                DIA_LOG_WARNING("BGFX", "AmbientParticles::SetDensity: kindId %u out of range (max %u); ignored", kindId, kMaxKinds);
                return;
            }
            mKinds[kindId].density = field;
        }

        void AmbientParticles::SetWind(float x, float y) { mWind[0] = x; mWind[1] = y; }
        void AmbientParticles::SetGround(const IGroundQuery* ground) { mGround = ground; }

        void AmbientParticles::SetSpawnRect(float x0, float y0, float x1, float y1)
        {
            mSpawnRect[0] = x0; mSpawnRect[1] = y0; mSpawnRect[2] = x1; mSpawnRect[3] = y1;
            mHasSpawnRect = true;
        }

        void AmbientParticles::SetSeed(uint32_t seed)
        {
            mRng = seed != 0 ? seed : 0x9E3779B9u;   // xorshift must not be zero
        }

        uint32_t AmbientParticles::NextRandom()
        {
            uint32_t x = mRng;
            x ^= x << 13;
            x ^= x >> 17;
            x ^= x << 5;
            mRng = x;
            return x;
        }

        void AmbientParticles::Update(float dtSeconds)
        {
            if (!(dtSeconds > 0.0f)) return;
            mAccumulator += dtSeconds;
            uint32_t steps = 0;
            while (mAccumulator >= kStepSeconds && steps < kMaxStepsPerUpdate)
            {
                mAccumulator -= kStepSeconds;
                StepOnce();
                ++steps;
            }
            if (mAccumulator >= kStepSeconds)
            {
                // Over the cap: drop the whole steps we could not run, keep the fraction.
                mAccumulator -= kStepSeconds * static_cast<float>(static_cast<uint32_t>(mAccumulator / kStepSeconds));
            }
        }

        void AmbientParticles::StepOnce()
        {
            ++mStepCount;
            for (uint32_t i = 0; i < kMaxKinds; ++i)
            {
                if (!mKinds[i].configured) continue;
                SpawnStep(mKinds[i]);
                AdvanceStep(mKinds[i]);
            }
        }

        void AmbientParticles::SpawnStep(Kind&) {}
        void AmbientParticles::AdvanceStep(Kind&) {}

        uint32_t AmbientParticles::LiveCount(uint32_t kindId) const
        {
            return kindId < kMaxKinds ? mKinds[kindId].live : 0;
        }

        bool AmbientParticles::IsConfigured(uint32_t kindId) const
        {
            return kindId < kMaxKinds && mKinds[kindId].configured;
        }
    }
}
