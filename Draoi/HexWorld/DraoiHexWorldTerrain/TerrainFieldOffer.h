// The terrain package's offer to the shared world view: every WorldLayerSource layer (static table plus the dynamic
// extra-strata layers) as an IHexWorldFieldOffer over one WorldGenSession. Same ids, groups and order the CoW view host
// registers; reads keep the host's guard (grid and world disagree for a frame: zeros, never an overrun).
// Spec: docs/specs/features/draoi/extract-hexworld-view.md (AD-001, AC 2)
#pragma once

#include <DraoiHexWorld/IHexWorldFieldOffer.h>
#include <DraoiHexWorldTerrain/WorldLayerSource.h>

#include <cstdint>
#include <vector>

namespace Draoi {
namespace HexWorld {

class TerrainFieldOffer : public IHexWorldFieldOffer
{
public:
    // Captures the extra-strata layers from the session's biome registry at construction (as the CoW view host does).
    explicit TerrainFieldOffer(const WorldGenSession& session);
    TerrainFieldOffer(const TerrainFieldOffer&)            = delete;
    TerrainFieldOffer& operator=(const TerrainFieldOffer&) = delete;

    // The generated world's dimensions once one exists, else the session's pending dimensions.
    GridDimensions Dimensions() const override;
    uint64_t       Revision() const override;
    // Always ready: the CoW host lists and uploads every terrain layer (zeros) before a world exists.
    Availability   GetAvailability() const override;
    uint32_t       OfferCount() const override;
    FieldOffer     OfferAt(uint32_t index) const override;

private:
    struct Binding
    {
        const TerrainFieldOffer* owner = nullptr;
        const WorldLayerDesc*    desc  = nullptr;   // static layer, or null for an extra-strata layer
        uint32_t                 extra = 0;         // index into mExtras when desc is null
    };

    static void     ReadThunk(void* ctx, float* out, uint32_t count);
    static uint64_t VersionThunk(void* ctx);

    const WorldGenSession&            mSession;
    std::vector<ExtraStrataLayerDesc> mExtras;
    std::vector<Binding>              mBindings;   // static layers then extras; sized once so addresses stay stable
};

} // namespace HexWorld
} // namespace Draoi
