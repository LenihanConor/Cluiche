////////////////////////////////////////////////////////////////////////////////
// Filename: AmbientParticles.cpp
////////////////////////////////////////////////////////////////////////////////
#include "DiaBgfx3D/AmbientParticles.h"

#include "DiaBgfx3D/ParticleParamLimits.h"
#include "DiaBgfx3D/RenderPipeline.h"
#include "DiaBgfx3D/SpriteInstanceRenderer.h"
#include <DiaBgfx/Resources/ShaderProgram.h>
#include <DiaGraphics3D/Camera3D.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Profile/DiaProfile.h>
#include <DiaObservation/Metric/Gauge.h>
#include <bgfx/bgfx.h>
#include <DiaBgfx/BgfxContext.h>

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

        void PublishAmbientParticlesMetrics(Dia::Observation::Metric::Gauge* live, Dia::Observation::Metric::Gauge* spawnedPerStep,
                                           Dia::Observation::Metric::Gauge* spawnTruncated,
                                           uint32_t liveCount, uint32_t lastStepSpawned, uint64_t truncatedTotal)
        {
            if (live != nullptr) live->Set(static_cast<double>(liveCount));
            if (spawnedPerStep != nullptr) spawnedPerStep->Set(static_cast<double>(lastStepSpawned));
            if (spawnTruncated != nullptr) spawnTruncated->Set(static_cast<double>(truncatedTotal));
        }

        AmbientParticles::AmbientParticles()
        {
            for (uint16_t& u : mUniform) u = bgfx::kInvalidHandle;
        }

        AmbientParticles::~AmbientParticles()
        {
            Shutdown();
            for (uint32_t i = 0; i < kMaxKinds; ++i) delete[] mKinds[i].pool;
            delete[] mScratch;
        }

        void AmbientParticles::Configure(uint32_t kindId, const ParticleKindParams& params)
        {
            if (kindId >= kMaxKinds)
            {
                DIA_LOG_WARNING("BGFX", "AmbientParticles::Configure: kindId %u out of range (max %u); ignored", kindId, kMaxKinds);
                return;
            }
            Kind& kind = mKinds[kindId];
            ParticleKindParams clamped = params;
            const uint32_t clampCount = ClampParticleKindParams(clamped);
            if (clampCount > 0)
            {
                DIA_LOG_WARNING("BGFX", "AmbientParticles::Configure: kindId %u had %u out-of-range fields clamped", kindId, clampCount);
            }
            kind.params = clamped;
            kind.configured = true;
            if (clamped.maxLive != kind.capacity)
            {
                Particle* fresh = clamped.maxLive > 0 ? new Particle[clamped.maxLive] : nullptr;
                const uint32_t keep = kind.live < clamped.maxLive ? kind.live : clamped.maxLive;
                for (uint32_t i = 0; i < keep; ++i) fresh[i] = kind.pool[i];
                delete[] kind.pool;
                kind.pool = fresh;
                kind.live = keep;
                kind.capacity = clamped.maxLive;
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

        void AmbientParticles::SetLook(const ParticleLook& look)
        {
            ParticleLook clamped = look;
            const uint32_t clampCount = ClampParticleLook(clamped);
            if (clampCount > 0)
            {
                DIA_LOG_WARNING("BGFX", "AmbientParticles::SetLook: %u out-of-range fields clamped", clampCount);
            }
            mLook = clamped;
        }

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
            DIA_PROFILE_SCOPE("AmbientParticles.Update", Dia::Observation::Profile::Category::kDiaGraphics);

            mLastStepSpawned = 0;   // reset per Update (even if no steps run)
            if (!(dtSeconds > 0.0f))
            {
                PublishAmbientParticlesMetrics(mMetricLive, mMetricSpawnedPerStep, mMetricSpawnTruncated,
                                             0, 0, 0);
                return;
            }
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

            // Publish metrics at the end of Update
            uint32_t totalLive = 0;
            uint64_t totalTruncated = 0;
            for (uint32_t i = 0; i < kMaxKinds; ++i)
            {
                totalLive += mKinds[i].live;
                totalTruncated += mKinds[i].truncated;
            }
            PublishAmbientParticlesMetrics(mMetricLive, mMetricSpawnedPerStep, mMetricSpawnTruncated,
                                         totalLive, mLastStepSpawned, totalTruncated);
        }

        void AmbientParticles::StepOnce()
        {
            ++mStepCount;
            uint32_t spawnedThisStep = 0;
            for (uint32_t i = 0; i < kMaxKinds; ++i)
            {
                if (!mKinds[i].configured) continue;
                const uint32_t liveBefore = mKinds[i].live;
                SpawnStep(mKinds[i], i);
                spawnedThisStep += (mKinds[i].live - liveBefore);
                AdvanceStep(mKinds[i]);
            }
            mLastStepSpawned = spawnedThisStep;
        }

        void AmbientParticles::SpawnStep(Kind& kind, uint32_t kindId)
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
                // Log truncation once per kind
                if (!(mTruncationWarnedMask & (1u << kindId)))
                {
                    DIA_LOG_WARNING("BGFX", "AmbientParticles::SpawnStep: kind %u spawn truncated (expected %u, capped at %u)",
                                   kindId, static_cast<uint32_t>(count), prm.spawnPerStep);
                    mTruncationWarnedMask |= (1u << kindId);
                }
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

        // ---- Draw (task 4) --------------------------------------------------------------

        ParticleDrawState ParticleLayerState()
        {
            ParticleDrawState s;
            s.depthTest = true;
            s.depthWrite = false;
            s.blend = true;
            return s;
        }

        ParticleUniformBlock BuildParticleUniforms(const ParticleLook& look, ParticleShape shape, const float camRight[3], const float camUp[3])
        {
            ParticleUniformBlock u = {};
            for (int c = 0; c < 3; ++c)
            {
                u.camRight[c] = camRight[c];
                u.camUp[c] = camUp[c];
            }
            u.shape[0] = static_cast<float>(static_cast<uint32_t>(shape));
            u.look[0] = look.ringWidth;
            u.look[1] = look.softEdge;
            u.look[2] = look.puffFalloff;
            u.look[3] = look.alpha;
            const float k = 1.0f / 255.0f;
            u.ink[0] = static_cast<float>(look.inkColour & 0xFFu) * k;
            u.ink[1] = static_cast<float>((look.inkColour >> 8) & 0xFFu) * k;
            u.ink[2] = static_cast<float>((look.inkColour >> 16) & 0xFFu) * k;
            u.ink[3] = static_cast<float>((look.inkColour >> 24) & 0xFFu) * k;
            return u;
        }

        ParticleFrustum ParticleFrustumFromViewProj(const Dia::Maths::Matrix44& viewProj)
        {
            // Gribb-Hartmann: planes n.p + d >= 0 from the rows of viewProj (inside = all non-negative),
            // then normalised so the plane value is a world-space distance.
            ParticleFrustum f;
            const float (*m)[4] = viewProj.m;
            for (int k = 0; k < 3; ++k)
            {
                for (int c = 0; c < 4; ++c)
                {
                    f.planes[2 * k][c]     = m[3][c] + m[k][c];
                    f.planes[2 * k + 1][c] = m[3][c] - m[k][c];
                }
            }
            for (int p = 0; p < 6; ++p)
            {
                float* pl = f.planes[p];
                const float len = std::sqrt(pl[0] * pl[0] + pl[1] * pl[1] + pl[2] * pl[2]);
                if (len > 1e-12f && std::isfinite(len) && std::isfinite(pl[3]))
                {
                    const float inv = 1.0f / len;
                    pl[0] *= inv; pl[1] *= inv; pl[2] *= inv; pl[3] *= inv;
                }
                else
                {
                    pl[0] = pl[1] = pl[2] = 0.0f; pl[3] = 1.0f;   // degenerate: accept everything
                }
            }
            return f;
        }

        bool ParticleInFrustum(const ParticleFrustum& frustum, const float pos[3], float radius)
        {
            for (int p = 0; p < 6; ++p)
            {
                const float* pl = frustum.planes[p];
                const float d = pl[0] * pos[0] + pl[1] * pos[1] + pl[2] * pos[2] + pl[3];
                if (d < -radius) return false;
            }
            return true;
        }

        uint32_t AmbientParticles::BuildInstances(uint32_t kindId, ParticleInstance* out, uint32_t capacity,
                                                  const ParticleFrustum* frustum) const
        {
            mLastCulled = 0;
            if (kindId >= kMaxKinds || out == nullptr || !mKinds[kindId].configured) return 0;
            const Kind& kind = mKinds[kindId];
            const ParticleKindParams& prm = kind.params;
            uint32_t limit = capacity;
            if (limit > kMaxInstances) limit = kMaxInstances;
            const bool streak = prm.shape == ParticleShape::Streak;
            uint32_t n = 0;
            uint32_t culled = 0;

            // Streak axis: the same velocity AdvanceStep applies, in render space (x, z, y). It is
            // the same for every particle of the kind (no per-particle velocity is stored).
            float axis[3] = { 0.0f, 0.0f, 0.0f };
            if (prm.shape == ParticleShape::Streak)
            {
                const float rx = mWind[0] * prm.windScale;
                const float ry = -prm.fallSpeed + prm.riseSpeed;   // sim z -> render y
                const float rz = mWind[1] * prm.windScale;         // sim y -> render z
                const float len = std::sqrt(rx * rx + ry * ry + rz * rz);
                if (len > 1e-6f)
                {
                    axis[0] = rx / len; axis[1] = ry / len; axis[2] = rz / len;
                }
                else
                {
                    axis[1] = -1.0f;
                }
            }

            for (uint32_t i = 0; i < kind.live; ++i)
            {
                if (frustum == nullptr && n >= limit) break;
                const Particle& p = kind.pool[i];
                const float t = prm.lifeMax > 0.0f ? ClampUnit(p.age / prm.lifeMax) : 1.0f;
                const float size = ParticleSizeAt(prm, t);
                const float renderPos[3] = { p.pos[0], p.pos[2], p.pos[1] };
                if (frustum != nullptr)
                {
                    const float reach = size + (streak ? prm.streakLength : 0.0f) + mLook.cullMargin;
                    if (!ParticleInFrustum(*frustum, renderPos, reach)) { ++culled; continue; }
                    if (n >= limit) continue;
                }
                ParticleInstance& o = out[n++];
                o.pos[0] = renderPos[0]; o.pos[1] = renderPos[1]; o.pos[2] = renderPos[2];
                o.size = size;
                o.colour = ParticleColourAt(prm, t);
                o.life01 = t;
                o.reserved[0] = o.reserved[1] = 0.0f;
                o.axis[0] = axis[0]; o.axis[1] = axis[1]; o.axis[2] = axis[2];
                o.length = streak ? prm.streakLength : 0.0f;
            }
            mLastCulled = culled;
            return n;
        }

        bool AmbientParticles::InitGpu(const char* cookedShaderRoot, const char* backendSubdir)
        {
            if (mGpuReady) return true;
            if (cookedShaderRoot == nullptr || backendSubdir == nullptr)
            {
                DIA_LOG_ERROR("BGFX", "AmbientParticles::InitGpu: null shader root or backend");
                return false;
            }
            mProgram = new Dia::Bgfx::ShaderProgram();
            if (!mProgram->LoadFromPath(cookedShaderRoot, backendSubdir, "3d/vs_particle.bin", "3d/fs_particle.bin"))
            {
                DIA_LOG_ERROR("BGFX", "AmbientParticles::InitGpu: failed to load the particle program from %s/%s", cookedShaderRoot, backendSubdir);
                delete mProgram; mProgram = nullptr;
                return false;
            }
            for (InstanceBuffer& b : mBuffers) b.Init(kParticleInstanceStride);

            static const char* const kNames[5] = { "u_particleCamRight", "u_particleCamUp", "u_particleShape", "u_particleLook", "u_particleInk" };
            for (int i = 0; i < 5; ++i) mUniform[i] = bgfx::createUniform(kNames[i], bgfx::UniformType::Vec4).idx;

            // Unit quad centred on the origin: x, y in [-0.5, 0.5].
            bgfx::VertexLayout layout;
            layout.begin().add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float).end();
            static const float kVerts[4 * 3] = { -0.5f, -0.5f, 0.0f,  0.5f, -0.5f, 0.0f,  0.5f, 0.5f, 0.0f,  -0.5f, 0.5f, 0.0f };
            static const uint16_t kIdx[6] = { 0, 1, 2, 0, 2, 3 };
            mQuadVb = bgfx::createVertexBuffer(bgfx::copy(kVerts, sizeof(kVerts)), layout).idx;
            mQuadIb = bgfx::createIndexBuffer(bgfx::copy(kIdx, sizeof(kIdx))).idx;

            mGpuReady = bgfx::isValid(bgfx::VertexBufferHandle{ mQuadVb }) && bgfx::isValid(bgfx::IndexBufferHandle{ mQuadIb });
            if (!mGpuReady)
                DIA_LOG_ERROR("BGFX", "AmbientParticles::InitGpu: could not create the unit quad");
            return mGpuReady;
        }

        void AmbientParticles::Shutdown()
        {
            for (InstanceBuffer& b : mBuffers) b.Shutdown();
            if (mGpuReady)
            {
                for (uint16_t& u : mUniform)
                {
                    if (u != bgfx::kInvalidHandle) Dia::Bgfx::Destroy(bgfx::UniformHandle{ u });
                    u = bgfx::kInvalidHandle;
                }
                Dia::Bgfx::Destroy(bgfx::VertexBufferHandle{ mQuadVb });
                Dia::Bgfx::Destroy(bgfx::IndexBufferHandle{ mQuadIb });
                mQuadVb = mQuadIb = bgfx::kInvalidHandle;
                mGpuReady = false;
            }
            delete mProgram; mProgram = nullptr;
        }

        void AmbientParticles::EndFrame()
        {
            for (InstanceBuffer& b : mBuffers) b.BeginFrame();   // drops this frame's transient sets
        }

        ParticleDrawViews MakeParticleDrawViews(const RenderPipeline& pipeline, uint16_t width, uint16_t height)
        {
            const Dia::Core::StringCRC layer("particles");
            ParticleDrawViews v;
            v.view = pipeline.HasLayer(layer) ? pipeline.ViewIdForLayer(layer) : kParticleViewSkip;
            v.width = width;
            v.height = height;
            return v;
        }

        bool AmbientParticles::SubmitInstances(const ParticleDrawViews& views, const Dia::Graphics3D::Camera3D& camera, ParticleShape shape,
                                               uint32_t slot, const ParticleInstance* instances, uint32_t count)
        {
            if (!mGpuReady || count == 0 || slot >= kMaxKinds) return false;
            if (views.view == kParticleViewSkip)
            {
                if (!mWarnedNoView)
                {
                    mWarnedNoView = true;
                    DIA_LOG_WARNING("BGFX", "AmbientParticles: no pipeline view for the particle layer; particles are not drawn");
                }
                return false;
            }
            InstanceBuffer& buf = mBuffers[slot];
            if (!buf.AcquireDynamic(instances, count)) return false;   // warns on pool exhaustion / bad count

            float viewMtx[16], projMtx[16];
            camera.view.GetColumnMajor(viewMtx);
            camera.projection.GetColumnMajor(projMtx);
            bgfx::setViewTransform(views.view, viewMtx, projMtx);
            if (views.width != 0 && views.height != 0)
                bgfx::setViewRect(views.view, 0, 0, views.width, views.height);

            const SpriteCameraBasis basis = CameraBasisFromView(camera.view);
            const ParticleUniformBlock u = BuildParticleUniforms(mLook, shape, basis.right, basis.up);

            const ParticleDrawState ds = ParticleLayerState();
            uint64_t state = BGFX_STATE_WRITE_RGB;
            if (ds.depthTest)  state |= BGFX_STATE_DEPTH_TEST_LESS;
            if (ds.depthWrite) state |= BGFX_STATE_WRITE_Z | BGFX_STATE_WRITE_A;
            if (ds.blend)      state |= BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_SRC_ALPHA, BGFX_STATE_BLEND_INV_SRC_ALPHA);

            bgfx::setUniform(bgfx::UniformHandle{ mUniform[0] }, u.camRight);
            bgfx::setUniform(bgfx::UniformHandle{ mUniform[1] }, u.camUp);
            bgfx::setUniform(bgfx::UniformHandle{ mUniform[2] }, u.shape);
            bgfx::setUniform(bgfx::UniformHandle{ mUniform[3] }, u.look);
            bgfx::setUniform(bgfx::UniformHandle{ mUniform[4] }, u.ink);
            bgfx::setVertexBuffer(0, bgfx::VertexBufferHandle{ mQuadVb });
            bgfx::setIndexBuffer(bgfx::IndexBufferHandle{ mQuadIb });
            bgfx::setState(state);
            if (!buf.Bind(true)) return false;
            bgfx::submit(views.view, bgfx::ProgramHandle{ mProgram->GetProgramHandle() });

            mCounters.Add(BuildInstanceDrawPlan(0, buf.DynamicCount()));
            return true;
        }

        void AmbientParticles::Draw(const ParticleDrawViews& views, const Dia::Graphics3D::Camera3D& camera, float timeSeconds)
        {
            (void)timeSeconds;
            mCounters.Reset();
            mLastCulled = 0;
            if (!mGpuReady)
            {
                return;
            }
            const ParticleFrustum frustum = ParticleFrustumFromViewProj(camera.projection * camera.view);
            uint32_t culledTotal = 0;
            for (uint32_t k = 0; k < kMaxKinds; ++k)
            {
                const Kind& kind = mKinds[k];
                if (!kind.configured || kind.live == 0) continue;   // zero draws for an empty kind
                const uint32_t want = kind.live < kMaxInstances ? kind.live : kMaxInstances;
                if (want > mScratchCapacity)
                {
                    delete[] mScratch;
                    mScratch = new ParticleInstance[want];
                    mScratchCapacity = want;
                }
                const uint32_t n = BuildInstances(k, mScratch, mScratchCapacity, &frustum);
                culledTotal += mLastCulled;
                SubmitInstances(views, camera, kind.params.shape, k, mScratch, n);   // n == 0 (all culled): no draw
            }
            mLastCulled = culledTotal;
            EndFrame();
        }
    }
}
