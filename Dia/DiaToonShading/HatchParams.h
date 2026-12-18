#pragma once

// Parameters of the toon hatch technique (toon/hatch.sh: toonHatch). Every field is a tweakable attribute; the
// sidecar Testing/Data/hatch_params.schema.json owns the range and default of each (a test asserts the struct
// defaults agree). No world vocabulary (TOON-001).
//
// Uniform layout (kSlotCount = 2 vec4 slots, u_toonHatch[2] in the consumer shader; hatch.sh toonHatchParams(u_toonHatch[0], u_toonHatch[1])):
//   slot 0: x = shadeGain (how far shade shifts the target coverage; 0 = shade has no effect),
//           y = noiseAmount (0..1 jitter of stroke width, mean coverage unchanged),
//           z = crossHatchThreshold (target coverage above which the second stroke direction appears),
//           w = strokeAngle (DEGREES, direction of the primary strokes)
//   slot 1: x = crossAngleOffset (DEGREES added to strokeAngle for the cross strokes),
//           y = spacingMinPx (stroke spacing in pixels, lower end of the range; the fixed spacing until zoom-aware spacing),
//           z = spacingMaxPx (upper end of the spacing range, used by the zoom LOD blend), w = reserved (0)
// Stroke width is not a separate field: it follows from the target coverage (width = coverage x spacing).

#include <cstdint>

#include <DiaToonShading/ToonParams.h>

namespace Dia::ToonShading
{
    struct HatchParams
    {
        static constexpr uint32_t kSlotCount = 2;

        // Mirror the sidecar defaults (a test asserts they agree).
        float shadeGain           = 0.0f;
        float noiseAmount         = 0.0f;
        float crossHatchThreshold = 0.5f;
        float strokeAngle         = 45.0f;
        float crossAngleOffset    = 90.0f;
        float spacingMinPx        = 6.0f;
        float spacingMaxPx        = 12.0f;

        static void Bind(Dia::Attribute::ParamBinding<HatchParams>& b)
        {
            using Dia::Core::StringCRC;
            b.Bind(StringCRC("hatch.shadeGain"), &HatchParams::shadeGain);
            b.Bind(StringCRC("hatch.noiseAmount"), &HatchParams::noiseAmount);
            b.Bind(StringCRC("hatch.crossHatchThreshold"), &HatchParams::crossHatchThreshold);
            b.Bind(StringCRC("hatch.strokeAngle"), &HatchParams::strokeAngle);
            b.Bind(StringCRC("hatch.crossAngleOffset"), &HatchParams::crossAngleOffset);
            b.Bind(StringCRC("hatch.spacingMinPx"), &HatchParams::spacingMinPx);
            b.Bind(StringCRC("hatch.spacingMaxPx"), &HatchParams::spacingMaxPx);
        }

        void Pack(SlotWriter& out) const
        {
            out.Float(0, 0, shadeGain);
            out.Float(0, 1, noiseAmount);
            out.Float(0, 2, crossHatchThreshold);
            out.Float(0, 3, strokeAngle);
            out.Float(1, 0, crossAngleOffset);
            out.Float(1, 1, spacingMinPx);
            out.Float(1, 2, spacingMaxPx);
        }
    };
}
