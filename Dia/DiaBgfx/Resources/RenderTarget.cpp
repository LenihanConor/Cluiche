////////////////////////////////////////////////////////////////////////////////
// Filename: RenderTarget.cpp
////////////////////////////////////////////////////////////////////////////////
#include "DiaBgfx/Resources/RenderTarget.h"

#include <DiaObservation/Log/DiaLog.h>

#include <bgfx/bgfx.h>

namespace Dia
{
    namespace Bgfx
    {
        namespace
        {
            constexpr uint16_t kMaxSize = 4096;

            bool HasCaps(bgfx::TextureFormat::Enum fmt, uint32_t required)
            {
                return (bgfx::getCaps()->formats[fmt] & required) == required;
            }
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
            if (desc.width > caps->limits.maxTextureSize || desc.height > caps->limits.maxTextureSize)
            {
                DIA_LOG_ERROR("BGFX", "RenderTarget::Create: size %ux%u exceeds device max texture size %u",
                              static_cast<unsigned>(desc.width), static_cast<unsigned>(desc.height),
                              static_cast<unsigned>(caps->limits.maxTextureSize));
                return false;
            }

            const uint32_t required = BGFX_CAPS_FORMAT_TEXTURE_FRAMEBUFFER | BGFX_CAPS_FORMAT_TEXTURE_2D;
            const bgfx::TextureFormat::Enum colourFmt =
                desc.hdrColour ? bgfx::TextureFormat::RGBA16F : bgfx::TextureFormat::RGBA8;
            if (!HasCaps(colourFmt, required))
            {
                DIA_LOG_ERROR("BGFX", "RenderTarget::Create: device lacks %s render target support",
                              desc.hdrColour ? "RGBA16F" : "RGBA8");
                return false;
            }
            if (!HasCaps(bgfx::TextureFormat::D24S8, required))
            {
                DIA_LOG_ERROR("BGFX", "RenderTarget::Create: device cannot sample a D24S8 depth texture");
                return false;
            }

            const uint64_t colourFlags = BGFX_TEXTURE_RT | BGFX_SAMPLER_UVW_CLAMP;
            const uint64_t depthFlags = BGFX_TEXTURE_RT | BGFX_SAMPLER_UVW_CLAMP | BGFX_SAMPLER_POINT;

            bgfx::TextureHandle colour = bgfx::createTexture2D(desc.width, desc.height, false, 1, colourFmt, colourFlags);
            bgfx::TextureHandle depth = bgfx::createTexture2D(desc.width, desc.height, false, 1,
                                                              bgfx::TextureFormat::D24S8, depthFlags);
            bgfx::TextureHandle attachments[2] = { colour, depth };
            bgfx::FrameBufferHandle fb = BGFX_INVALID_HANDLE;
            if (bgfx::isValid(colour) && bgfx::isValid(depth))
                fb = bgfx::createFrameBuffer(2, attachments, false);

            if (!bgfx::isValid(fb))
            {
                DIA_LOG_ERROR("BGFX", "RenderTarget::Create: bgfx resource creation failed for %ux%u",
                              static_cast<unsigned>(desc.width), static_cast<unsigned>(desc.height));
                if (bgfx::isValid(colour)) bgfx::destroy(colour);
                if (bgfx::isValid(depth))  bgfx::destroy(depth);
                return false;
            }

            mDesc = desc;
            mWidth = desc.width;
            mHeight = desc.height;
            mColourIdx = colour.idx;
            mDepthIdx = depth.idx;
            mFramebufferIdx = fb.idx;
            DIA_LOG_INFO("BGFX", "RenderTarget created %ux%u%s",
                         static_cast<unsigned>(mWidth), static_cast<unsigned>(mHeight),
                         desc.hdrColour ? " (RGBA16F)" : "");
            return true;
        }

        void RenderTarget::Destroy()
        {
            if (mFramebufferIdx != kInvalidIdx)
                bgfx::destroy(bgfx::FrameBufferHandle{ mFramebufferIdx });
            if (mColourIdx != kInvalidIdx)
                bgfx::destroy(bgfx::TextureHandle{ mColourIdx });
            if (mDepthIdx != kInvalidIdx)
                bgfx::destroy(bgfx::TextureHandle{ mDepthIdx });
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
    } // namespace Bgfx
} // namespace Dia
