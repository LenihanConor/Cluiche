#pragma once

#include <DiaMaths/Core/ResponseCurve.h>

#include <cstddef>
#include <cstdint>
#include <iterator>

// One table for the curve kind: shape ids in Dia::Maths::CurveShape order plus per-shape member names, strict ranges
// and defaults. The strict parser (AttributeSchema::FromValueSchema) and CurveToJson both read it.
namespace Dia::Attribute
{
    inline constexpr const char* kCurveShapeIds[7] =
    {
        "linear", "quadratic", "exponential", "logistic", "sine", "step", "bell"
    };
    static_assert(std::size(kCurveShapeIds) == 7, "curve shape id count must match Dia::Maths::CurveShape");
    static_assert(static_cast<int>(Dia::Maths::CurveShape::kBell) == 6, "kCurveShapeIds must follow Dia::Maths::CurveShape order");
    static_assert(static_cast<int>(Dia::Maths::CurveShape::kLinear) == 0 && static_cast<int>(Dia::Maths::CurveShape::kQuadratic) == 1
               && static_cast<int>(Dia::Maths::CurveShape::kExponential) == 2 && static_cast<int>(Dia::Maths::CurveShape::kLogistic) == 3
               && static_cast<int>(Dia::Maths::CurveShape::kSine) == 4 && static_cast<int>(Dia::Maths::CurveShape::kStep) == 5,
                  "kCurveShapeIds must follow Dia::Maths::CurveShape order");

    struct CurveMemberInfo
    {
        const char* name;
        double      lo;
        double      hi;
        bool        loExclusive;
        double      def;
    };

    struct CurveShapeInfo
    {
        uint8_t         memberCount;
        CurveMemberInfo members[2];   // [0] is the primary member (stored in the p column); bell [1] is width (w column)
    };

    // Indexed by Dia::Maths::CurveShape.
    inline constexpr CurveShapeInfo kCurveShapes[7] =
    {
        { 0, { {}, {} } },                                                                                       // linear
        { 1, { { "exponent",  0.0,   16.0, true,  2.0  }, {} } },                                                // quadratic
        { 1, { { "k",        -20.0,  20.0, false, 4.0  }, {} } },                                                // exponential
        { 1, { { "steepness", 0.0,  100.0, false, 10.0 }, {} } },                                                // logistic
        { 0, { {}, {} } },                                                                                       // sine
        { 1, { { "threshold", 0.0,    1.0, false, 0.5  }, {} } },                                                // step
        { 2, { { "centre",    0.0,    1.0, false, 0.5  }, { "width", 0.001, 1.0, false, 0.25 } } },              // bell
    };
    static_assert(std::size(kCurveShapes) == std::size(kCurveShapeIds), "shape table and id table must stay in step");

    // Column roles of the four stored columns of a curve entry (AttributeDefinition::curveRole).
    inline constexpr uint8_t kCurveRoleNone   = 0;
    inline constexpr uint8_t kCurveRoleShape  = 1;
    inline constexpr uint8_t kCurveRoleParam  = 2;
    inline constexpr uint8_t kCurveRoleWidth  = 3;
    inline constexpr uint8_t kCurveRoleInvert = 4;
}
