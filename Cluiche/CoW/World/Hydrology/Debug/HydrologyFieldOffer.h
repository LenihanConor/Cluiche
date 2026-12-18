// Hydrology's offer to the shared Draoi hex world view: the eight cell fields as an IHexWorldFieldOffer over an
// IHydrologyLayerSource. Ids hydro.<field>, group "Hydrology"; passability is Categorical (5 categories), the rest
// Continuous. Labels live in the sidecar (hydrology_layers.schema.json), not the offer. SimPU only.
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-debug.md (AC 1, AC 33)
#pragma once

#include <DraoiHexWorld/IHexWorldFieldOffer.h>
#include <World/Hydrology/Debug/HydrologyLayerSource.h>
#include <Shared/WorldSimNames.h>

#include <cstdint>
#include <functional>

namespace CoW {
namespace Hydrology {

class HydrologyFieldOffer : public Draoi::HexWorld::IHexWorldFieldOffer
{
public:
    static constexpr uint32_t kOfferCount = kHydrologyFieldCount;
    static constexpr uint32_t kPassabilityCategories = 5;

    // `source` is borrowed and must outlive the offer (or until Rebind). `availability`, when set, replaces the default
    // rule (ready once the source has cells); the host supplies it to fold health into not-ready.
    explicit HydrologyFieldOffer(const IHydrologyLayerSource& source,
                                 std::function<Draoi::HexWorld::Availability()> availability = nullptr);
    HydrologyFieldOffer(const HydrologyFieldOffer&)            = delete;
    HydrologyFieldOffer& operator=(const HydrologyFieldOffer&) = delete;

    // Re-entry: point at a new world's source. Same eight offers (no duplicates); bumps Revision().
    void Rebind(const IHydrologyLayerSource& source);
    // The host supplies the grid shape. A different shape bumps Revision().
    void SetDimensions(Draoi::HexWorld::GridDimensions dims);

    Draoi::HexWorld::GridDimensions Dimensions() const override { return mDims; }
    uint64_t                        Revision() const override { return mRevision; }
    Draoi::HexWorld::Availability   GetAvailability() const override;
    uint32_t                        OfferCount() const override { return kOfferCount; }
    Draoi::HexWorld::FieldOffer     OfferAt(uint32_t index) const override;

private:
    struct Binding
    {
        const HydrologyFieldOffer* owner = nullptr;
        HydrologyField             field = HydrologyField::SoilMoisture;
        World::Name                id;   // "hydro.<field>"; the FieldOffer id points here, so it must stay put
    };

    static void     ReadThunk(void* ctx, float* out, uint32_t count);
    static uint64_t VersionThunk(void* ctx);

    const IHydrologyLayerSource*                    mSource;
    std::function<Draoi::HexWorld::Availability()>  mAvailability;
    Draoi::HexWorld::GridDimensions                 mDims;
    uint64_t                                        mRevision = 1;
    Binding                                         mBindings[kOfferCount];   // fixed array: addresses are stable
    mutable bool                                    mMismatchLogged = false;
};

} // namespace Hydrology
} // namespace CoW
