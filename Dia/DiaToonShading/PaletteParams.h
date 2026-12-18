#pragma once

// Parameters of the toon palette-slot technique (toon/palette.sh: toonPaletteSlots). Every field is a tweakable
// attribute; the sidecar Testing/Data/palette_params.schema.json owns the range and default of each (a test asserts
// the struct defaults agree). No world vocabulary (TOON-001).
//
// Uniform layout (kSlotCount = 2 vec4 slots, u_toonPalette[2]; palette.sh toonPaletteParams(u_toonPalette[0], u_toonPalette[1])):
//   slot 0: x = noiseScale (noise cells per uv unit), y = secondaryThreshold (band A noise value at or above which the
//           secondary colour shows; 1 = never), z = accentThreshold (same for band B and the accent colour),
//           w = edgeSoftness (noise-value width of the band edges; 0 = hard)
//   slot 1: x = seed (offsets the noise lattice; a fixed seed gives a stable pattern), y,z,w = reserved (0)

#include <cstdint>

#include <DiaToonShading/ToonParams.h>

namespace Dia::ToonShading
{
    struct PaletteParams
    {
        static constexpr uint32_t kSlotCount = 2;

        // Mirror the sidecar defaults (a test asserts they agree). Thresholds of 1 make the default the primary colour.
        float noiseScale         = 4.0f;
        float secondaryThreshold = 1.0f;
        float accentThreshold    = 1.0f;
        float edgeSoftness       = 0.04f;
        float seed               = 0.0f;

        static void Bind(Dia::Attribute::ParamBinding<PaletteParams>& b)
        {
            using Dia::Core::StringCRC;
            b.Bind(StringCRC("palette.noiseScale"), &PaletteParams::noiseScale);
            b.Bind(StringCRC("palette.secondaryThreshold"), &PaletteParams::secondaryThreshold);
            b.Bind(StringCRC("palette.accentThreshold"), &PaletteParams::accentThreshold);
            b.Bind(StringCRC("palette.edgeSoftness"), &PaletteParams::edgeSoftness);
            b.Bind(StringCRC("palette.seed"), &PaletteParams::seed);
        }

        void Pack(SlotWriter& out) const
        {
            out.Float(0, 0, noiseScale);
            out.Float(0, 1, secondaryThreshold);
            out.Float(0, 2, accentThreshold);
            out.Float(0, 3, edgeSoftness);
            out.Float(1, 0, seed);
        }
    };
}
