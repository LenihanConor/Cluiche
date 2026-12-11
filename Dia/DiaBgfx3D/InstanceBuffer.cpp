////////////////////////////////////////////////////////////////////////////////
// Filename: InstanceBuffer.cpp
////////////////////////////////////////////////////////////////////////////////
#include "DiaBgfx3D/InstanceBuffer.h"

#include <bgfx/bgfx.h>
#include <DiaBgfx/BgfxContext.h>
#include <DiaObservation/Log/DiaLog.h>

#include <cstring>

namespace Dia
{
    namespace Bgfx3D
    {
        static_assert(sizeof(bgfx::InstanceDataBuffer) <= 32, "InstanceBuffer::TransientStorage too small");
        static_assert(alignof(bgfx::InstanceDataBuffer) <= 8, "InstanceBuffer::TransientStorage alignment too small");

        constexpr uint16_t kInvalidHandle = 0xFFFF;

        // ---- Pure CPU part --------------------------------------------------------------

        InstanceSubmitResult ValidateInstanceSubmit(const void* data, uint32_t count, uint32_t maxCount)
        {
            if (count == 0) return InstanceSubmitResult::Empty;
            if (count > maxCount) return InstanceSubmitResult::TooMany;
            if (data == nullptr) return InstanceSubmitResult::NullData;
            return InstanceSubmitResult::Ok;
        }

        bool IsValidInstanceStride(uint32_t stride)
        {
            return stride != 0 && (stride % 16u) == 0 && stride <= 0xFFFFu;
        }

        InstanceDrawPlan BuildInstanceDrawPlan(uint32_t staticCount, uint32_t dynamicCount)
        {
            InstanceDrawPlan plan;
            plan.drawStatic = staticCount > 0;
            plan.drawDynamic = dynamicCount > 0;
            plan.staticCount = staticCount;
            plan.dynamicCount = dynamicCount;
            return plan;
        }

        // ---- GPU part (needs an initialised bgfx; compile-checked only) -----------------

        bool InstanceBuffer::Init(uint32_t stride)
        {
            if (!IsValidInstanceStride(stride))
            {
                DIA_LOG_WARNING("BGFX", "InstanceBuffer: invalid stride %u (must be a non-zero multiple of 16)", stride);
                return false;
            }
            Shutdown();
            mStride = stride;
            return true;
        }

        void InstanceBuffer::Shutdown()
        {
            ClearStatic();
            mDynamicCount = 0;
            mWarnedThisFrame = false;
            mStride = 0;
        }

        void InstanceBuffer::ClearStatic()
        {
            if (mStaticHandle != kInvalidHandle)
            {
                bgfx::VertexBufferHandle h = { mStaticHandle };
                Dia::Bgfx::Destroy(h);
                mStaticHandle = kInvalidHandle;
            }
            mStaticCount = 0;
        }

        bool InstanceBuffer::SetStatic(const void* data, uint32_t count)
        {
            if (mStride == 0)
            {
                DIA_LOG_WARNING("BGFX", "InstanceBuffer::SetStatic before Init; ignored");
                return false;
            }
            const InstanceSubmitResult r = ValidateInstanceSubmit(data, count, kMaxInstances);
            if (r == InstanceSubmitResult::TooMany)
            {
                DIA_LOG_WARNING("BGFX", "InstanceBuffer::SetStatic: %u instances exceeds the %u cap; keeping the previous set", count, kMaxInstances);
                return false;
            }
            if (r == InstanceSubmitResult::NullData)
            {
                DIA_LOG_WARNING("BGFX", "InstanceBuffer::SetStatic: null data with count %u; keeping the previous set", count);
                return false;
            }
            if (r == InstanceSubmitResult::Empty)
            {
                ClearStatic();
                return true;
            }

            // Layout only supplies the stride: instance data is read through i_dataN attributes.
            bgfx::VertexLayout layout;
            layout.begin().add(bgfx::Attrib::TexCoord7, 4, bgfx::AttribType::Float).end();
            layout.m_stride = static_cast<uint16_t>(mStride);

            const bgfx::VertexBufferHandle fresh =
                bgfx::createVertexBuffer(bgfx::copy(data, count * mStride), layout);
            if (!bgfx::isValid(fresh))
            {
                DIA_LOG_WARNING("BGFX", "InstanceBuffer::SetStatic: createVertexBuffer failed for %u instances; keeping the previous set", count);
                return false;
            }
            ClearStatic(); // only after the new buffer exists
            mStaticHandle = fresh.idx;
            mStaticCount = count;
            return true;
        }

        void InstanceBuffer::BeginFrame()
        {
            mDynamicCount = 0;
            mWarnedThisFrame = false;
        }

        bool InstanceBuffer::AcquireDynamic(const void* data, uint32_t count)
        {
            if (mStride == 0)
            {
                DIA_LOG_WARNING("BGFX", "InstanceBuffer::AcquireDynamic before Init; ignored");
                return false;
            }
            const InstanceSubmitResult r = ValidateInstanceSubmit(data, count, kMaxInstances);
            if (r == InstanceSubmitResult::Empty)
            {
                mDynamicCount = 0;
                return true;
            }
            if (r != InstanceSubmitResult::Ok)
            {
                if (!mWarnedThisFrame)
                {
                    mWarnedThisFrame = true;
                    DIA_LOG_WARNING("BGFX", "InstanceBuffer::AcquireDynamic: rejected (%s, count %u); skipping the draw",
                        r == InstanceSubmitResult::TooMany ? "over the cap" : "null data", count);
                }
                mDynamicCount = 0;
                return false;
            }

            if (bgfx::getAvailInstanceDataBuffer(count, static_cast<uint16_t>(mStride)) < count)
            {
                if (!mWarnedThisFrame)
                {
                    mWarnedThisFrame = true;
                    DIA_LOG_WARNING("BGFX", "InstanceBuffer::AcquireDynamic: transient pool cannot hold %u instances of %u bytes; skipping the draw", count, mStride);
                }
                mDynamicCount = 0;
                return false;
            }

            bgfx::InstanceDataBuffer* idb = reinterpret_cast<bgfx::InstanceDataBuffer*>(&mTransient);
            bgfx::allocInstanceDataBuffer(idb, count, static_cast<uint16_t>(mStride));
            std::memcpy(idb->data, data, static_cast<size_t>(count) * mStride);
            mDynamicCount = count;
            return true;
        }

        bool InstanceBuffer::Bind(bool dynamic) const
        {
            if (dynamic)
            {
                if (mDynamicCount == 0) return false;
                bgfx::setInstanceDataBuffer(reinterpret_cast<const bgfx::InstanceDataBuffer*>(&mTransient));
                return true;
            }
            if (mStaticHandle == kInvalidHandle || mStaticCount == 0) return false;
            bgfx::VertexBufferHandle h = { mStaticHandle };
            bgfx::setInstanceDataBuffer(h, 0, mStaticCount);
            return true;
        }
    } // namespace Bgfx3D
} // namespace Dia
