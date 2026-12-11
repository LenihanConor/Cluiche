////////////////////////////////////////////////////////////////////////////////
// Filename: RenderTarget.cpp
////////////////////////////////////////////////////////////////////////////////
#include "DiaBgfx/Resources/RenderTarget.h"

#include <DiaObservation/Log/DiaLog.h>

#include <bgfx/bgfx.h>
#include <DiaBgfx/BgfxContext.h>

namespace Dia
{
    namespace Bgfx
    {
        namespace
        {
            constexpr uint16_t kMaxSize = 4096;

            constexpr uint32_t kSampleableTargetCaps = BGFX_CAPS_FORMAT_TEXTURE_FRAMEBUFFER | BGFX_CAPS_FORMAT_TEXTURE_2D;
        }

        RenderTargetCapsResult CheckRenderTargetCaps(uint16_t width, uint16_t height, uint32_t maxTextureSize,
                                                     bool hdrColour, bool depthOnly,
                                                     uint32_t colourFormatCaps, uint32_t depthFormatCaps)
        {
            (void)hdrColour; // the caller passes the caps of the matching colour format
            if (width > maxTextureSize || height > maxTextureSize)
                return RenderTargetCapsResult::SizeExceedsDevice;
            if (!depthOnly && (colourFormatCaps & kSampleableTargetCaps) != kSampleableTargetCaps)
                return RenderTargetCapsResult::ColourFormatUnsupported;
            if ((depthFormatCaps & kSampleableTargetCaps) != kSampleableTargetCaps)
                return RenderTargetCapsResult::DepthSamplingUnsupported;
            return RenderTargetCapsResult::Ok;
        }

        const char* DescribeRenderTargetCaps(RenderTargetCapsResult result, bool hdrColour)
        {
            switch (result)
            {
            case RenderTargetCapsResult::Ok:                       return "ok";
            case RenderTargetCapsResult::SizeExceedsDevice:        return "size exceeds the device max texture size";
            case RenderTargetCapsResult::ColourFormatUnsupported:  return hdrColour ? "device lacks RGBA16F render target support"
                                                                                    : "device lacks RGBA8 render target support";
            case RenderTargetCapsResult::DepthSamplingUnsupported: return "device cannot sample a D24S8 depth texture";
            }
            return "unknown capability failure";
        }

        bool SupportsDynamicTextureFormat(uint32_t formatCaps)
        {
            return (formatCaps & BGFX_CAPS_FORMAT_TEXTURE_2D) != 0;
        }

        bool FitsDeviceTextureSize(unsigned width, unsigned height, uint32_t maxTextureSize)
        {
            return width > 0 && height > 0 && width <= maxTextureSize && height <= maxTextureSize;
        }

        bool SupportsTextureReadback(uint64_t supportedCaps)
        {
            const uint64_t required = BGFX_CAPS_TEXTURE_READ_BACK | BGFX_CAPS_TEXTURE_BLIT;
            return (supportedCaps & required) == required;
        }

        RenderTarget::~RenderTarget()
        {
            Destroy();
        }

        bool RenderTarget::Create(const RenderTargetDesc& desc)
        {
            Destroy();

            if (desc.width == 0 || desc.height == 0 || desc.width > kMaxSize || desc.height > kMaxSize)
            {
                DIA_LOG_ERROR("BGFX", "RenderTarget::Create: invalid size %ux%u (valid 1..%u)",
                              static_cast<unsigned>(desc.width), static_cast<unsigned>(desc.height),
                              static_cast<unsigned>(kMaxSize));
                return false;
            }

            const bgfx::Caps* caps = bgfx::getCaps();
            const bgfx::TextureFormat::Enum colourFmt =
                desc.hdrColour ? bgfx::TextureFormat::RGBA16F : bgfx::TextureFormat::RGBA8;
            const RenderTargetCapsResult capsResult =
                CheckRenderTargetCaps(desc.width, desc.height, caps->limits.maxTextureSize, desc.hdrColour, desc.depthOnly,
                                      caps->formats[colourFmt], caps->formats[bgfx::TextureFormat::D24S8]);
            if (capsResult != RenderTargetCapsResult::Ok)
            {
                DIA_LOG_ERROR("BGFX", "RenderTarget::Create: %ux%u: %s (device max texture size %u)",
                              static_cast<unsigned>(desc.width), static_cast<unsigned>(desc.height),
                              DescribeRenderTargetCaps(capsResult, desc.hdrColour),
                              static_cast<unsigned>(caps->limits.maxTextureSize));
                return false;
            }

            const uint64_t colourFlags = BGFX_TEXTURE_RT | BGFX_SAMPLER_UVW_CLAMP;
            const uint64_t depthFlags = desc.depthDefaultSampler
                ? static_cast<uint64_t>(BGFX_TEXTURE_RT)
                : (BGFX_TEXTURE_RT | BGFX_SAMPLER_UVW_CLAMP | BGFX_SAMPLER_POINT);

            bgfx::TextureHandle colour = BGFX_INVALID_HANDLE;
            if (!desc.depthOnly)
                colour = bgfx::createTexture2D(desc.width, desc.height, false, 1, colourFmt, colourFlags);
            bgfx::TextureHandle depth = bgfx::createTexture2D(desc.width, desc.height, false, 1,
                                                              bgfx::TextureFormat::D24S8, depthFlags);
            bgfx::TextureHandle attachments[2] = { colour, depth };
            bgfx::FrameBufferHandle fb = BGFX_INVALID_HANDLE;
            if (desc.depthOnly)
            {
                if (bgfx::isValid(depth))
                    fb = bgfx::createFrameBuffer(1, &depth, false);
            }
            else if (bgfx::isValid(colour) && bgfx::isValid(depth))
            {
                fb = bgfx::createFrameBuffer(2, attachments, false);
            }

            if (!bgfx::isValid(fb))
            {
                DIA_LOG_ERROR("BGFX", "RenderTarget::Create: bgfx resource creation failed for %ux%u",
                              static_cast<unsigned>(desc.width), static_cast<unsigned>(desc.height));
                if (bgfx::isValid(colour)) Dia::Bgfx::Destroy(colour);
                if (bgfx::isValid(depth))  Dia::Bgfx::Destroy(depth);
                return false;
            }

            mDesc = desc;
            mWidth = desc.width;
            mHeight = desc.height;
            mColourIdx = desc.depthOnly ? kInvalidIdx : colour.idx;
            mDepthIdx = depth.idx;
            mFramebufferIdx = fb.idx;
            DIA_LOG_INFO("BGFX", "RenderTarget created %ux%u%s",
                         static_cast<unsigned>(mWidth), static_cast<unsigned>(mHeight),
                         desc.depthOnly ? " (depth only)" : (desc.hdrColour ? " (RGBA16F)" : ""));
            return true;
        }

        void RenderTarget::Destroy()
        {
            if (mFramebufferIdx != kInvalidIdx)
                Dia::Bgfx::Destroy(bgfx::FrameBufferHandle{ mFramebufferIdx });
            if (mColourIdx != kInvalidIdx)
                Dia::Bgfx::Destroy(bgfx::TextureHandle{ mColourIdx });
            if (mDepthIdx != kInvalidIdx)
                Dia::Bgfx::Destroy(bgfx::TextureHandle{ mDepthIdx });
            if (mReadbackIdx != kInvalidIdx)
                Dia::Bgfx::Destroy(bgfx::TextureHandle{ mReadbackIdx });
            mReadbackIdx = kInvalidIdx;
            if (mInFlightTicket != 0 && !IsReadReady(mInFlightTicket))
                mCancelledTicket = mInFlightTicket;
            mInFlightTicket = 0;
            mFramebufferIdx = kInvalidIdx;
            mColourIdx = kInvalidIdx;
            mDepthIdx = kInvalidIdx;
            mWidth = 0;
            mHeight = 0;
        }

        bool RenderTarget::Resize(uint16_t width, uint16_t height)
        {
            if (mFramebufferIdx == kInvalidIdx)
            {
                DIA_LOG_ERROR("BGFX", "RenderTarget::Resize: target not created");
                return false;
            }
            if (width == 0 || height == 0 || width > kMaxSize || height > kMaxSize)
            {
                DIA_LOG_ERROR("BGFX", "RenderTarget::Resize: invalid size %ux%u, keeping %ux%u",
                              static_cast<unsigned>(width), static_cast<unsigned>(height),
                              static_cast<unsigned>(mWidth), static_cast<unsigned>(mHeight));
                return false;
            }

            RenderTargetDesc desc = mDesc;
            desc.width = width;
            desc.height = height;
            const RenderTargetDesc oldDesc = mDesc;
            if (Create(desc))
            {
                DIA_LOG_INFO("BGFX", "RenderTarget resized to %ux%u",
                             static_cast<unsigned>(width), static_cast<unsigned>(height));
                return true;
            }
            // Create destroyed the old target before failing; restore it.
            DIA_LOG_ERROR("BGFX", "RenderTarget::Resize: recreate failed, restoring old size");
            Create(oldDesc);
            return false;
        }
        uint32_t RenderTarget::ReadColour(uint8_t* rgba, size_t bytes)
        {
            if (mColourIdx == kInvalidIdx)
            {
                DIA_LOG_ERROR("BGFX", "RenderTarget::ReadColour: %s",
                              mFramebufferIdx == kInvalidIdx ? "target not created" : "depth-only target has no colour texture");
                return 0;
            }
            if (rgba == nullptr)
            {
                DIA_LOG_ERROR("BGFX", "RenderTarget::ReadColour: null buffer");
                return 0;
            }
            const size_t bytesPerPixel = mDesc.hdrColour ? 8u : 4u;
            const size_t required = static_cast<size_t>(mWidth) * mHeight * bytesPerPixel;
            if (bytes < required)
            {
                DIA_LOG_ERROR("BGFX", "RenderTarget::ReadColour: buffer too small (%zu bytes, need %zu for %ux%u)",
                              bytes, required, static_cast<unsigned>(mWidth), static_cast<unsigned>(mHeight));
                return 0;
            }
            if (mInFlightTicket != 0 && !IsReadReady(mInFlightTicket))
            {
                DIA_LOG_WARNING("BGFX", "RenderTarget::ReadColour: a read is already in flight (one per target)");
                return 0;
            }
            if (!SupportsTextureReadback(bgfx::getCaps()->supported))
            {
                DIA_LOG_ERROR("BGFX", "RenderTarget::ReadColour: device lacks texture read-back/blit support");
                return 0;
            }

            if (mReadbackIdx == kInvalidIdx)
            {
                const bgfx::TextureFormat::Enum fmt =
                    mDesc.hdrColour ? bgfx::TextureFormat::RGBA16F : bgfx::TextureFormat::RGBA8;
                bgfx::TextureHandle rb = bgfx::createTexture2D(mWidth, mHeight, false, 1, fmt,
                                                               BGFX_TEXTURE_BLIT_DST | BGFX_TEXTURE_READ_BACK);
                if (!bgfx::isValid(rb))
                {
                    DIA_LOG_ERROR("BGFX", "RenderTarget::ReadColour: could not create readback texture %ux%u",
                                  static_cast<unsigned>(mWidth), static_cast<unsigned>(mHeight));
                    return 0;
                }
                mReadbackIdx = rb.idx;
            }

            const bgfx::TextureHandle dst{ mReadbackIdx };
            const bgfx::TextureHandle src{ mColourIdx };
            bgfx::blit(kReadbackViewId, dst, 0, 0, src);
            mInFlightTicket = bgfx::readTexture(dst, rgba);
            mCancelledTicket = 0; // a new read owns its ticket value, even if it equals a cancelled one
            return mInFlightTicket;
        }

        bool RenderTarget::IsReadReady(uint32_t ticket) const
        {
            return ticket != 0 && ticket != mCancelledTicket && mLastFrame >= ticket;
        }

        bool RenderTarget::ReadColourBlocking(uint8_t* rgba, size_t bytes)
        {
            const uint32_t ticket = ReadColour(rgba, bytes);
            if (ticket == 0)
                return false;
            for (unsigned i = 0; i < kReadbackMaxFrames && !IsReadReady(ticket); ++i)
                OnFrameSubmitted(bgfx::frame());
            if (!IsReadReady(ticket))
            {
                DIA_LOG_ERROR("BGFX", "RenderTarget::ReadColourBlocking: read not ready after %u frames",
                              kReadbackMaxFrames);
                return false;
            }
            return true;
        }

        void RenderTarget::OnFrameSubmitted(uint32_t frameNumber)
        {
            if (frameNumber > mLastFrame)
                mLastFrame = frameNumber;
        }

        uint64_t RenderTarget::ByteSize() const
        {
            if (mFramebufferIdx == kInvalidIdx)
                return 0u;
            const uint32_t colourBytesPerPixel = mDesc.depthOnly ? 0u : (mDesc.hdrColour ? 8u : 4u);
            const uint32_t depthBytesPerPixel = 4u;  // D24S8
            const uint64_t pixels = static_cast<uint64_t>(mWidth) * mHeight;
            return pixels * colourBytesPerPixel + pixels * depthBytesPerPixel;
        }
    } // namespace Bgfx
} // namespace Dia
