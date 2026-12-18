#pragma once

// Sample technique parameters for the convention tests (neutral names, TOON-001). Real techniques add their own
// struct next to their shader include; this one only exercises the convention.
//
// Uniform layout (kSlotCount = 2 vec4 slots, u_toonParams[2] in the test shader):
//   slot 0: x = strength, y = width, z = threshold, w = enabled (0 or 1)
//   slot 1: x = steps (as float), y = mode ordinal (FLAT 0, SOFT 1, WARP 2), z, w = reserved (0)
// Sidecar: Testing/Data/sample_params.schema.json (owns range and default per field).

#include <cstdint>

#include <DiaToonShading/ToonParams.h>

namespace Dia::ToonShading
{
    enum class SampleMode : int32_t { Flat = 0, Soft = 1, Warp = 2 };

    struct SampleParams
    {
        static constexpr uint32_t kSlotCount = 2;

        // Mirror the sidecar defaults (a test asserts they agree).
        float      strength  = 0.5f;
        float      width     = 2.0f;
        float      threshold = 0.3f;
        bool       enabled   = true;
        int32_t    steps     = 4;
        SampleMode mode      = SampleMode::Soft;

        static void Bind(Dia::Attribute::ParamBinding<SampleParams>& b)
        {
            using Dia::Core::StringCRC;
            b.Bind(StringCRC("sample.strength"), &SampleParams::strength);
            b.Bind(StringCRC("sample.width"), &SampleParams::width);
            b.Bind(StringCRC("sample.threshold"), &SampleParams::threshold);
            b.Bind(StringCRC("sample.enabled"), &SampleParams::enabled);
            b.Bind(StringCRC("sample.steps"), &SampleParams::steps);
            b.BindEnum(StringCRC("sample.mode"), &SampleParams::mode);
        }

        void Pack(SlotWriter& out) const
        {
            out.Float(0, 0, strength);
            out.Float(0, 1, width);
            out.Float(0, 2, threshold);
            out.Bool(0, 3, enabled);
            out.Int(1, 0, steps);
            out.Int(1, 1, static_cast<int32_t>(mode));
        }
    };
}
