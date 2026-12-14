////////////////////////////////////////////////////////////////////////////////
// Filename: DebugGroupAccents.h (header-only: DiaCore does not define DIA_DEBUG)
// Description: Canonical accent colour constants for each debug domain group.
//              IDebugDomain::GetAccentColour() MUST return one of these —
//              never an inline literal.
// System spec: docs/specs/applications/dia/systems/diadebugdomain/diadebugdomain.md
////////////////////////////////////////////////////////////////////////////////
#pragma once
#ifdef DIA_DEBUG

#include <DiaCore/Colour/RGBA.h>

namespace Dia
{
    namespace VisualDebugger
    {
        ////////////////////////////////////////////////////////////////////////////////
        // DebugGroupAccents
        //
        // 8 RGBA accent constants — one per canonical debug group.
        // Binding decision: all IDebugDomain implementations use these constants.
        ////////////////////////////////////////////////////////////////////////////////
        struct DebugGroupAccents
        {
            inline static const Dia::Core::RGBA kCoreDebug{107, 114, 128, 255};   ///< grey-500   (#6b7280) — core / utility domains
            inline static const Dia::Core::RGBA kPhysics{245, 158, 11, 255};     ///< amber-400  (#f59e0b) — physics simulation
            inline static const Dia::Core::RGBA kAnimation{16, 185, 129, 255};   ///< emerald-500 (#10b981) — animation systems
            inline static const Dia::Core::RGBA kNavigation{59, 130, 246, 255};  ///< blue-500   (#3b82f6) — pathfinding / steering
            inline static const Dia::Core::RGBA kRendering{139, 92, 246, 255};   ///< violet-500 (#8b5cf6) — rendering / GPU
            inline static const Dia::Core::RGBA kSpatial{6, 182, 212, 255};     ///< cyan-500   (#06b6d4) — spatial / geometry
            inline static const Dia::Core::RGBA kEntity{234, 179, 8, 255};      ///< yellow-500 (#eab308) — entity / component
            inline static const Dia::Core::RGBA kAIBehavior{239, 68, 68, 255};  ///< red-500    (#ef4444) — AI / behaviour trees
        };

    } // namespace VisualDebugger
} // namespace Dia

#endif // DIA_DEBUG
