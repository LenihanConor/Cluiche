////////////////////////////////////////////////////////////////////////////////
// Filename: ToolDescriptor.h
// Description: Declarative per-system tool descriptor. Layers, params, commands
//              and metrics are REFERENCES (id + label) into other registries;
//              the descriptor never copies the referenced item's data.
//              Overlays and cell rows are new registrations.
// Feature spec: docs/specs/applications/dia/systems/diadebugdomain/debug-section-registry.md
////////////////////////////////////////////////////////////////////////////////
#pragma once

#ifdef DIA_DEBUG

#include <DiaCore/CRC/StringCRC.h>

#include <string>
#include <vector>

namespace Dia
{
    namespace VisualDebugger
    {
        // Reference to an item that lives in another registry (cell layer id,
        // DiaAttribute sidecar key, DiaAPI command name, metric id).
        struct ToolRef
        {
            Dia::Core::StringCRC id;
            std::string          label;
        };

        struct ToolDescriptor
        {
            Dia::Core::StringCRC  system;

            // References into other registries.
            std::vector<ToolRef>  layers;
            std::vector<ToolRef>  params;
            std::vector<ToolRef>  commands;
            std::vector<ToolRef>  metrics;

            // New registrations.
            std::vector<ToolRef>  overlays;
            std::vector<ToolRef>  cellRows;
        };

    } // namespace VisualDebugger
} // namespace Dia

#endif // DIA_DEBUG
