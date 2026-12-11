////////////////////////////////////////////////////////////////////////////////
// Filename: SpriteAtlas.h
//
// Grid atlas of palette-masked sprites (Feature B, Instanced Sprites). Loaded from a PNG
// and uploaded with a full CPU-generated mip chain. The atlas is NOT sRGB-decoded and NOT
// premultiplied: the mask channels are data, so mips average linearly on the raw bytes.
//
// The pure CPU parts (desc validation, cell mapping, UV rects, mip generation) are free
// functions with no bgfx dependency. No backend types appear in this header (RB-006).
////////////////////////////////////////////////////////////////////////////////
#pragma once

#include <cstddef>
#include <cstdint>

namespace Dia
{
    namespace Bgfx3D
    {
        constexpr uint32_t kMaxAtlasTextureSize = 8192;

        struct SpriteAtlasDesc
        {
            uint16_t cols   = 0;
            uint16_t rows   = 0;
            uint16_t cellPx = 0;
        };

        // UV rectangle of one cell. Origin is the image's top-left: u grows right, v grows
        // DOWN the image (row 0 of the PNG is v = 0). Adjacent cells share edges exactly.
        struct SpriteUvRect
        {
            float u0 = 0.0f, v0 = 0.0f, u1 = 0.0f, v1 = 0.0f;
        };

        // ---- Pure CPU part --------------------------------------------------------------

        // cols, rows, cellPx all > 0 and both texture dimensions <= kMaxAtlasTextureSize.
        bool IsValidAtlasDesc(const SpriteAtlasDesc& desc);
        uint32_t AtlasWidthPx(const SpriteAtlasDesc& desc);   // cols * cellPx
        uint32_t AtlasHeightPx(const SpriteAtlasDesc& desc);  // rows * cellPx
        // Bytes of the level-0 RGBA8 image of a valid desc (width * height * 4); 0 for an invalid desc.
        size_t AtlasRgba8ByteSize(const SpriteAtlasDesc& desc);
        // Valid desc and decoded image size equal to cols*cellPx x rows*cellPx.
        bool AtlasSizeMatches(const SpriteAtlasDesc& desc, uint32_t imageW, uint32_t imageH);

        // index -> (index % cols, index / cols). Only meaningful when IsValidIndex.
        bool IsValidIndex(uint32_t index, const SpriteAtlasDesc& desc);
        void CellColRow(uint32_t index, const SpriteAtlasDesc& desc, uint32_t& outCol, uint32_t& outRow);
        // Returns false (outRect zeroed) for an invalid index or desc.
        bool CellUvRect(uint32_t index, const SpriteAtlasDesc& desc, SpriteUvRect& outRect);

        // floor(log2(max(w, h))) + 1; 0 for a zero dimension.
        uint32_t MipCount(uint32_t w, uint32_t h);
        // Dimension of a mip level (max(1, dim >> level)).
        uint32_t MipDim(uint32_t dim, uint32_t level);
        // Total bytes of all levels (level 0 included) of an RGBA8 chain, tightly packed.
        size_t MipChainByteSize(uint32_t w, uint32_t h);

        // Writes the whole chain (level 0 copied, then each level box-filtered from the
        // previous) contiguously into out. Raw-byte linear average of all four channels (no
        // sRGB conversion, no premultiply); odd sizes clamp the second sample to the edge.
        // Rounds to nearest. Returns false if src/out is null, a dimension is zero, or
        // outBytes < MipChainByteSize(w, h).
        bool GenerateMipChainRgba8(const uint8_t* src, uint32_t w, uint32_t h, uint8_t* out, size_t outBytes);

        // ---- GPU part (render thread, after bgfx::init) ---------------------------------

        class SpriteAtlas
        {
        public:
            SpriteAtlas() = default;
            ~SpriteAtlas() { Shutdown(); }
            SpriteAtlas(const SpriteAtlas&) = delete;
            SpriteAtlas& operator=(const SpriteAtlas&) = delete;

            // Decodes the PNG to RGBA8, checks it against desc, generates mips and uploads a
            // non-sRGB, linear/mip-linear, clamped texture. On any failure logs on channel
            // BGFX, returns false and leaves a previously loaded atlas untouched.
            bool LoadFromPng(const char* assetPath, const SpriteAtlasDesc& desc);
            // Same upload path from an in-memory image (tightly packed RGBA8, row 0 = top, exactly
            // AtlasRgba8ByteSize(desc) bytes), e.g. a procedural atlas. Same failure behaviour.
            bool CreateFromRgba8(const uint8_t* pixels, const SpriteAtlasDesc& desc);
            void Shutdown();

            bool IsValid() const { return mTextureIdx != kInvalidIdx; }
            // bgfx::TextureHandle::idx (kInvalidIdx when not loaded).
            uint16_t TextureIdx() const { return mTextureIdx; }
            const SpriteAtlasDesc& Desc() const { return mDesc; }
            uint32_t MipLevels() const { return mMipLevels; }

            static constexpr uint16_t kInvalidIdx = 0xFFFF;

        private:
            bool Upload(const uint8_t* pixels, const SpriteAtlasDesc& desc, const char* what);

            uint16_t        mTextureIdx = kInvalidIdx;
            SpriteAtlasDesc mDesc;
            uint32_t        mMipLevels = 0;
        };
    } // namespace Bgfx3D
} // namespace Dia
