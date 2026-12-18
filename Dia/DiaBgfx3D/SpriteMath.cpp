////////////////////////////////////////////////////////////////////////////////
// Filename: SpriteMath.cpp
//
// CPU reference of the Instanced Sprites shader maths. Mirrors vs_sprite_instanced.sc and
// fs_sprite_*.sc; change them together.
////////////////////////////////////////////////////////////////////////////////
#include "DiaBgfx3D/SpriteMath.h"

#include <cmath>
#include <cstring>

namespace Dia
{
    namespace Bgfx3D
    {
        namespace
        {
            float Clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
            float Mix(float a, float b, float t) { return a * (1.0f - t) + b * t; }
        }

        SpriteBillboardAxes BillboardAxes(const SpriteVec3& cameraRight, const SpriteVec3& cameraUp,
                                          const SpriteVec3& worldUp, float uprightBlend)
        {
            SpriteBillboardAxes ax;
            ax.right = cameraRight;
            SpriteVec3 u;
            u.x = Mix(cameraUp.x, worldUp.x, uprightBlend);
            u.y = Mix(cameraUp.y, worldUp.y, uprightBlend);
            u.z = Mix(cameraUp.z, worldUp.z, uprightBlend);
            const float len = std::sqrt(u.x * u.x + u.y * u.y + u.z * u.z);
            const float inv = len > 0.0f ? 1.0f / len : 0.0f;
            ax.up.x = u.x * inv; ax.up.y = u.y * inv; ax.up.z = u.z * inv;
            return ax;
        }

        SpriteVec3 BillboardCorner(const SpriteVec3& foot, float scale, const SpriteBillboardAxes& axes,
                                   float quadX, float quadY, float swayX)
        {
            const float rx = (quadX + swayX) * scale;
            const float uy = quadY * scale;
            SpriteVec3 p;
            p.x = foot.x + axes.right.x * rx + axes.up.x * uy;
            p.y = foot.y + axes.right.y * rx + axes.up.y * uy;
            p.z = foot.z + axes.right.z * rx + axes.up.z * uy;
            return p;
        }

        SpriteVec3 GroundAlignedCorner(const SpriteVec3& foot, float scale, float quadX, float quadY, float phaseSeed,
                                       const SpriteVec3& towardCamera, float depthBias)
        {
            const float ang = phaseSeed * 6.28318530718f;
            const float ca = std::cos(ang), sa = std::sin(ang);
            const float lx = quadX * scale;
            const float lz = (quadY - 0.5f) * scale;
            SpriteVec3 p;
            p.x = foot.x + lx * ca + lz * sa + towardCamera.x * depthBias;
            p.y = foot.y + towardCamera.y * depthBias;
            p.z = foot.z - lx * sa + lz * ca + towardCamera.z * depthBias;
            return p;
        }

        float SwayOffset(float time, float swayFreq, float phaseSeed, float swayPhaseScale,
                         float baseAmp, float gust, float gustAmp, float y, float falloffPower, bool rigid)
        {
            if (rigid) { return 0.0f; }
            const float amp = baseAmp + gust * gustAmp;
            return std::sin(time * swayFreq + phaseSeed * swayPhaseScale) * amp * std::pow(y, falloffPower);
        }

        float SwayOffset(float time, const SwayParams* sway, float phaseSeed, float gust, float y, bool rigid)
        {
            if (sway == nullptr) { return 0.0f; }
            return SwayOffset(time, sway->swayFreq, phaseSeed, sway->swayPhaseScale, sway->swayBaseAmp, gust,
                              sway->swayGustAmp, y, sway->swayFalloffPower, rigid);
        }

        SpriteRgba DecodePalette(const SpriteRgba& m, const SpriteRgba& primary, const SpriteRgba& secondary,
                                 const SpriteRgba& accent, const SpriteRgba& inkColour)
        {
            const float ink = Clamp01(1.0f - (m.r + m.g + m.b));
            SpriteRgba out;
            out.r = Mix(primary.r * m.r + secondary.r * m.g + accent.r * m.b, inkColour.r, ink);
            out.g = Mix(primary.g * m.r + secondary.g * m.g + accent.g * m.b, inkColour.g, ink);
            out.b = Mix(primary.b * m.r + secondary.b * m.g + accent.b * m.b, inkColour.b, ink);
            out.a = m.a;
            return out;
        }

        SpriteRgba DecodeDirectColour(const SpriteRgba& texel, const SpriteRgba& tint)
        {
            SpriteRgba out;
            out.r = texel.r * tint.r;
            out.g = texel.g * tint.g;
            out.b = texel.b * tint.b;
            out.a = texel.a * tint.a;
            return out;
        }

        bool CutoutPasses(float alpha, float cutoff) { return !(alpha < cutoff); }

        SpritePaletteSlots ResolvePaletteSlots(const SpriteInstance& inst, const uint32_t* table, uint32_t count, uint32_t inkRgba8)
        {
            SpritePaletteSlots s;
            if ((inst.flags & kSpriteFlagUsePaletteTable) == 0 || (inst.flags & kSpriteFlagDirectColour) != 0)
            {
                s.primary = UnpackRgba8(inst.primary);
                s.secondary = UnpackRgba8(inst.secondary);
                s.accent = UnpackRgba8(inst.accent);
                return s;
            }
            if (table == nullptr || inst.primary >= count)
            {
                const SpriteRgba ink = UnpackRgba8(inkRgba8);
                s.primary = s.secondary = s.accent = ink;
                s.wasInvalid = true;
                return s;
            }
            s.primary = UnpackRgba8(table[inst.primary * 3u + 0u]);
            s.secondary = UnpackRgba8(table[inst.primary * 3u + 1u]);
            s.accent = UnpackRgba8(table[inst.primary * 3u + 2u]);
            return s;
        }

        uint32_t PackAtlasIndexFlags(uint16_t atlasIndex, uint16_t flags)
        {
            return static_cast<uint32_t>(atlasIndex) | (static_cast<uint32_t>(flags) << 16);
        }
        uint16_t UnpackAtlasIndex(uint32_t word) { return static_cast<uint16_t>(word & 0xFFFFu); }
        uint16_t UnpackFlags(uint32_t word) { return static_cast<uint16_t>(word >> 16); }

        SpriteRgba UnpackRgba8(uint32_t word)
        {
            SpriteRgba c;
            c.r = static_cast<float>(word & 0xFFu) * (1.0f / 255.0f);
            c.g = static_cast<float>((word >> 8) & 0xFFu) * (1.0f / 255.0f);
            c.b = static_cast<float>((word >> 16) & 0xFFu) * (1.0f / 255.0f);
            c.a = static_cast<float>((word >> 24) & 0xFFu) * (1.0f / 255.0f);
            return c;
        }

        void PackInstanceLanes(const SpriteInstance& inst, SpriteLane outLanes[3])
        {
            // The GPU reads the 48-byte record as three consecutive 16-byte lanes: a straight copy.
            static_assert(sizeof(SpriteLane) * 3 == sizeof(SpriteInstance), "three lanes == one record");
            std::memcpy(outLanes, &inst, sizeof(SpriteInstance));
        }

        void UnpackInstanceLanes(const SpriteLane lanes[3], SpriteInstance& outInst)
        {
            std::memcpy(&outInst, lanes, sizeof(SpriteInstance));
        }
    } // namespace Bgfx3D
} // namespace Dia
