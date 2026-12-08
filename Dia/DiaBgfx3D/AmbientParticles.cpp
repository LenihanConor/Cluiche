////////////////////////////////////////////////////////////////////////////////
// Filename: AmbientParticles.cpp
////////////////////////////////////////////////////////////////////////////////
#include "DiaBgfx3D/AmbientParticles.h"

#include <DiaObservation/Log/DiaLog.h>

#include <cmath>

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

        void AmbientParticles::SpawnStep(Kind& kind)
        {
            const DensityField& d = kind.density;
            if (d.values == nullptr || d.width == 0 || d.height == 0 || d.cellW <= 0.0f || d.cellH <= 0.0f) return;

            float x0, y0, x1, y1;
            if (mHasSpawnRect)
            {
                x0 = mSpawnRect[0]; y0 = mSpawnRect[1]; x1 = mSpawnRect[2]; y1 = mSpawnRect[3];
            }
            else
            {
                x0 = d.originX; y0 = d.originY;
                x1 = x0 + d.cellW * static_cast<float>(d.width);
                y1 = y0 + d.cellH * static_cast<float>(d.height);
            }
            const float w = x1 - x0;
            const float h = y1 - y0;
            if (!(w > 0.0f) || !(h > 0.0f)) return;

            const ParticleKindParams& prm = kind.params;
            const float expected = prm.spawnRate * w * h * kStepSeconds;
            if (!(expected > 0.0f)) return;

            uint64_t count = static_cast<uint64_t>(expected);
            const float frac = expected - static_cast<float>(count);
            if (NextUnitFloat() < frac) ++count;
            if (count > prm.spawnPerStep)
            {
                kind.truncated += count - prm.spawnPerStep;
                count = prm.spawnPerStep;
            }

            for (uint64_t i = 0; i < count; ++i)
            {
                if (kind.live >= kind.capacity) break;
                const float x = x0 + NextUnitFloat() * w;
                const float y = y0 + NextUnitFloat() * h;
                if (!(NextUnitFloat() < d.Sample(x, y))) continue;
                const float height = prm.spawnHeight[0] + NextUnitFloat() * (prm.spawnHeight[1] - prm.spawnHeight[0]);
                const float base = (prm.spawnAbsolute || mGround == nullptr) ? 0.0f : mGround->HeightAt(x, y);
                Particle& p = kind.pool[kind.live++];
                p.pos[0] = x; p.pos[1] = y; p.pos[2] = base + height;
                p.vel[0] = p.vel[1] = p.vel[2] = 0.0f;
                p.age = 0.0f;
                p.phase = (x * 12.9898f + y * 78.233f);   // deterministic from spawn position; no RNG draw
            }
        }

        namespace
        {
            constexpr float kWobbleRate = 3.0f;   // radians per second

            float ClampUnit(float t) { return !(t > 0.0f) ? 0.0f : (t > 1.0f ? 1.0f : t); }
        }

        float ParticleSizeAt(const ParticleKindParams& params, float t)
        {
            t = ClampUnit(t);
            return params.sizeStart + (params.sizeEnd - params.sizeStart) * t;
        }

        uint32_t ParticleColourAt(const ParticleKindParams& params, float t)
        {
            t = ClampUnit(t);
            uint32_t out = 0;
            for (uint32_t shift = 0; shift < 32; shift += 8)
            {
                const float a = static_cast<float>((params.colourStart >> shift) & 0xFFu);
                const float b = static_cast<float>((params.colourEnd >> shift) & 0xFFu);
                float v = a + (b - a) * t + 0.5f;
                if (v < 0.0f) v = 0.0f;
                if (v > 255.0f) v = 255.0f;
                out |= static_cast<uint32_t>(v) << shift;
            }
            return out;
        }

        void AmbientParticles::AdvanceStep(Kind& kind)
        {
            const ParticleKindParams& prm = kind.params;
            const float dt = kStepSeconds;
            const float vx = mWind[0] * prm.windScale;
            const float vy = mWind[1] * prm.windScale;
            const float vz = -prm.fallSpeed + prm.riseSpeed;
            const bool wobble = prm.shape == ParticleShape::Flake && prm.wobbleAmount != 0.0f;

            uint32_t out = 0;
            for (uint32_t i = 0; i < kind.live; ++i)
            {
                Particle p = kind.pool[i];
                float wx = 0.0f, wy = 0.0f;
                if (wobble)
                {
                    // Velocity of a sinusoidal offset with displacement amplitude wobbleAmount.
                    const float a = p.phase + p.age * kWobbleRate;
                    wx = prm.wobbleAmount * kWobbleRate * std::cos(a);
                    wy = prm.wobbleAmount * kWobbleRate * std::sin(a);
                }
                p.pos[0] += (vx + wx) * dt;
                p.pos[1] += (vy + wy) * dt;
                p.pos[2] += vz * dt;
                p.age += dt;

                const float ground = mGround != nullptr ? mGround->HeightAt(p.pos[0], p.pos[1]) : 0.0f;
                if (p.pos[2] <= ground || p.age > prm.lifeMax) continue;   // dead: compact away
                kind.pool[out++] = p;
            }
            kind.live = out;
        }

        uint32_t AmbientParticles::LiveCount(uint32_t kindId) const
        {
            return kindId < kMaxKinds ? mKinds[kindId].live : 0;
        }

        bool AmbientParticles::GetLiveParticle(uint32_t kindId, uint32_t index, float outPos[3]) const
        {
            if (kindId >= kMaxKinds || index >= mKinds[kindId].live || outPos == nullptr) return false;
            const Particle& p = mKinds[kindId].pool[index];
            outPos[0] = p.pos[0]; outPos[1] = p.pos[1]; outPos[2] = p.pos[2];
            return true;
        }

        uint64_t AmbientParticles::TruncatedCandidates(uint32_t kindId) const
        {
            return kindId < kMaxKinds ? mKinds[kindId].truncated : 0;
        }

        float AmbientParticles::NextUnitFloat()
        {
            return static_cast<float>(NextRandom() >> 8) * (1.0f / 16777216.0f);
        }

        bool AmbientParticles::IsConfigured(uint32_t kindId) const
        {
            return kindId < kMaxKinds && mKinds[kindId].configured;
        }
    }
}
