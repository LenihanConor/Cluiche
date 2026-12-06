////////////////////////////////////////////////////////////////////////////////
// Filename: BgfxTestReadback.h
//
// Test-only blocking readback of a texture's top-left pixel (RGBA8) via
// blit into a READ_BACK texture. Requires a live BgfxTestDevice.
////////////////////////////////////////////////////////////////////////////////
#pragma once

#include <bgfx/bgfx.h>
#include <cstdint>

namespace Dia
{
    namespace Bgfx
    {
        namespace Testing
        {
            // Reads pixel (x, y) of an RGBA8 texture. Returns false on failure.
            // outRGBA bytes are in texture order: [0]=R [1]=G [2]=B [3]=A.
            inline bool ReadPixelRGBA8(uint16_t textureIdx, uint16_t width, uint16_t height,
                                       uint16_t x, uint16_t y, uint8_t (&outRGBA)[4])
            {
                if (x >= width || y >= height)
                    return false;

                const uint64_t flags = BGFX_TEXTURE_BLIT_DST | BGFX_TEXTURE_READ_BACK;
                bgfx::TextureHandle dst = bgfx::createTexture2D(width, height, false, 1,
                                                                bgfx::TextureFormat::RGBA8, flags);
                if (!bgfx::isValid(dst))
                    return false;

                bgfx::TextureHandle src;
                src.idx = textureIdx;

                constexpr bgfx::ViewId kBlitView = 250;
                bgfx::blit(kBlitView, dst, 0, 0, src);

                uint8_t* buf = new uint8_t[static_cast<size_t>(width) * height * 4];
                const uint32_t readyFrame = bgfx::readTexture(dst, buf);
                uint32_t frame = bgfx::frame();
                for (int guard = 0; frame < readyFrame && guard < 16; ++guard)
                    frame = bgfx::frame();

                const bool ok = frame >= readyFrame;
                if (ok)
                {
                    const size_t o = (static_cast<size_t>(y) * width + x) * 4;
                    for (int i = 0; i < 4; ++i)
                        outRGBA[i] = buf[o + i];
                }
                delete[] buf;
                bgfx::destroy(dst);
                return ok;
            }

            // Reads the whole RGBA8 texture into out (width*height*4 bytes, row-major from the top row).
            inline bool ReadRegionRGBA8(uint16_t textureIdx, uint16_t width, uint16_t height, uint8_t* out)
            {
                if (out == nullptr || width == 0 || height == 0)
                    return false;

                const uint64_t flags = BGFX_TEXTURE_BLIT_DST | BGFX_TEXTURE_READ_BACK;
                bgfx::TextureHandle dst = bgfx::createTexture2D(width, height, false, 1,
                                                                bgfx::TextureFormat::RGBA8, flags);
                if (!bgfx::isValid(dst))
                    return false;

                bgfx::TextureHandle src;
                src.idx = textureIdx;

                constexpr bgfx::ViewId kBlitView = 250;
                bgfx::blit(kBlitView, dst, 0, 0, src);

                const uint32_t readyFrame = bgfx::readTexture(dst, out);
                uint32_t frame = bgfx::frame();
                for (int guard = 0; frame < readyFrame && guard < 16; ++guard)
                    frame = bgfx::frame();

                const bool ok = frame >= readyFrame;
                bgfx::destroy(dst);
                return ok;
            }
        } // namespace Testing
    } // namespace Bgfx
} // namespace Dia
