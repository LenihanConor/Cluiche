////////////////////////////////////////////////////////////////////////////////
// Filename: SpriteInstance.h
//
// Per-instance record for Instanced Sprites (Feature B). 48 bytes: bgfx requires the
// instance stride to be a multiple of 16, so the 36-byte payload is padded.
// No bgfx types (RB-006); no STL (PD-004).
////////////////////////////////////////////////////////////////////////////////
#pragma once

#include <cstddef>
#include <cstdint>

namespace Dia
{
    namespace Bgfx3D
    {
        constexpr uint16_t kSpriteFlagRigid          = 1u << 0; // no sway
        constexpr uint16_t kSpriteFlagFlipX          = 1u << 1;
        constexpr uint16_t kSpriteFlagUsePaletteTable = 1u << 2; // primary is a palette-table index
        constexpr uint16_t kSpriteFlagGroundAligned  = 1u << 3; // flat on the xz ground plane, centred on the foot, never sways
        constexpr uint16_t kSpriteFlagDirectColour   = 1u << 4; // texel RGB is the final colour, primary is an RGBA8 tint (usePaletteTable ignored)

        // Sway tuning, passed to SpriteInstanceRenderer::Draw only for sets that sway (vegetation).
        // A set drawn with no SwayParams pays no sway cost (no sway maths, no gust sample).
        struct SwayParams
        {
            float swayFreq = 1.6f, swayBaseAmp = 0.0f, swayGustAmp = 0.0f;
            float swayPhaseScale = 40.0f, swayFalloffPower = 2.0f;
        };

        struct SpriteInstance
        {
            float    x, y, z;                    // foot position, world
            float    scale;                      // world units tall
            uint16_t atlasIndex;                 // cell in the atlas grid
            uint16_t flags;                      // kSpriteFlag* bits
            float    phaseSeed;                  // 0..1: sway phase, aux value
            uint32_t primary, secondary, accent; // RGBA8 palette slots; with UsePaletteTable, primary is a table index and the others are ignored
            uint32_t reserved[3];                // padding to 48, zero; spare for rotation or tint
        };

        static_assert(sizeof(SpriteInstance) == 48, "SpriteInstance must be 48 bytes (bgfx stride multiple of 16)");
        static_assert(sizeof(SpriteInstance) % 16 == 0, "bgfx instance stride must be a multiple of 16");
        static_assert(offsetof(SpriteInstance, x) == 0, "x offset");
        static_assert(offsetof(SpriteInstance, y) == 4, "y offset");
        static_assert(offsetof(SpriteInstance, z) == 8, "z offset");
        static_assert(offsetof(SpriteInstance, scale) == 12, "scale offset");
        static_assert(offsetof(SpriteInstance, atlasIndex) == 16, "atlasIndex offset");
        static_assert(offsetof(SpriteInstance, flags) == 18, "flags offset");
        static_assert(offsetof(SpriteInstance, phaseSeed) == 20, "phaseSeed offset");
        static_assert(offsetof(SpriteInstance, primary) == 24, "primary offset");
        static_assert(offsetof(SpriteInstance, secondary) == 28, "secondary offset");
        static_assert(offsetof(SpriteInstance, accent) == 32, "accent offset");
        static_assert(offsetof(SpriteInstance, reserved) == 36, "reserved offset");

        enum class SpriteLayer : uint8_t
        {
            Cutout,
            Translucent,
            Decal,   // depth test, no depth write, blend; drawn on the pipeline `decal` layer (home of groundAligned sprites)
        };
        constexpr uint32_t kSpriteLayerCount = 3;
    } // namespace Bgfx3D
} // namespace Dia
