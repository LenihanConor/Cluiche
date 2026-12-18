////////////////////////////////////////////////////////////////////////////////
// Filename: SpriteMath.h
//
// CPU reference of the Instanced Sprites shader maths (Shaders/3d/vs_sprite_instanced.sc,
// fs_sprite_cutout.sc, fs_sprite_translucent.sc). Unit-tested twin: it verifies the maths and
// the instance-record lane packing, NOT the shader text. Keep both in step.
// No bgfx types (RB-006); no STL (PD-004).
////////////////////////////////////////////////////////////////////////////////
#pragma once

#include <DiaBgfx3D/SpriteInstance.h>

#include <cstdint>

namespace Dia
{
    namespace Bgfx3D
    {
        struct SpriteVec3 { float x = 0.0f, y = 0.0f, z = 0.0f; };
        struct SpriteRgba { float r = 0.0f, g = 0.0f, b = 0.0f, a = 0.0f; };
        // One bgfx instance-data lane (vec4 i_dataN): 16 bytes, stored as raw 32-bit words.
        struct SpriteLane { uint32_t w[4]; };

        struct SpriteBillboardAxes { SpriteVec3 right; SpriteVec3 up; };

        // right = cameraRight; up = normalize(mix(cameraUp, worldUp, uprightBlend)).
        SpriteBillboardAxes BillboardAxes(const SpriteVec3& cameraRight, const SpriteVec3& cameraUp,
                                          const SpriteVec3& worldUp, float uprightBlend);

        // foot + right*((qx + swayX)*scale) + up*(qy*scale); qx in [-0.5,0.5], qy in [0,1].
        SpriteVec3 BillboardCorner(const SpriteVec3& foot, float scale, const SpriteBillboardAxes& axes,
                                   float quadX, float quadY, float swayX);

        // groundAligned corner: the quad lies flat on the xz plane at foot.y, CENTRED on the foot, side `scale`,
        // rotated about +y by phaseSeed*2pi (x' = lx*cos + lz*sin, z' = -lx*sin + lz*cos with lx = quadX*scale,
        // lz = (quadY-0.5)*scale), then pulled `depthBias` world units along towardCamera (unit, = cross(right, up)).
        // Never sways. quadX in [-0.5,0.5], quadY in [0,1].
        SpriteVec3 GroundAlignedCorner(const SpriteVec3& foot, float scale, float quadX, float quadY, float phaseSeed,
                                       const SpriteVec3& towardCamera, float depthBias);

        // sin(time*freq + phaseSeed*phaseScale) * (baseAmp + gust*gustAmp) * y^falloffPower; 0 when rigid.
        float SwayOffset(float time, float swayFreq, float phaseSeed, float swayPhaseScale,
                         float baseAmp, float gust, float gustAmp, float y, float falloffPower, bool rigid);

        // Same, from SwayParams; a null `sway` (a Draw with no SwayParams) returns 0.
        float SwayOffset(float time, const SwayParams* sway, float phaseSeed, float gust, float y, bool rigid);

        // m = mask.rgb; ink = clamp(1-(r+g+b),0,1); colour = p*r + s*g + a*b; final = mix(colour, inkColour, ink); alpha = mask.a.
        SpriteRgba DecodePalette(const SpriteRgba& maskRgba, const SpriteRgba& primary, const SpriteRgba& secondary,
                                 const SpriteRgba& accent, const SpriteRgba& inkColour);

        // directColour: final rgb = texel.rgb * tint.rgb (no palette, no ink: black stays black), alpha = texel.a * tint.a.
        SpriteRgba DecodeDirectColour(const SpriteRgba& texel, const SpriteRgba& tint);

        // Resolved palette slots of one instance. Without kSpriteFlagUsePaletteTable they are the
        // instance's own primary/secondary/accent. With it, `primary` indexes the table (3 RGBA8 words per
        // entry: primary, secondary, accent; secondary/accent of the instance are ignored). An index >=
        // count (or a null table) resolves all three slots to the ink colour and sets wasInvalid.
        struct SpritePaletteSlots
        {
            SpriteRgba primary, secondary, accent;
            bool wasInvalid = false;
        };
        SpritePaletteSlots ResolvePaletteSlots(const SpriteInstance& inst, const uint32_t* table, uint32_t count, uint32_t inkRgba8);

        // Cutout keeps the fragment when alpha >= cutoff.
        bool CutoutPasses(float alpha, float cutoff);

        // Lane word 0 of i_data1 = atlasIndex (low 16) | flags (high 16).
        uint32_t PackAtlasIndexFlags(uint16_t atlasIndex, uint16_t flags);
        uint16_t UnpackAtlasIndex(uint32_t word);
        uint16_t UnpackFlags(uint32_t word);
        // RGBA8 word: r = bits 0-7, g = 8-15, b = 16-23, a = 24-31; result 0..1.
        SpriteRgba UnpackRgba8(uint32_t word);

        // Instance record -> three vec4 lanes exactly as the GPU receives them:
        //  lane0 = (x, y, z, scale)  lane1 = (atlasIndex|flags<<16, phaseSeed, primary, secondary)
        //  lane2 = (accent, reserved0, reserved1, reserved2)
        void PackInstanceLanes(const SpriteInstance& inst, SpriteLane outLanes[3]);
        void UnpackInstanceLanes(const SpriteLane lanes[3], SpriteInstance& outInst);
    } // namespace Bgfx3D
} // namespace Dia
