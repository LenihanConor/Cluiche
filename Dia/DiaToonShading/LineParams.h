#pragma once

// Parameters of the toon line techniques (toon/lines.sh: toonFormLine, toonContour). Every field is a tweakable
// attribute; the sidecar Testing/Data/line_params.schema.json owns the range and default of each (a test asserts the
// struct defaults agree). No world vocabulary (TOON-001).
//
// Uniform layout (kSlotCount = 1 vec4 slot, u_toonLine[1] in the consumer shader; lines.sh toonLineParams(u_toonLine[0])):
//   slot 0: x = softness (anti-alias ramp, pixels), y = formLineBias (n.l value the form line sits at; 0 = terminator),
//           z = contourOffset (height shift of the contour phase), w = unused

#include <cstdint>

#include <DiaToonShading/ToonParams.h>

namespace Dia::ToonShading
{
    struct LineParams
    {
        static constexpr uint32_t kSlotCount = 1;

        // Mirror the sidecar defaults (a test asserts they agree).
        float softness      = 1.0f;
        float formLineBias  = 0.0f;
        float contourOffset = 0.0f;

        static void Bind(Dia::Attribute::ParamBinding<LineParams>& b)
        {
            using Dia::Core::StringCRC;
            b.Bind(StringCRC("line.softness"), &LineParams::softness);
            b.Bind(StringCRC("line.formLineBias"), &LineParams::formLineBias);
            b.Bind(StringCRC("line.contourOffset"), &LineParams::contourOffset);
        }

        void Pack(SlotWriter& out) const
        {
            out.Float(0, 0, softness);
            out.Float(0, 1, formLineBias);
            out.Float(0, 2, contourOffset);
        }
    };
}
