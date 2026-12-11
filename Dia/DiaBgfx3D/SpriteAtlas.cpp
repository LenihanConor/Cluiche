////////////////////////////////////////////////////////////////////////////////
// Filename: SpriteAtlas.cpp
////////////////////////////////////////////////////////////////////////////////
#include "DiaBgfx3D/SpriteAtlas.h"

#include <bgfx/bgfx.h>
#include <DiaBgfx/BgfxContext.h>
#include <DiaObservation/Log/DiaLog.h>

#include <stb_image.h>

#include <cstdio>
#include <cstring>
#include <vector>

namespace Dia
{
    namespace Bgfx3D
    {
        // ---- Pure CPU part --------------------------------------------------------------

        uint32_t AtlasWidthPx(const SpriteAtlasDesc& d)  { return static_cast<uint32_t>(d.cols) * d.cellPx; }
        uint32_t AtlasHeightPx(const SpriteAtlasDesc& d) { return static_cast<uint32_t>(d.rows) * d.cellPx; }

        bool IsValidAtlasDesc(const SpriteAtlasDesc& d)
        {
            if (d.cols == 0 || d.rows == 0 || d.cellPx == 0) return false;
            return AtlasWidthPx(d) <= kMaxAtlasTextureSize && AtlasHeightPx(d) <= kMaxAtlasTextureSize;
        }

        size_t AtlasRgba8ByteSize(const SpriteAtlasDesc& d)
        {
            if (!IsValidAtlasDesc(d)) return 0;
            return static_cast<size_t>(AtlasWidthPx(d)) * AtlasHeightPx(d) * 4u;
        }

        bool AtlasSizeMatches(const SpriteAtlasDesc& d, uint32_t imageW, uint32_t imageH)
        {
            return IsValidAtlasDesc(d) && imageW == AtlasWidthPx(d) && imageH == AtlasHeightPx(d);
        }

        bool IsValidIndex(uint32_t index, const SpriteAtlasDesc& d)
        {
            if (d.cols == 0 || d.rows == 0) return false;
            return index < static_cast<uint32_t>(d.cols) * d.rows;
        }

        void CellColRow(uint32_t index, const SpriteAtlasDesc& d, uint32_t& outCol, uint32_t& outRow)
        {
            if (d.cols == 0) { outCol = 0; outRow = 0; return; }
            outCol = index % d.cols;
            outRow = index / d.cols;
        }

        bool CellUvRect(uint32_t index, const SpriteAtlasDesc& d, SpriteUvRect& outRect)
        {
            outRect = SpriteUvRect();
            if (!IsValidIndex(index, d)) return false;
            uint32_t col, row;
            CellColRow(index, d, col, row);
            const float cols = static_cast<float>(d.cols);
            const float rows = static_cast<float>(d.rows);
            outRect.u0 = static_cast<float>(col) / cols;
            outRect.u1 = static_cast<float>(col + 1) / cols;
            outRect.v0 = static_cast<float>(row) / rows;
            outRect.v1 = static_cast<float>(row + 1) / rows;
            return true;
        }

        uint32_t MipCount(uint32_t w, uint32_t h)
        {
            if (w == 0 || h == 0) return 0;
            uint32_t m = w > h ? w : h;
            uint32_t n = 1;
            while (m > 1) { m >>= 1; ++n; }
            return n;
        }

        uint32_t MipDim(uint32_t dim, uint32_t level)
        {
            const uint32_t d = level >= 32 ? 0 : (dim >> level);
            return d == 0 ? 1 : d;
        }

        size_t MipChainByteSize(uint32_t w, uint32_t h)
        {
            size_t total = 0;
            const uint32_t n = MipCount(w, h);
            for (uint32_t l = 0; l < n; ++l)
                total += static_cast<size_t>(MipDim(w, l)) * MipDim(h, l) * 4u;
            return total;
        }

        bool GenerateMipChainRgba8(const uint8_t* src, uint32_t w, uint32_t h, uint8_t* out, size_t outBytes)
        {
            if (src == nullptr || out == nullptr || w == 0 || h == 0) return false;
            if (outBytes < MipChainByteSize(w, h)) return false;

            const uint32_t levels = MipCount(w, h);
            std::memcpy(out, src, static_cast<size_t>(w) * h * 4u);

            const uint8_t* prev = out;
            uint32_t pw = w, ph = h;
            uint8_t* dst = out + static_cast<size_t>(w) * h * 4u;
            for (uint32_t l = 1; l < levels; ++l)
            {
                const uint32_t cw = MipDim(w, l);
                const uint32_t ch = MipDim(h, l);
                for (uint32_t y = 0; y < ch; ++y)
                {
                    const uint32_t y0 = 2 * y;
                    const uint32_t y1 = (y0 + 1 < ph) ? y0 + 1 : ph - 1;
                    for (uint32_t x = 0; x < cw; ++x)
                    {
                        const uint32_t x0 = 2 * x;
                        const uint32_t x1 = (x0 + 1 < pw) ? x0 + 1 : pw - 1;
                        const uint8_t* p00 = prev + (static_cast<size_t>(y0) * pw + x0) * 4u;
                        const uint8_t* p10 = prev + (static_cast<size_t>(y0) * pw + x1) * 4u;
                        const uint8_t* p01 = prev + (static_cast<size_t>(y1) * pw + x0) * 4u;
                        const uint8_t* p11 = prev + (static_cast<size_t>(y1) * pw + x1) * 4u;
                        for (uint32_t c = 0; c < 4; ++c)
                            dst[(static_cast<size_t>(y) * cw + x) * 4u + c] =
                                static_cast<uint8_t>((p00[c] + p10[c] + p01[c] + p11[c] + 2u) / 4u);
                    }
                }
                prev = dst;
                pw = cw;
                ph = ch;
                dst += static_cast<size_t>(cw) * ch * 4u;
            }
            return true;
        }

        // ---- GPU part -------------------------------------------------------------------

        static bool ReadFileBytes(const char* path, std::vector<unsigned char>& outBytes)
        {
            FILE* f = std::fopen(path, "rb");
            if (f == nullptr) return false;
            unsigned char buf[4096];
            size_t n;
            while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0)
                outBytes.insert(outBytes.end(), buf, buf + n);
            std::fclose(f);
            return !outBytes.empty();
        }

        bool SpriteAtlas::LoadFromPng(const char* assetPath, const SpriteAtlasDesc& desc)
        {
            if (assetPath == nullptr || assetPath[0] == '\0')
            {
                DIA_LOG_ERROR("BGFX", "SpriteAtlas: no path given; keeping previous atlas");
                return false;
            }
            if (!IsValidAtlasDesc(desc))
            {
                DIA_LOG_ERROR("BGFX", "SpriteAtlas: invalid desc %ux%u cells of %u px for '%s'; keeping previous atlas",
                              static_cast<unsigned>(desc.cols), static_cast<unsigned>(desc.rows),
                              static_cast<unsigned>(desc.cellPx), assetPath);
                return false;
            }

            std::vector<unsigned char> fileBytes;
            if (!ReadFileBytes(assetPath, fileBytes))
            {
                DIA_LOG_ERROR("BGFX", "SpriteAtlas: cannot read '%s'; keeping previous atlas", assetPath);
                return false;
            }

            int iw = 0, ih = 0, channels = 0;
            unsigned char* pixels = stbi_load_from_memory(fileBytes.data(), static_cast<int>(fileBytes.size()),
                                                          &iw, &ih, &channels, 4);
            if (pixels == nullptr)
            {
                DIA_LOG_ERROR("BGFX", "SpriteAtlas: cannot decode PNG '%s'; keeping previous atlas", assetPath);
                return false;
            }

            const uint32_t w = static_cast<uint32_t>(iw);
            const uint32_t h = static_cast<uint32_t>(ih);
            if (!AtlasSizeMatches(desc, w, h))
            {
                DIA_LOG_ERROR("BGFX", "SpriteAtlas: '%s' is %ux%u but desc expects %ux%u; keeping previous atlas",
                              assetPath, w, h, AtlasWidthPx(desc), AtlasHeightPx(desc));
                stbi_image_free(pixels);
                return false;
            }

            const bool ok = Upload(pixels, desc, assetPath);
            stbi_image_free(pixels);
            return ok;
        }

        bool SpriteAtlas::CreateFromRgba8(const uint8_t* pixels, const SpriteAtlasDesc& desc)
        {
            if (pixels == nullptr)
            {
                DIA_LOG_ERROR("BGFX", "SpriteAtlas: CreateFromRgba8 got no pixels; keeping previous atlas");
                return false;
            }
            if (!IsValidAtlasDesc(desc))
            {
                DIA_LOG_ERROR("BGFX", "SpriteAtlas: invalid desc %ux%u cells of %u px for in-memory atlas; keeping previous atlas",
                              static_cast<unsigned>(desc.cols), static_cast<unsigned>(desc.rows), static_cast<unsigned>(desc.cellPx));
                return false;
            }
            return Upload(pixels, desc, "<memory>");
        }

        // Shared upload: pixels is an already size-checked RGBA8 image of the desc's dimensions.
        bool SpriteAtlas::Upload(const uint8_t* pixels, const SpriteAtlasDesc& desc, const char* what)
        {
            const uint32_t w = AtlasWidthPx(desc);
            const uint32_t h = AtlasHeightPx(desc);
            const size_t chainBytes = MipChainByteSize(w, h);
            const bgfx::Memory* mem = bgfx::alloc(static_cast<uint32_t>(chainBytes));
            const bool ok = mem != nullptr && GenerateMipChainRgba8(pixels, w, h, mem->data, chainBytes);
            if (!ok)
            {
                DIA_LOG_ERROR("BGFX", "SpriteAtlas: mip generation failed for '%s'; keeping previous atlas", what);
                return false;
            }

            // Linear data: no BGFX_TEXTURE_SRGB. Linear min/mag/mip (default), clamped.
            const uint64_t flags = BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP;
            bgfx::TextureHandle tex = bgfx::createTexture2D(static_cast<uint16_t>(w), static_cast<uint16_t>(h),
                                                            true, 1, bgfx::TextureFormat::RGBA8, flags, mem);
            if (!bgfx::isValid(tex))
            {
                DIA_LOG_ERROR("BGFX", "SpriteAtlas: bgfx::createTexture2D failed for '%s'; keeping previous atlas", what);
                return false;
            }

            Shutdown();
            mTextureIdx = tex.idx;
            mDesc       = desc;
            mMipLevels  = MipCount(w, h);
            return true;
        }

        void SpriteAtlas::Shutdown()
        {
            if (mTextureIdx != kInvalidIdx)
            {
                Dia::Bgfx::Destroy(bgfx::TextureHandle{ mTextureIdx });
                mTextureIdx = kInvalidIdx;
            }
            mDesc = SpriteAtlasDesc();
            mMipLevels = 0;
        }
    } // namespace Bgfx3D
} // namespace Dia
