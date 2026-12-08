////////////////////////////////////////////////////////////////////////////////
// Filename: DebugSectionJson.h
// Description: Deterministic, tier-neutral JSON export of the section registry
//              and tool descriptors. Consumed by the Inspector and Editor; no
//              panel-specific (layout / colour) fields.
//              Ids are written as the numeric CRC value; descriptors also carry
//              `systemName`. Dead references are listed under `unresolved`
//              (one DIA_LOG_WARNING per descriptor), never dropped silently.
// Feature spec: docs/specs/applications/dia/systems/diadebugdomain/debug-section-registry.md (AC 8)
////////////////////////////////////////////////////////////////////////////////
#pragma once

#ifdef DIA_DEBUG

#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Json/external/json/json.h>
#include <DiaVisualDebugger/Domain/DebugSectionRegistry.h>
#include <DiaVisualDebugger/Domain/ToolDescriptor.h>

namespace Dia
{
    namespace VisualDebugger
    {
        enum class ToolRefKind
        {
            kLayer,
            kParam,
            kCommand,
            kMetric
        };

        // Caller-supplied seam: checks the id still exists in the owning registry
        // (cell layers, DiaAttribute sidecar, DiaAPI commands, metrics).
        class IToolRefResolver
        {
        public:
            virtual ~IToolRefResolver() = default;
            virtual bool IsResolved(ToolRefKind kind, Dia::Core::StringCRC id) const = 0;
        };

        // out: system, systemName, layers, params, commands, metrics (resolved only),
        // overlays, cellRows (always), unresolved [{kind,id,label}].
        void WriteToolDescriptorJSON(const ToolDescriptor& d, const IToolRefResolver& resolver, Json::Value& out);

        // out: { "sections": [ {id, name, state, contributions:[{owner,kind,id,label}]} ] }
        void WriteSectionRegistryJSON(const DebugSectionRegistry& r, Json::Value& out);

        // out: { "descriptors": [ ... ] } in registration order.
        void WriteDescriptorsJSON(const DebugSectionRegistry& r, const IToolRefResolver& resolver, Json::Value& out);

    } // namespace VisualDebugger
} // namespace Dia

#endif // DIA_DEBUG
