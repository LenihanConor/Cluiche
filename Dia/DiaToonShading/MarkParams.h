#pragma once

// Parameters of the toon marks technique (toon/marks.sh: toonMarks). Every field is a tweakable attribute; the
// sidecar Testing/Data/mark_params.schema.json owns the range and default of each (a test asserts the struct defaults
// agree). No world vocabulary (TOON-001). Density is a function argument, not a field.
//
// Uniform layout (kSlotCount = 4 vec4 slots, u_toonMarks[4]; marks.sh toonMarkParams(u_toonMarks[0..3])):
//   slot 0: x = cellSize (world units per mark cell; also the vein noise period), y = positionJitter (0..1 of a cell),
//           z = angle (DEGREES, base direction), w = angleJitter (DEGREES, +/- random per mark)
//   slot 1: x = tickLength (half length, cell fraction), y = strokeLength (half length, cell fraction),
//           z = dotRadius (cell fraction), w = speckRadiusPx (pixels)
//   slot 2: x = lineWidthPx (tick/stroke width in pixels), y = veinWidth (half width in noise value at density 1),
//           z = veinSoftness (noise-value edge width), w = minCellPx (marks vanish at or below this cell size in pixels)
//   slot 3: x = fullCellPx (marks are at full strength from this cell size in pixels), y = seed, z,w = reserved (0)

#include <cstdint>

#include <DiaToonShading/ToonParams.h>

namespace Dia::ToonShading
{
    struct MarkParams
    {
        static constexpr uint32_t kSlotCount = 4;

        // Mirror the sidecar defaults (a test asserts they agree).
        float cellSize       = 0.2f;
        float positionJitter = 0.5f;
        float angle          = 0.0f;
        float angleJitter    = 40.0f;
        float tickLength     = 0.3f;
        float strokeLength   = 0.5f;
        float dotRadius      = 0.15f;
        float speckRadiusPx  = 0.75f;
        float lineWidthPx    = 1.5f;
        float veinWidth      = 0.05f;
        float veinSoftness   = 0.01f;
        float minCellPx      = 5.0f;
        float fullCellPx     = 9.0f;
        float seed           = 0.0f;

        static void Bind(Dia::Attribute::ParamBinding<MarkParams>& b)
        {
            using Dia::Core::StringCRC;
            b.Bind(StringCRC("marks.cellSize"), &MarkParams::cellSize);
            b.Bind(StringCRC("marks.positionJitter"), &MarkParams::positionJitter);
            b.Bind(StringCRC("marks.angle"), &MarkParams::angle);
            b.Bind(StringCRC("marks.angleJitter"), &MarkParams::angleJitter);
            b.Bind(StringCRC("marks.tickLength"), &MarkParams::tickLength);
            b.Bind(StringCRC("marks.strokeLength"), &MarkParams::strokeLength);
            b.Bind(StringCRC("marks.dotRadius"), &MarkParams::dotRadius);
            b.Bind(StringCRC("marks.speckRadiusPx"), &MarkParams::speckRadiusPx);
            b.Bind(StringCRC("marks.lineWidthPx"), &MarkParams::lineWidthPx);
            b.Bind(StringCRC("marks.veinWidth"), &MarkParams::veinWidth);
            b.Bind(StringCRC("marks.veinSoftness"), &MarkParams::veinSoftness);
            b.Bind(StringCRC("marks.minCellPx"), &MarkParams::minCellPx);
            b.Bind(StringCRC("marks.fullCellPx"), &MarkParams::fullCellPx);
            b.Bind(StringCRC("marks.seed"), &MarkParams::seed);
        }

        void Pack(SlotWriter& out) const
        {
            out.Float(0, 0, cellSize);
            out.Float(0, 1, positionJitter);
            out.Float(0, 2, angle);
            out.Float(0, 3, angleJitter);
            out.Float(1, 0, tickLength);
            out.Float(1, 1, strokeLength);
            out.Float(1, 2, dotRadius);
            out.Float(1, 3, speckRadiusPx);
            out.Float(2, 0, lineWidthPx);
            out.Float(2, 1, veinWidth);
            out.Float(2, 2, veinSoftness);
            out.Float(2, 3, minCellPx);
            out.Float(3, 0, fullCellPx);
            out.Float(3, 1, seed);
        }
    };
}
