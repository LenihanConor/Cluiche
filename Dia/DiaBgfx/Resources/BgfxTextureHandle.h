////////////////////////////////////////////////////////////////////////////////
// Filename: BgfxTextureHandle.h
////////////////////////////////////////////////////////////////////////////////
#pragma once

#include <DiaBgfx/Resources/RenderTarget.h>
#include <DiaGraphics/Assets/ITexture.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaMaths/Vector/Vector2D.h>

#include <atomic>

namespace Dia
{
    namespace Bgfx
    {
        // ITexture implementer backed by a bgfx::TextureHandle.
        // bgfx::TextureHandle must NOT appear in any DiaGraphics public surface (RB-006).
        class BgfxTextureHandle : public Dia::Graphics::ITexture
        {
        public:
            explicit BgfxTextureHandle(Dia::Core::StringCRC assetId);
            ~BgfxTextureHandle() override;

            // ITexture
            Dia::Core::StringCRC   GetAssetId() const override { return mAssetId; }
            Dia::Maths::Vector2D   GetSize()    const override;
            State                  GetState()   const override { return mState.load(std::memory_order_acquire); }

            // Called from TextureHandler::Tick on the render thread after image decode.
            // bgfxFlags: BGFX_TEXTURE_* flags (e.g. BGFX_TEXTURE_SRGB for albedo; 0 for linear).
            bool UploadFromMemory(const unsigned char* rgbaPixels, unsigned int width, unsigned int height,
                                  uint64_t bgfxFlags = 0);

            // Decodes encoded image file bytes (PNG/JPG/etc.) via stb_image and uploads to bgfx.
            // bgfxFlags: forwarded to UploadFromMemory (e.g. BGFX_TEXTURE_SRGB for albedo textures).
            // Returns false on decode failure; outFailureReason receives a static string.
            bool UploadFromEncodedMemory(const unsigned char* fileBytes, unsigned int byteCount,
                                         uint64_t bgfxFlags = 0,
                                         const char** outFailureReason = nullptr);

            // Creates an updatable (non-RT, non-immutable) sampled 2D texture with no initial data.
            // bgfxFlags: BGFX_SAMPLER_* / BGFX_TEXTURE_* flags. 0 uses the bgfx defaults:
            // linear min/mag filtering and wrap (repeat) addressing. Pass BGFX_SAMPLER_POINT for
            // nearest, BGFX_SAMPLER_UVW_CLAMP for clamp. Replaces (and destroys) any texture
            // already owned. Returns false (logged on channel BGFX) on zero size or unsupported format.
            bool CreateDynamic(unsigned w, unsigned h, TextureFormat fmt, uint64_t bgfxFlags = 0);

            // Writes a sub-rectangle. data is tightly packed rows of w pixels; bytes must be
            // >= w*h*bytesPerPixel. Returns false (logged, nothing written) for no texture, zero
            // area, out-of-bounds rectangle, null data or too few bytes. Render thread only.
            bool Update(unsigned x, unsigned y, unsigned w, unsigned h, const void* data, size_t bytes);

            // Optional counter for observability: when set, each successful Update increments *counter.
            // Lifetime: caller owns the counter; this class does not delete it.
            void SetUpdateCounter(uint32_t* counter) { mUpdateCounter = counter; }

            void MarkFailed(const char* reason);

            // Renderer-internal accessor — DiaBgfx translation units only.
            // Returns bgfx::TextureHandle::idx (uint16_t); caller reconstructs the handle.
            unsigned short GetBgfxHandleIdx() const { return mBgfxHandleIdx; }

        private:
            Dia::Core::StringCRC       mAssetId;
            Dia::Maths::Vector2D       mSize;
            unsigned short             mBgfxHandleIdx;  // bgfx::kInvalidHandle until UploadFromMemory
            std::atomic<State>         mState;
            unsigned                   mDynWidth = 0;
            unsigned                   mDynHeight = 0;
            TextureFormat              mDynFormat = TextureFormat::RGBA8;
            bool                       mIsDynamic = false;
            uint32_t*                  mUpdateCounter = nullptr;  // optional, owned by caller

            BgfxTextureHandle(const BgfxTextureHandle&) = delete;
            BgfxTextureHandle& operator=(const BgfxTextureHandle&) = delete;
        };

    } // namespace Bgfx
} // namespace Dia
