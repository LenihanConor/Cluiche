// SimRunner check types: results, requirements, inputs, and the ICheck shape.
#pragma once

#include <DraoiHexWorldSimRunner/WorldSimTrace.h>

#include <DiaCore/Containers/Arrays/DynamicArrayC.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Strings/String256.h>
#include <DiaCore/Strings/String32.h>

#include <cstdint>

namespace Draoi::HexWorld::SimRunner
{
    enum class CheckKind : uint8_t { Hard, Default };
    enum class CheckState : uint8_t { Pass, Fail, MagnitudeMiss, Pending, InvalidWorld };

    struct CheckResult
    {
        Dia::Core::StringCRC             id;
        uint8_t                          test = 0;            // 1..9
        CheckKind                        kind = CheckKind::Hard;
        CheckState                       state = CheckState::Pending;
        double                           measured = 0.0;      // NaN when not a magnitude
        double                           threshold = 0.0;
        Dia::Core::Containers::String256 detail;
        Dia::Core::Containers::String32  reopenSection;       // set on a Hard Fail, else empty
    };

    constexpr unsigned int kMaxCheckLayers = 16;
    using LayerList = Dia::Core::Containers::DynamicArrayC<LayerId, kMaxCheckLayers>;

    struct CheckRequirements
    {
        LayerList layers;               // empty = no layers needed; duplicates are harmless
        uint32_t  minWeeks = 0;
        uint32_t  firstWeek = 1;
        bool      needsComparison = false;
    };

    struct WorldInfo
    {
        Dia::Core::StringCRC world;
        const IWorldView*    view = nullptr;
    };

    struct CheckInputs
    {
        const IWorldSimTrace& primary;
        const IWorldSimTrace* comparison;   // second run; null when absent
        const WorldInfo&      world;
    };

    class ICheck
    {
    public:
        virtual ~ICheck() = default;
        virtual Dia::Core::StringCRC Id() const = 0;
        virtual uint8_t              Test() const = 0;
        virtual CheckKind            Kind() const = 0;
        virtual CheckRequirements    Requirements() const = 0;
        virtual CheckResult          Evaluate(const CheckInputs& inputs) const = 0;
    };
}
