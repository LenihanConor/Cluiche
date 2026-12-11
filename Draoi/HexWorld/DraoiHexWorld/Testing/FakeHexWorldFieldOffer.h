// Test fake: a sim offering two fields (continuous "fake.height", categorical "fake.biome", 5 categories).
// Ships with the library (no gtest dependency). Spec: docs/specs/features/draoi/extract-hexworld-view.md
#pragma once

#include <DraoiHexWorld/IHexWorldFieldOffer.h>

namespace Draoi
{
namespace HexWorld
{

class FakeHexWorldFieldOffer : public IHexWorldFieldOffer
{
public:
    explicit FakeHexWorldFieldOffer(GridDimensions dims) : mDims(dims) {}

    void SetRevision(uint64_t r) { mRevision = r; }
    void SetDimensions(GridDimensions d) { mDims = d; }
    void SetAvailability(bool ready, const char* reason) { mAvail = { ready, reason }; }
    uint32_t ReadCount(uint32_t offer) const { return mReads[offer]; }

    GridDimensions Dimensions() const override { return mDims; }
    uint64_t       Revision() const override { return mRevision; }
    Availability   GetAvailability() const override { return mAvail; }
    uint32_t       OfferCount() const override { return 2; }
    FieldOffer     OfferAt(uint32_t index) const override
    {
        FakeHexWorldFieldOffer* self = const_cast<FakeHexWorldFieldOffer*>(this);
        if (index == 0)
        {
            return { "fake.height", "Terrain", FieldKind::Continuous, 0, &ReadHeight, &Version, self };
        }
        return { "fake.biome", "Ecology", FieldKind::Categorical, 5, &ReadBiome, &Version, self };
    }

private:
    static void ReadHeight(void* ctx, float* out, uint32_t count)
    {
        static_cast<FakeHexWorldFieldOffer*>(ctx)->mReads[0]++;
        for (uint32_t i = 0; i < count; ++i) { out[i] = static_cast<float>(i); }
    }
    static void ReadBiome(void* ctx, float* out, uint32_t count)
    {
        static_cast<FakeHexWorldFieldOffer*>(ctx)->mReads[1]++;
        for (uint32_t i = 0; i < count; ++i) { out[i] = static_cast<float>(i % 5u); }
    }
    static uint64_t Version(void* ctx) { return static_cast<FakeHexWorldFieldOffer*>(ctx)->mRevision; }

    GridDimensions mDims;
    uint64_t       mRevision = 0;
    Availability   mAvail    = { true, "" };
    uint32_t       mReads[2] = { 0, 0 };
};

} // namespace HexWorld
} // namespace Draoi
