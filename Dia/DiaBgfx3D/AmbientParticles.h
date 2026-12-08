////////////////////////////////////////////////////////////////////////////////
// Filename: AmbientParticles.h
// Ambient (weather, smoke, dust) CPU particle simulation. Task 1: types, kind table,
// fixed pools, deterministic RNG and the fixed-step loop. Spawn/advance come later.
////////////////////////////////////////////////////////////////////////////////
#pragma once

#include <cstdint>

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
            void SpawnStep(Kind& kind);     // task 2
            void AdvanceStep(Kind& kind);   // task 3
            uint32_t NextRandom();
            float NextUnitFloat();   // [0,1)

            Kind mKinds[kMaxKinds];
            float mWind[2] = { 0.0f, 0.0f };
            const IGroundQuery* mGround = nullptr;
            float mSpawnRect[4] = { 0, 0, 0, 0 };
            bool mHasSpawnRect = false;
            uint32_t mRng = 1;
            float mAccumulator = 0.0f;
            uint64_t mStepCount = 0;
        };
    }
}
