// Seam: a game-supplied debug overlay drawn on top of the shared world view.
// Spec: docs/specs/features/draoi/extract-hexworld-view.md (AD-001)
#pragma once

#include <DiaCore/DebugDraw/IDebugDraw.h>

#include <cstdint>

namespace Draoi
{
namespace HexWorld
{

struct OverlaySelection
{
    bool     hasSelection;
    uint32_t cellIndex;
};

class IHexWorldOverlay
{
public:
    virtual ~IHexWorldOverlay() = default;

    virtual const char* Id() const             = 0;
    virtual const char* Label() const          = 0;
    virtual bool        DefaultEnabled() const = 0;
    virtual bool        Available() const      = 0;
    virtual void        Draw(Dia::Core::IDebugDraw& draw, const OverlaySelection& selection) = 0;
};

} // namespace HexWorld
} // namespace Draoi
