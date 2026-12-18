////////////////////////////////////////////////////////////////////////////////
// Filename: CardDescriptor.h
// Description: A card's declared section dependencies and the result of
//              resolving them against a DebugSectionRegistry.
// Feature spec: docs/specs/applications/dia/systems/diadebugdomain/debug-section-registry.md
////////////////////////////////////////////////////////////////////////////////
#pragma once

#ifdef DIA_DEBUG

#include <DiaCore/CRC/StringCRC.h>
#include <DiaVisualDebugger/Domain/ISection.h>

#include <vector>

namespace Dia
{
    namespace VisualDebugger
    {
        struct CardDescriptor
        {
            Dia::Core::StringCRC cardId;
            std::vector<Dia::Core::StringCRC> uses;
        };

        struct ResolvedCard
        {
            std::vector<ISection*> sections;
            std::vector<Dia::Core::StringCRC> missing;
        };

    } // namespace VisualDebugger
} // namespace Dia

#endif // DIA_DEBUG
