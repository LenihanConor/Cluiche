// Seam: a simulation offers its cell fields to a shared world view without the view knowing the sim.
// Spec: docs/specs/features/draoi/extract-hexworld-view.md (AD-001)
#pragma once

#include <DraoiHexWorld/WorldStructure.h>

#include <cstdint>

namespace Draoi
{
namespace HexWorld
{

enum class FieldKind
{
    Continuous,
    Categorical
};

// One viewable field. read fills out[0..count) with one float per cell; version changes whenever the data does.
struct FieldOffer
{
    const char* id;
    const char* group;
    FieldKind   kind;
    uint32_t    categoryCount; // 0 for continuous
    void        (*read)(void* ctx, float* out, uint32_t count);
    uint64_t    (*version)(void* ctx);
    void*       ctx;
};

struct Availability
{
    bool        ready;
    const char* reason; // why not ready; may be empty when ready
};

class IHexWorldFieldOffer
{
public:
    virtual ~IHexWorldFieldOffer() = default;

    virtual GridDimensions Dimensions() const                = 0;
    virtual uint64_t       Revision() const                  = 0;
    virtual Availability   GetAvailability() const           = 0;
    virtual uint32_t       OfferCount() const                = 0;
    virtual FieldOffer     OfferAt(uint32_t index) const     = 0;
};

} // namespace HexWorld
} // namespace Draoi
