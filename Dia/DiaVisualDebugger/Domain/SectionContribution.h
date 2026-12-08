////////////////////////////////////////////////////////////////////////////////
// Filename: SectionContribution.h
// Description: An item (overlay or cell row) a system contributes to a shared
//              debug section. Stored by DebugSectionRegistry, not by ISection.
// Feature spec: docs/specs/applications/dia/systems/diadebugdomain/debug-section-registry.md
////////////////////////////////////////////////////////////////////////////////
#pragma once

#ifdef DIA_DEBUG

#include <DiaCore/CRC/StringCRC.h>

#include <string>

namespace Dia
{
    namespace VisualDebugger
    {
        enum class ContributionKind
        {
            kOverlay,
            kCellRow
        };

        struct SectionContribution
        {
            Dia::Core::StringCRC owner;
            ContributionKind     kind = ContributionKind::kOverlay;
            Dia::Core::StringCRC id;
            std::string          label;
        };

    } // namespace VisualDebugger
} // namespace Dia

#endif // DIA_DEBUG
