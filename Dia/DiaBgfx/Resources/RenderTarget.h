////////////////////////////////////////////////////////////////////////////////
// Filename: RenderTarget.h
////////////////////////////////////////////////////////////////////////////////
#pragma once

#include <cstddef>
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
            bool     depthOnly = false;   // no colour attachment (e.g. shadow map)
            // Depth texture uses bgfx's default sampler state (wrap, linear) instead of
            // clamp + point. Exists so the shadow map keeps its pre-migration sampling.
            bool     depthDefaultSampler = false;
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

            // Total bytes for colour + depth textures: 0 when not created.
            // RGBA8 colour: 4 bytes/pixel; RGBA16F: 8 bytes/pixel.
            // D24S8 depth: 4 bytes/pixel.
            uint64_t ByteSize() const;

            // ---- Readback (Goal 4) --------------------------------------------------------
            // Design: bgfx exposes the submitted frame number only as the return of bgfx::frame()
            // (no getter), and Dia has no global frame counter (no singletons). So the owner of
            // the bgfx::frame() call forwards its return value to OnFrameSubmitted(); the target
            // keeps the last-known frame in a plain member. IsReadReady(ticket) is then
            // `ticket != 0 && lastFrame >= ticket`. Canvas3D forwards for its scene target; the
            // test harness forwards from its own frame calls. Games without a scene target are
            // unaffected.
            //
            // Asynchronous: queues a blit of the colour texture into a lazily-created READ_BACK
            // texture (same size/format, recreated on Create/Resize, freed in Destroy) on view
            // kReadbackViewId, the highest view, so it runs after every draw into the target in
            // the same frame. Returns the ticket (frame number the data is ready on), or 0 on
            // failure (logged on channel BGFX): target not created, null buffer, `bytes` smaller
            // than width*height*bytesPerPixel (RGBA8 = 4, RGBA16F = 8, top row first), device
            // lacks texture read-back/blit, or a read is already in flight (one outstanding
            // read per target). `rgba` must stay alive until IsReadReady(ticket) is true; do not
            // Destroy/Resize the target while a read is in flight.
            uint32_t ReadColour(uint8_t* rgba, size_t bytes);
            bool     IsReadReady(uint32_t ticket) const;
            // Tests and the DiaToonShading golden harness only: submits the read and calls
            // bgfx::frame() (feeding OnFrameSubmitted) until ready or kReadbackMaxFrames pass.
            // Never for use in a game loop.
            bool     ReadColourBlocking(uint8_t* rgba, size_t bytes);
            // Call with the return value of every bgfx::frame() issued by the owner.
            void     OnFrameSubmitted(uint32_t frameNumber);

            // Highest bgfx view id in use; reserved for the readback blit (test helper
            // BgfxTestReadback.h uses the same id, never in the same frame as a target read).
            static constexpr uint16_t kReadbackViewId = 250;
            static constexpr unsigned kReadbackMaxFrames = 8;

        private:
            static constexpr uint16_t kInvalidIdx = UINT16_MAX; // == bgfx::kInvalidHandle

            RenderTargetDesc mDesc;
            uint16_t mWidth = 0;
            uint16_t mHeight = 0;
            uint16_t mColourIdx = kInvalidIdx;
            uint16_t mDepthIdx = kInvalidIdx;
            uint16_t mFramebufferIdx = kInvalidIdx;
            uint16_t mReadbackIdx = kInvalidIdx; // READ_BACK blit destination, lazily created
            uint32_t mInFlightTicket = 0;
            uint32_t mLastFrame = 0;
        };
    } // namespace Bgfx
} // namespace Dia
