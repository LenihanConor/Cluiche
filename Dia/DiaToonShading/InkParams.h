#pragma once

// Parameters of the toon ink techniques (toon/ink.sh: toonIsoInk, toonEdgeInk). Every field is a tweakable attribute;
// the sidecar Testing/Data/ink_params.schema.json owns the range and default of each (a test asserts the struct
// defaults agree). No world vocabulary (TOON-001).
//
// Uniform layout (kSlotCount = 1 vec4 slot, u_toonInk[1] in the consumer shader; ink.sh toonInkParams(u_toonInk[0])):
//   slot 0: x = widthVariation (0 none .. 1 width swings between 0 and 2x), y = noiseScale (noise cells per noiseUv unit),
//           z = edgeThreshold (margin value at and above which edge ink is off), w = softness (anti-alias ramp, pixels)

#include <cstdint>

#include <DiaToonShading/ToonParams.h>

namespace Dia::ToonShading
{
    struct InkParams
    {
        static constexpr uint32_t kSlotCount = 1;

        // Mirror the sidecar defaults (a test asserts they agree).
        float widthVariation = 0.25f;
        float noiseScale     = 8.0f;
        float edgeThreshold  = 0.25f;
        float softness       = 1.0f;

        static void Bind(Dia::Attribute::ParamBinding<InkParams>& b)
        {
            using Dia::Core::StringCRC;
            b.Bind(StringCRC("ink.widthVariation"), &InkParams::widthVariation);
            b.Bind(StringCRC("ink.noiseScale"), &InkParams::noiseScale);
            b.Bind(StringCRC("ink.edgeThreshold"), &InkParams::edgeThreshold);
            b.Bind(StringCRC("ink.softness"), &InkParams::softness);
        }

        void Pack(SlotWriter& out) const
        {
            out.Float(0, 0, widthVariation);
            out.Float(0, 1, noiseScale);
            out.Float(0, 2, edgeThreshold);
            out.Float(0, 3, softness);
        }
    };
}
