////////////////////////////////////////////////////////////////////////////////
// Filename: AmbientParticles.h
// Ambient (weather, smoke, dust) CPU particle simulation. Task 1: types, kind table,
// fixed pools, deterministic RNG and the fixed-step loop. Spawn/advance come later.
////////////////////////////////////////////////////////////////////////////////
#pragma once

#include <cstdint>
#include "DiaBgfx3D/InstanceBuffer.h"
#include <DiaMaths/Matrix/Matrix44.h>

namespace Dia { namespace Graphics3D { struct Camera3D; } }
namespace Dia { namespace Bgfx { class ShaderProgram; } }

namespace Dia { namespace Observation { namespace Metric { class Gauge; } } }

namespace Dia
{
    namespace Bgfx3D
    {
        // Borrowed row-major grid covering a world rect.
        struct DensityField
        {
            const float* values = nullptr;
            uint32_t width = 0, height = 0;
            float originX = 0.0f, originY = 0.0f, cellW = 1.0f, cellH = 1.0f;

            // Nearest sample; 0 outside the rect or when empty.
            float Sample(float x, float y) const;
        };

        class IGroundQuery
        {
        public:
            virtual ~IGroundQuery() {}
            virtual float HeightAt(float x, float y) const = 0;
        };

        enum class ParticleShape : uint8_t { Streak, Flake, Puff };

        struct ParticleKindParams
        {
            ParticleShape shape = ParticleShape::Streak;
            uint32_t maxLive = 4096;
            uint32_t spawnPerStep = 64;                // per-step CAP
            float spawnRate = 8.0f;                    // particles per world unit^2 per second at density 1
            float spawnHeight[2] = { 2.0f, 6.0f };
            bool  spawnAbsolute = false;
            float wobbleAmount = 0.15f;
            float fallSpeed = 9.0f;
            float riseSpeed = 0.0f;
            float windScale = 1.0f;
            float sizeStart = 0.05f;
            float sizeEnd = 0.05f;
            float lifeMax = 8.0f;
            uint32_t colourStart = 0xFFFFFFFF;
            uint32_t colourEnd = 0x00FFFFFF;
            float streakLength = 0.45f;
        };

        // Pure look helpers shared with drawing. t = age / lifeMax, clamped to [0,1].
        // Size lerps sizeStart->sizeEnd; colour lerps per ARGB channel (linear, rounded).
        float ParticleSizeAt(const ParticleKindParams& params, float t);
        uint32_t ParticleColourAt(const ParticleKindParams& params, float t);

        // ---- Draw (task 4) --------------------------------------------------------------
        // Simulation space is x, y on the ground plane and z up; the renderer is y-up, so an instance
        // holds the render position (x, z, y) of the sim particle.

        // One per-frame instance (three vec4 lanes, a straight copy to i_data0..2 of vs_particle.sc).
        struct ParticleInstance
        {
            float pos[3];        // render-space centre
            float size;          // world units: quad edge (Flake/Puff), width across the streak (Streak)
            uint32_t colour;     // RGBA8 word, r = bits 0-7 .. a = bits 24-31
            float life01;        // age / lifeMax, clamped to [0,1]
            float reserved[2];
            float axis[3];       // Streak: unit velocity direction in render space; 0 otherwise
            float length;        // Streak: world length along the axis (streakLength); 0 otherwise
        };
        static_assert(sizeof(ParticleInstance) == 48, "ParticleInstance must stay 48 bytes (bgfx stride, multiple of 16)");
        constexpr uint32_t kParticleInstanceStride = 48;

        // Every look number comes in here (no shader literals). inkColour is an RGBA8 word.
        struct ParticleLook
        {
            uint32_t inkColour = 0xFF20242A;
            float ringWidth = 0.25f;     // Flake: ink ring thickness as a fraction of the radius
            float softEdge = 0.15f;      // anti-alias / falloff band at shape edges, fraction of the radius
            float puffFalloff = 1.5f;    // Puff: alpha = (1 - r) ^ puffFalloff
            float alpha = 1.0f;          // multiplies every particle's alpha
            float cullMargin = 0.5f;     // world units added to a particle's reach before the frustum test
        };

        // ---- Frustum culling (task 5) ----------------------------------------------------
        // Six normalised inside-positive planes (n.p + d >= 0) in render space: left, right, bottom,
        // top, near, far. A plane that cannot be normalised (degenerate / non-finite matrix) is
        // replaced by one that accepts everything, so a bad camera culls nothing instead of crashing.
        struct ParticleFrustum
        {
            float planes[6][4];
        };
        // viewProj = projection * view (column-vector convention, OpenGL-style clip volume, as the
        // heightfield's CullChunks). This is a small duplicate of its Gribb-Hartmann extraction: that
        // one is bound to chunk boxes and unnormalised, and a sphere test needs normalised planes.
        ParticleFrustum ParticleFrustumFromViewProj(const Dia::Maths::Matrix44& viewProj);
        // True when a sphere of `radius` around the render-space `pos` touches or lies inside the frustum.
        bool ParticleInFrustum(const ParticleFrustum& frustum, const float pos[3], float radius);

        // Depth/blend behaviour of the particle draw (the renderer maps it to bgfx state bits).
        struct ParticleDrawState
        {
            bool depthTest = false;
            bool depthWrite = false;
            bool blend = false;
        };
        // Translucent semantics: depth test, no depth write, alpha blend.
        ParticleDrawState ParticleLayerState();

        // Writes particle metrics to gauges (each may be null). Pure CPU, unit tested.
        void PublishAmbientParticlesMetrics(Dia::Observation::Metric::Gauge* live, Dia::Observation::Metric::Gauge* spawnedPerStep,
                                           Dia::Observation::Metric::Gauge* spawnTruncated,
                                           uint32_t liveCount, uint32_t lastStepSpawned, uint64_t truncatedTotal);

        // The vec4 uniforms of vs_particle.sc / fs_particle.sc.
        struct ParticleUniformBlock
        {
            float camRight[4], camUp[4], shape[4], look[4], ink[4];
        };
        ParticleUniformBlock BuildParticleUniforms(const ParticleLook& look, ParticleShape shape, const float camRight[3], const float camUp[3]);

        // View id meaning "no particle layer": Draw skips (warns once).
        constexpr uint16_t kParticleViewSkip = 0xFFFF;

        // Where and how big to draw. The view comes from the pipeline's translucent (or particle)
        // layer; width/height are the viewport in pixels (0 keeps the view's rect).
        struct ParticleDrawViews
        {
            uint16_t view = 0;
            uint16_t width = 0;
            uint16_t height = 0;
        };

        class RenderPipeline;

        // Views from the pipeline's `particles` layer (its own layer, drawn between cutout and
        // translucent). A pipeline without that layer gives view = kParticleViewSkip (Draw skips and
        // warns once) rather than ViewIdForLayer's fall-back to opaque.
        ParticleDrawViews MakeParticleDrawViews(const RenderPipeline& pipeline, uint16_t width, uint16_t height);

        class AmbientParticles
        {
        public:
            static constexpr uint32_t kMaxKinds = 8;
            static constexpr uint32_t kMaxStepsPerUpdate = 5;
            static constexpr float kStepSeconds = 1.0f / 60.0f;

            AmbientParticles();
            ~AmbientParticles();
            AmbientParticles(const AmbientParticles&) = delete;
            AmbientParticles& operator=(const AmbientParticles&) = delete;

            // Out-of-range kindId is rejected with a warning. Reconfiguring keeps live particles
            // (truncated to the new maxLive).
            void Configure(uint32_t kindId, const ParticleKindParams& params);
            void SetDensity(uint32_t kindId, const DensityField& field);   // null values = none
            void SetWind(float x, float y);
            void SetGround(const IGroundQuery* ground);
            void SetSpawnRect(float x0, float y0, float x1, float y1);
            void SetSeed(uint32_t seed);
            void Update(float dtSeconds);
            uint32_t LiveCount(uint32_t kindId) const;

            // Test-visible state.
            uint64_t StepCount() const { return mStepCount; }
            uint32_t RngState() const { return mRng; }
            bool IsConfigured(uint32_t kindId) const;

            // Read-only view of a live particle's position (false if out of range).
            bool GetLiveParticle(uint32_t kindId, uint32_t index, float outPos[3]) const;
            // Candidates dropped by the spawnPerStep cap (cumulative).
            uint64_t TruncatedCandidates(uint32_t kindId) const;

            // ---- Draw (task 4) ----
            // Writes the kind's live particles as instances (at most `capacity`, and never more than
            // kMaxInstances); returns the count. 0 for an unconfigured / out-of-range kind or null out.
            // With a non-null frustum, particles whose reach (size + streak length + Look().cullMargin,
            // as a sphere around the render position) lies wholly outside it are skipped and counted
            // in LastCulledCount(); culled + built == live while capacity is not the limit. Null = no
            // culling (LastCulledCount() becomes 0).
            uint32_t BuildInstances(uint32_t kindId, ParticleInstance* out, uint32_t capacity,
                                    const ParticleFrustum* frustum = nullptr) const;

            // Sets the look (clamping any out-of-range values and logging one warning per clamp).
            void SetLook(const ParticleLook& look);
            const ParticleLook& Look() const { return mLook; }

            // Render thread, after bgfx::init: creates the uniforms and unit quad and loads the cooked
            // programs <root>/<backend>/3d/vs_particle.bin + fs_particle.bin. Logs on channel BGFX and
            // returns false on failure (Draw then draws nothing).
            bool InitGpu(const char* cookedShaderRoot, const char* backendSubdir);
            bool IsGpuReady() const { return mGpuReady; }
            void Shutdown();

            // One instanced draw per configured kind with live particles, none for an empty kind. Sets
            // the view transform and rect from the camera and ends the frame (drops the transient sets).
            // timeSeconds is reserved (no time-driven look yet). No-op (counters 0) before InitGpu.
            void Draw(const ParticleDrawViews& views, const Dia::Graphics3D::Camera3D& camera, float timeSeconds);

            // Lower-level: one instanced draw of `count` caller-built instances using the shape's
            // fragment path, in transient slot `slot` (< kMaxKinds). Draw uses it once per kind. Call
            // EndFrame() after the frame's draws. Returns false (and draws nothing) before InitGpu, for
            // count 0, a bad slot/view or a rejected transient allocation.
            bool SubmitInstances(const ParticleDrawViews& views, const Dia::Graphics3D::Camera3D& camera, ParticleShape shape,
                                 uint32_t slot, const ParticleInstance* instances, uint32_t count);
            void EndFrame();

            // Counters of the last Draw.
            uint32_t LastDrawCalls() const { return mCounters.drawCalls; }
            uint32_t LastInstancesDrawn() const { return mCounters.instancesDrawn; }
            // Particles culled by the last Draw (all kinds), or by the last BuildInstances call.
            uint32_t LastCulledCount() const { return mLastCulled; }

            // Observability (AC 12): gauges bgfx.particles_live (total live particles),
            // bgfx.particles_spawned_per_step (particles spawned in last step), and
            // bgfx.particles_spawn_truncated (cumulative candidates dropped by spawnPerStep cap).
            // The application registers them and passes them in (same pattern as SpriteInstanceRenderer);
            // null disables a gauge. Update publishes after every call.
            void SetMetrics(Dia::Observation::Metric::Gauge* live, Dia::Observation::Metric::Gauge* spawnedPerStep,
                           Dia::Observation::Metric::Gauge* spawnTruncated)
            {
                mMetricLive = live;
                mMetricSpawnedPerStep = spawnedPerStep;
                mMetricSpawnTruncated = spawnTruncated;
            }

        private:
            struct Particle
            {
                float pos[3];
                float vel[3];
                float age;
                float phase;
            };

            struct Kind
            {
                bool configured = false;
                ParticleKindParams params;
                DensityField density;
                Particle* pool = nullptr;
                uint32_t live = 0;
                uint32_t capacity = 0;
                uint64_t truncated = 0;
            };

            void StepOnce();
            void SpawnStep(Kind& kind, uint32_t kindId);     // task 2
            void AdvanceStep(Kind& kind);   // task 3
            uint32_t NextRandom();
            float NextUnitFloat();   // [0,1)

            Kind mKinds[kMaxKinds];
            ParticleLook mLook;
            InstanceBuffer mBuffers[kMaxKinds];
            DrawCounters mCounters;
            mutable uint32_t mLastCulled = 0;
            ParticleInstance* mScratch = nullptr;
            uint32_t mScratchCapacity = 0;
            bool mWarnedNoView = false;
            bool mGpuReady = false;
            uint16_t mQuadVb = 0xFFFF, mQuadIb = 0xFFFF;   // bgfx handle idx
            uint16_t mUniform[5];                           // camRight, camUp, shape, look, ink
            Dia::Bgfx::ShaderProgram* mProgram = nullptr;   // owned
            float mWind[2] = { 0.0f, 0.0f };
            const IGroundQuery* mGround = nullptr;
            float mSpawnRect[4] = { 0, 0, 0, 0 };
            bool mHasSpawnRect = false;
            uint32_t mRng = 1;
            float mAccumulator = 0.0f;
            uint64_t mStepCount = 0;
            uint32_t mLastStepSpawned = 0;                  // particles spawned in last step
            Dia::Observation::Metric::Gauge* mMetricLive = nullptr;
            Dia::Observation::Metric::Gauge* mMetricSpawnedPerStep = nullptr;
            Dia::Observation::Metric::Gauge* mMetricSpawnTruncated = nullptr;
            uint8_t mTruncationWarnedMask = 0;             // per-kind one-time warn on spawn truncation
        };
    }
}
