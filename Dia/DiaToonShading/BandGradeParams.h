#pragma once

// Parameters of the toon band-grade technique (toon/grade.sh: toonBandGrade). Every field is a tweakable attribute; the
// sidecar Testing/Data/band_grade_params.schema.json owns the range and default of each (a test asserts the struct
// defaults agree). No world vocabulary (TOON-001).
//
// Uniform layout (kSlotCount = 3 vec4 slots, u_toonBandGrade[3]; grade.sh toonBandGradeParams(u_toonBandGrade[0], [1], [2])):
//   slot 0: x,y,z,w = threshold0..3 (value at which band 0..3 starts; ascending)
//   slot 1: x,y,z,w = sat0..3 (additive HSL saturation change inside band 0..3)
//   slot 2: x = width (transition width centred on each threshold; 0 = hard step), y = bareThreshold,
//           z = bareStrength (0..1 blend toward the bare colour above bareThreshold), w = reserved (0)

#include <cstdint>

#include <DiaToonShading/ToonParams.h>

namespace Dia::ToonShading
{
    struct BandGradeParams
    {
        static constexpr uint32_t kSlotCount = 3;

        // Mirror the sidecar defaults (a test asserts they agree). All changes 0 and bare strength 0: the identity.
        float threshold0 = 0.2f, threshold1 = 0.4f, threshold2 = 0.6f, threshold3 = 0.8f;
        float sat0 = 0.0f, sat1 = 0.0f, sat2 = 0.0f, sat3 = 0.0f;
        float width         = 0.05f;
        float bareThreshold = 0.8f;
        float bareStrength  = 0.0f;

        static void Bind(Dia::Attribute::ParamBinding<BandGradeParams>& b)
        {
            using Dia::Core::StringCRC;
            b.Bind(StringCRC("bandGrade.threshold0"), &BandGradeParams::threshold0);
            b.Bind(StringCRC("bandGrade.threshold1"), &BandGradeParams::threshold1);
            b.Bind(StringCRC("bandGrade.threshold2"), &BandGradeParams::threshold2);
            b.Bind(StringCRC("bandGrade.threshold3"), &BandGradeParams::threshold3);
            b.Bind(StringCRC("bandGrade.sat0"), &BandGradeParams::sat0);
            b.Bind(StringCRC("bandGrade.sat1"), &BandGradeParams::sat1);
            b.Bind(StringCRC("bandGrade.sat2"), &BandGradeParams::sat2);
            b.Bind(StringCRC("bandGrade.sat3"), &BandGradeParams::sat3);
            b.Bind(StringCRC("bandGrade.width"), &BandGradeParams::width);
            b.Bind(StringCRC("bandGrade.bareThreshold"), &BandGradeParams::bareThreshold);
            b.Bind(StringCRC("bandGrade.bareStrength"), &BandGradeParams::bareStrength);
        }

        void Pack(SlotWriter& out) const
        {
            out.Float(0, 0, threshold0); out.Float(0, 1, threshold1); out.Float(0, 2, threshold2); out.Float(0, 3, threshold3);
            out.Float(1, 0, sat0); out.Float(1, 1, sat1); out.Float(1, 2, sat2); out.Float(1, 3, sat3);
            out.Float(2, 0, width);
            out.Float(2, 1, bareThreshold);
            out.Float(2, 2, bareStrength);
        }
    };
}
