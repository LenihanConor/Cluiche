////////////////////////////////////////////////////////////////////////////////
// Filename: InstanceBuffer.h
//
// Shared instance-data helper for hardware instancing. One implementation used by
// Instanced Sprites (B), Particles (C) and Instanced Meshes (G).
//
// Two layers:
//  1. Pure CPU part (no GPU, unit tested): submit validation, stride validation, the draw
//     plan (static set + dynamic set -> at most 2 draws) and per-frame counters.
//  2. InstanceBuffer: owns one static bgfx vertex buffer used as instance data and a
//     transient (allocInstanceDataBuffer) path for per-frame sets. Thin bgfx wrapper.
//
// The stride is fixed per InstanceBuffer. bgfx requires it to be a multiple of 16 bytes,
// so a 36-byte record must be padded (to 48) by its owner.
//
// Frame use: BeginFrame(); AcquireDynamic(...) any time before drawing; for each draw
// Bind(false) / Bind(true) immediately before bgfx::submit (bgfx clears the instance
// binding on submit). Transient data is valid for the current frame only.
//
// No bgfx types here (RB-006); no STL (PD-004); no singletons.
////////////////////////////////////////////////////////////////////////////////
#pragma once

#include <cstdint>

namespace Dia
{
    namespace Bgfx3D
    {
        // Cap on one instance set (static or dynamic).
        constexpr uint32_t kMaxInstances = 65536;

        enum class InstanceSubmitResult : uint8_t
        {
            Ok,       // data and count are usable
            Empty,    // count == 0: valid no-op
            NullData, // data == nullptr with count > 0
            TooMany,  // count > max
        };

        // AC 2 rules. A null pointer with count 0 is Empty (not an error).
        InstanceSubmitResult ValidateInstanceSubmit(const void* data, uint32_t count, uint32_t maxCount);

        // True for Ok and Empty.
        inline bool IsAcceptedSubmit(InstanceSubmitResult r)
        {
            return r == InstanceSubmitResult::Ok || r == InstanceSubmitResult::Empty;
        }

        // bgfx instance stride: non-zero, multiple of 16, fits uint16.
        bool IsValidInstanceStride(uint32_t stride);

        // What a layer submits for one instanced draw group: one draw per non-empty set.
        struct InstanceDrawPlan
        {
            bool     drawStatic = false;
            bool     drawDynamic = false;
            uint32_t staticCount = 0;
            uint32_t dynamicCount = 0;

            uint32_t DrawCalls() const { return (drawStatic ? 1u : 0u) + (drawDynamic ? 1u : 0u); }
            uint32_t InstanceCount() const { return staticCount + dynamicCount; }
        };

        InstanceDrawPlan BuildInstanceDrawPlan(uint32_t staticCount, uint32_t dynamicCount);

        // Per-frame totals (published as bgfx.*_drawn / bgfx.*_draws by the owner).
        struct DrawCounters
        {
            uint32_t instancesDrawn = 0;
            uint32_t drawCalls = 0;

            void Reset() { instancesDrawn = 0; drawCalls = 0; }
            void Add(const InstanceDrawPlan& plan)
            {
                instancesDrawn += plan.InstanceCount();
                drawCalls += plan.DrawCalls();
            }
        };

        class InstanceBuffer
        {
        public:
            InstanceBuffer() = default;
            ~InstanceBuffer() { Shutdown(); }
            InstanceBuffer(const InstanceBuffer&) = delete;
            InstanceBuffer& operator=(const InstanceBuffer&) = delete;

            // Fixes the per-instance stride (bytes). False + warning for an invalid stride.
            // Does not touch bgfx.
            bool Init(uint32_t stride);

            // Destroys the static buffer and forgets the dynamic set. Safe to call repeatedly.
            void Shutdown();

            bool     IsInitialised() const { return mStride != 0; }
            uint32_t Stride() const { return mStride; }

            // Replaces the static set (copied to the GPU). count == 0 clears it. On a rejected
            // submit (null data, count > kMaxInstances, not initialised, GPU failure) returns
            // false, logs a warning and keeps the previous set.
            bool SetStatic(const void* data, uint32_t count);
            void ClearStatic();
            uint32_t StaticCount() const { return mStaticCount; }

            // Call once per frame before AcquireDynamic: drops last frame's transient set and
            // re-arms the once-per-frame allocation warning.
            void BeginFrame();

            // Copies `count` instances into a transient buffer for this frame. False when
            // rejected or the transient pool cannot hold them (warning once per frame, the
            // caller skips the draw; never asserts). count == 0 clears the dynamic set.
            bool AcquireDynamic(const void* data, uint32_t count);
            uint32_t DynamicCount() const { return mDynamicCount; }

            // Binds the static (dynamic == false) or this frame's dynamic set as the instance
            // data of the next submit. False (nothing bound) when that set is empty.
            bool Bind(bool dynamic) const;

        private:
            // Opaque bgfx::InstanceDataBuffer storage (checked by static_assert in the .cpp).
            struct alignas(8) TransientStorage { uint8_t bytes[32]; };

            uint32_t         mStride = 0;
            uint16_t         mStaticHandle = 0xFFFF; // bgfx::VertexBufferHandle idx; invalid = 0xFFFF
            uint32_t         mStaticCount = 0;
            TransientStorage mTransient = {};
            uint32_t         mDynamicCount = 0;
            bool             mWarnedThisFrame = false;
        };
    } // namespace Bgfx3D
} // namespace Dia
