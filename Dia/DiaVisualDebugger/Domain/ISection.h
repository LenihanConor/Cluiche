////////////////////////////////////////////////////////////////////////////////
// Filename: ISection.h
// Description: Abstract interface for a shared debug panel section (e.g.
//              world, clock, health, viewer). Registered once by the host in
//              DebugSectionRegistry; cards reference it by id via `uses`.
//              JSON in, commands out (SD-004). No draw methods.
// Feature spec: docs/specs/applications/dia/systems/diadebugdomain/debug-section-registry.md
////////////////////////////////////////////////////////////////////////////////
#pragma once
#ifdef DIA_DEBUG

#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Json/external/json/json.h>

namespace Dia
{
    namespace VisualDebugger
    {
        class ISection
        {
        public:
            virtual ~ISection() = default;

            /// Stable machine identifier (e.g. StringCRC("world")).
            virtual Dia::Core::StringCRC GetId() const = 0;

            /// Short human-readable label shown in the panel.
            virtual const char* GetDisplayName() const = 0;

            /// Called per-frame to write section state for the panel.
            virtual void GetJSONState(Json::Value& out) = 0;

            /// Handles commands dispatched from the panel.
            virtual void OnCommand(Dia::Core::StringCRC cmd, const Json::Value& args) = 0;
        };

    } // namespace VisualDebugger
} // namespace Dia

#endif // DIA_DEBUG
