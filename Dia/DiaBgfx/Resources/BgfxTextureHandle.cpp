////////////////////////////////////////////////////////////////////////////////
// Filename: BgfxTextureHandle.cpp
////////////////////////////////////////////////////////////////////////////////
#include "DiaBgfx/Resources/BgfxTextureHandle.h"

#include <DiaObservation/Log/DiaLog.h>

#include <bgfx/bgfx.h>
#include <DiaBgfx/BgfxContext.h>

#include <stb_image.h>

namespace Dia
{
    namespace Bgfx
    {
        BgfxTextureHandle::BgfxTextureHandle(Dia::Core::StringCRC assetId)
            : mAssetId(assetId)
            , mSize(0.0f, 0.0f)
            , mBgfxHandleIdx(bgfx::kInvalidHandle)
            , mState(State::Pending)
        {}

        BgfxTextureHandle::~BgfxTextureHandle()
        {
            if (mBgfxHandleIdx != bgfx::kInvalidHandle)
            {
                Dia::Bgfx::Destroy(bgfx::TextureHandle{ mBgfxHandleIdx });
                mBgfxHandleIdx = bgfx::kInvalidHandle;
            }
        }

        Dia::Maths::Vector2D BgfxTextureHandle::GetSize() const
        {
            return mSize;
        }

        bool BgfxTextureHandle::UploadFromMemory(const unsigned char* rgbaPixels,
                                                  unsigned int width,
                                                  unsigned int height,
                                                  uint64_t bgfxFlags)
        {
            DIA_ASSERT(rgbaPixels != nullptr, "BgfxTextureHandle::UploadFromMemory: null pixels");
            DIA_ASSERT(width > 0 && height > 0, "BgfxTextureHandle::UploadFromMemory: zero dimensions");

            const uint32_t dataSize = width * height * 4u;
            const bgfx::Memory* mem = bgfx::copy(rgbaPixels, dataSize);

            bgfx::TextureHandle handle = bgfx::createTexture2D(
                static_cast<uint16_t>(width),
                static_cast<uint16_t>(height),
                false,   // hasMips
                1,       // numLayers
                bgfx::TextureFormat::RGBA8,
                bgfxFlags | BGFX_SAMPLER_NONE,
                mem
            );

            if (!bgfx::isValid(handle))
            {
                DIA_LOG_ERROR("DiaBgfx", "BgfxTextureHandle: bgfx::createTexture2D failed for asset 0x%08X",
                              mAssetId.Value());
                mState.store(State::Failed, std::memory_order_release);
                return false;
            }

            mBgfxHandleIdx = handle.idx;
            mSize = Dia::Maths::Vector2D(static_cast<float>(width), static_cast<float>(height));
            mState.store(State::Ready, std::memory_order_release);
            return true;
        }

        bool BgfxTextureHandle::UploadFromEncodedMemory(const unsigned char* fileBytes,
                                                         unsigned int byteCount,
                                                         uint64_t bgfxFlags,
                                                         const char** outFailureReason)
        {
            DIA_ASSERT(fileBytes != nullptr && byteCount > 0, "UploadFromEncodedMemory: null/empty input");

            int w = 0, h = 0, channels = 0;
            unsigned char* pixels = stbi_load_from_memory(
                fileBytes,
                static_cast<int>(byteCount),
                &w, &h, &channels,
                4);  // force RGBA

            if (pixels == nullptr)
            {
                if (outFailureReason) *outFailureReason = "stb_image: failed to decode image";
                mState.store(State::Failed, std::memory_order_release);
                return false;
            }

            bool ok = UploadFromMemory(pixels, static_cast<unsigned int>(w), static_cast<unsigned int>(h), bgfxFlags);
            stbi_image_free(pixels);

            if (!ok && outFailureReason)
                *outFailureReason = "bgfx texture upload failed";

            return ok;
        }

        namespace
        {
            bgfx::TextureFormat::Enum ToBgfx(TextureFormat f)
            {
                switch (f)
                {
                case TextureFormat::RGBA16F: return bgfx::TextureFormat::RGBA16F;
                case TextureFormat::R32F:    return bgfx::TextureFormat::R32F;
                case TextureFormat::RGBA8:
                default:                     return bgfx::TextureFormat::RGBA8;
                }
            }

            const char* FormatName(TextureFormat f)
            {
                return f == TextureFormat::RGBA16F ? "RGBA16F" : f == TextureFormat::R32F ? "R32F" : "RGBA8";
            }

            unsigned BytesPerPixel(TextureFormat f)
            {
                return f == TextureFormat::RGBA16F ? 8u : 4u;
            }
        }

        bool BgfxTextureHandle::CreateDynamic(unsigned w, unsigned h, TextureFormat fmt, uint64_t bgfxFlags)
        {
            if (w == 0 || h == 0 || w > 0xFFFFu || h > 0xFFFFu)
            {
                DIA_LOG_ERROR("BGFX", "BgfxTextureHandle::CreateDynamic: invalid size %ux%u", w, h);
                return false;
            }

            const bgfx::TextureFormat::Enum bgfxFmt = ToBgfx(fmt);
            const bgfx::Caps* caps = bgfx::getCaps();
            if (!FitsDeviceTextureSize(w, h, caps->limits.maxTextureSize))
            {
                DIA_LOG_ERROR("BGFX", "BgfxTextureHandle::CreateDynamic: size %ux%u exceeds device max texture size %u",
                              w, h, static_cast<unsigned>(caps->limits.maxTextureSize));
                return false;
            }
            if (!SupportsDynamicTextureFormat(caps->formats[bgfxFmt]))
            {
                DIA_LOG_ERROR("BGFX", "BgfxTextureHandle::CreateDynamic: device does not support 2D texture format %s",
                              FormatName(fmt));
                return false;
            }

            bgfx::TextureHandle handle = bgfx::createTexture2D(
                static_cast<uint16_t>(w), static_cast<uint16_t>(h), false, 1, bgfxFmt, bgfxFlags, nullptr);
            if (!bgfx::isValid(handle))
            {
                DIA_LOG_ERROR("BGFX", "BgfxTextureHandle::CreateDynamic: bgfx::createTexture2D failed (%ux%u %s)",
                              w, h, FormatName(fmt));
                return false;
            }

            if (mBgfxHandleIdx != bgfx::kInvalidHandle)
                Dia::Bgfx::Destroy(bgfx::TextureHandle{ mBgfxHandleIdx });

            mBgfxHandleIdx = handle.idx;
            mDynWidth = w;
            mDynHeight = h;
            mDynFormat = fmt;
            mIsDynamic = true;
            mSize = Dia::Maths::Vector2D(static_cast<float>(w), static_cast<float>(h));
            mState.store(State::Ready, std::memory_order_release);
            DIA_LOG_INFO("BGFX", "BgfxTextureHandle: created dynamic texture %ux%u %s", w, h, FormatName(fmt));
            return true;
        }

        bool BgfxTextureHandle::Update(unsigned x, unsigned y, unsigned w, unsigned h, const void* data, size_t bytes)
        {
            if (!mIsDynamic || mBgfxHandleIdx == bgfx::kInvalidHandle)
            {
                DIA_LOG_WARNING("BGFX", "BgfxTextureHandle::Update: no dynamic texture");
                return false;
            }
            if (w == 0 || h == 0)
            {
                DIA_LOG_WARNING("BGFX", "BgfxTextureHandle::Update: zero-area rectangle %ux%u", w, h);
                return false;
            }
            // 64-bit arithmetic so x + w cannot wrap.
            if (static_cast<uint64_t>(x) + w > mDynWidth || static_cast<uint64_t>(y) + h > mDynHeight)
            {
                DIA_LOG_WARNING("BGFX", "BgfxTextureHandle::Update: rectangle (%u,%u %ux%u) outside %ux%u texture",
                                x, y, w, h, mDynWidth, mDynHeight);
                return false;
            }
            const uint64_t needed = static_cast<uint64_t>(w) * h * BytesPerPixel(mDynFormat);
            if (data == nullptr || bytes < needed)
            {
                DIA_LOG_WARNING("BGFX", "BgfxTextureHandle::Update: %s (have %zu bytes, need %llu)",
                                data == nullptr ? "null data" : "too few bytes", bytes,
                                static_cast<unsigned long long>(needed));
                return false;
            }

            bgfx::updateTexture2D(bgfx::TextureHandle{ mBgfxHandleIdx }, 0, 0,
                                  static_cast<uint16_t>(x), static_cast<uint16_t>(y),
                                  static_cast<uint16_t>(w), static_cast<uint16_t>(h),
                                  bgfx::copy(data, static_cast<uint32_t>(needed)));
            if (mUpdateCounter)
                ++(*mUpdateCounter);
            return true;
        }

        void BgfxTextureHandle::MarkFailed(const char* reason)
        {
            DIA_LOG_ERROR("DiaBgfx", "BgfxTextureHandle: asset 0x%08X failed — %s",
                          mAssetId.Value(), reason ? reason : "unknown");
            mState.store(State::Failed, std::memory_order_release);
        }

    } // namespace Bgfx
} // namespace Dia
