#pragma once

// Parameters of the toon grade cross-fade technique (toon/grade.sh: toonGradeCrossFade): four grade presets, each a
// blend mode, a colour and a strength. Every field is a tweakable attribute; the sidecar
// Testing/Data/grade_presets_params.schema.json owns the range and default of each (a test asserts the struct defaults
// agree). No world vocabulary (TOON-001).
//
// Uniform layout (kSlotCount = 5 vec4 slots, u_toonGradePresets[5]; grade.sh toonGradePresetsParams(u_toonGradePresets[0..4])):
//   slot i (0..3): x,y,z = preset i colour r,g,b; w = preset i strength (0..1)
//   slot 4: x,y,z,w = preset 0..3 mode (0 screen, 1 multiply)

#include <cstdint>

#include <DiaToonShading/ToonParams.h>

namespace Dia::ToonShading
{
    struct GradePresetsParams
    {
        static constexpr uint32_t kSlotCount = 5;

        static constexpr float kModeScreen = 0.0f;
        static constexpr float kModeMultiply = 1.0f;

        // Mirror the sidecar defaults (a test asserts they agree). Every strength 0: the identity.
        float preset0Mode = kModeScreen, preset0R = 0.5f, preset0G = 0.5f, preset0B = 0.5f, preset0Strength = 0.0f;
        float preset1Mode = kModeScreen, preset1R = 0.5f, preset1G = 0.5f, preset1B = 0.5f, preset1Strength = 0.0f;
        float preset2Mode = kModeScreen, preset2R = 0.5f, preset2G = 0.5f, preset2B = 0.5f, preset2Strength = 0.0f;
        float preset3Mode = kModeScreen, preset3R = 0.5f, preset3G = 0.5f, preset3B = 0.5f, preset3Strength = 0.0f;

        static void Bind(Dia::Attribute::ParamBinding<GradePresetsParams>& b)
        {
            using Dia::Core::StringCRC;
            b.Bind(StringCRC("gradePresets.preset0.mode"), &GradePresetsParams::preset0Mode);
            b.Bind(StringCRC("gradePresets.preset0.r"), &GradePresetsParams::preset0R);
            b.Bind(StringCRC("gradePresets.preset0.g"), &GradePresetsParams::preset0G);
            b.Bind(StringCRC("gradePresets.preset0.b"), &GradePresetsParams::preset0B);
            b.Bind(StringCRC("gradePresets.preset0.strength"), &GradePresetsParams::preset0Strength);
            b.Bind(StringCRC("gradePresets.preset1.mode"), &GradePresetsParams::preset1Mode);
            b.Bind(StringCRC("gradePresets.preset1.r"), &GradePresetsParams::preset1R);
            b.Bind(StringCRC("gradePresets.preset1.g"), &GradePresetsParams::preset1G);
            b.Bind(StringCRC("gradePresets.preset1.b"), &GradePresetsParams::preset1B);
            b.Bind(StringCRC("gradePresets.preset1.strength"), &GradePresetsParams::preset1Strength);
            b.Bind(StringCRC("gradePresets.preset2.mode"), &GradePresetsParams::preset2Mode);
            b.Bind(StringCRC("gradePresets.preset2.r"), &GradePresetsParams::preset2R);
            b.Bind(StringCRC("gradePresets.preset2.g"), &GradePresetsParams::preset2G);
            b.Bind(StringCRC("gradePresets.preset2.b"), &GradePresetsParams::preset2B);
            b.Bind(StringCRC("gradePresets.preset2.strength"), &GradePresetsParams::preset2Strength);
            b.Bind(StringCRC("gradePresets.preset3.mode"), &GradePresetsParams::preset3Mode);
            b.Bind(StringCRC("gradePresets.preset3.r"), &GradePresetsParams::preset3R);
            b.Bind(StringCRC("gradePresets.preset3.g"), &GradePresetsParams::preset3G);
            b.Bind(StringCRC("gradePresets.preset3.b"), &GradePresetsParams::preset3B);
            b.Bind(StringCRC("gradePresets.preset3.strength"), &GradePresetsParams::preset3Strength);
        }

        void Pack(SlotWriter& out) const
        {
            out.Float(0, 0, preset0R); out.Float(0, 1, preset0G); out.Float(0, 2, preset0B); out.Float(0, 3, preset0Strength);
            out.Float(1, 0, preset1R); out.Float(1, 1, preset1G); out.Float(1, 2, preset1B); out.Float(1, 3, preset1Strength);
            out.Float(2, 0, preset2R); out.Float(2, 1, preset2G); out.Float(2, 2, preset2B); out.Float(2, 3, preset2Strength);
            out.Float(3, 0, preset3R); out.Float(3, 1, preset3G); out.Float(3, 2, preset3B); out.Float(3, 3, preset3Strength);
            out.Float(4, 0, preset0Mode); out.Float(4, 1, preset1Mode); out.Float(4, 2, preset2Mode); out.Float(4, 3, preset3Mode);
        }
    };
}
