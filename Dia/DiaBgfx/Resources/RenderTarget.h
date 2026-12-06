////////////////////////////////////////////////////////////////////////////////
// Filename: RenderTarget.h
////////////////////////////////////////////////////////////////////////////////
#pragma once

#include <cstdint>

namespace Dia
{
    namespace Bgfx
    {
        enum class TextureFormat : uint8_t { RGBA8, RGBA16F, R32F };

        struct RenderTargetDesc
        {
            uint16_t width = 0;
            uint16_t height = 0;
            bool     hdrColour = false;   // RGBA16F colour instead of RGBA8
            bool     sampleDepth = true;  // depth texture is sampleable
        };

        // Colour + depth render target. Indices are renderer-internal bgfx handle
        // indices (no bgfx types in this header, RB-006).
        class RenderTarget
        {
        public:
            RenderTarget() = default;
            ~RenderTarget();

            RenderTarget(const RenderTarget&) = delete;
            RenderTarget& operator=(const RenderTarget&) = delete;

            // Returns false (reason logged on channel BGFX) on bad size or missing caps.
            // Recreates if already created.
            bool Create(const RenderTargetDesc& desc);
            void Destroy();
            // Recreates at the new size; on failure the old target stays usable.
            bool Resize(uint16_t width, uint16_t height);

            uint16_t Width() const { return mWidth; }
            uint16_t Height() const { return mHeight; }
            uint16_t ColourTextureIdx() const { return mColourIdx; }
            uint16_t DepthTextureIdx() const { return mDepthIdx; }
            uint16_t FramebufferIdx() const { return mFramebufferIdx; }

        private:
            static constexpr uint16_t kInvalidIdx = UINT16_MAX; // == bgfx::kInvalidHandle

            RenderTargetDesc mDesc;
            uint16_t mWidth = 0;
            uint16_t mHeight = 0;
            uint16_t mColourIdx = kInvalidIdx;
            uint16_t mDepthIdx = kInvalidIdx;
            uint16_t mFramebufferIdx = kInvalidIdx;
        };
    } // namespace Bgfx
} // namespace Dia
