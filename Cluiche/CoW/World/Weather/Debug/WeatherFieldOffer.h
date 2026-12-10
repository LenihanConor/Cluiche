// Weather's offer to the shared Draoi hex world view: the ten weather cell layers (eight scalar sim fields plus the two
// wind components, the same set WeatherLayerRegistration registers) as an IHexWorldFieldOffer over an IWeatherLayerSource.
// Ids are the existing layer ids (weather.<field>), group "Weather". SimPU only, like the source it reads.
// Spec: docs/specs/applications/cow/systems/weathertestbed/visual-weathertestbed.plan.md (row 27a)
#pragma once

#include <DraoiHexWorld/IHexWorldFieldOffer.h>
#include <World/Weather/Debug/WeatherLayerRegistration.h>
#include <World/Weather/Debug/WeatherLayerSource.h>
#include <Shared/WorldSimNames.h>

#include <cstdint>
#include <functional>

namespace CoW {
namespace WeatherDebug {

class WeatherFieldOffer : public Draoi::HexWorld::IHexWorldFieldOffer
{
public:
    static constexpr uint32_t kOfferCount = WeatherLayerRegistration::kLayerCount;

    // `source` is borrowed and must outlive the offer. `availability`, when set, replaces the default readiness rule
    // (ready once the source has cells); the host uses it to fold Failing health into not-ready.
    explicit WeatherFieldOffer(const IWeatherLayerSource& source,
                               std::function<Draoi::HexWorld::Availability()> availability = nullptr);
    WeatherFieldOffer(const WeatherFieldOffer&)            = delete;
    WeatherFieldOffer& operator=(const WeatherFieldOffer&) = delete;

    // The source only knows a cell count, so the host supplies the grid shape (width * height should equal CellCount()).
    // A different shape bumps Revision().
    void SetDimensions(Draoi::HexWorld::GridDimensions dims);

    Draoi::HexWorld::GridDimensions Dimensions() const override { return mDims; }
    uint64_t                        Revision() const override { return mRevision; }
    Draoi::HexWorld::Availability   GetAvailability() const override;
    uint32_t                        OfferCount() const override { return kOfferCount; }
    Draoi::HexWorld::FieldOffer     OfferAt(uint32_t index) const override;

private:
    struct Binding
    {
        const WeatherFieldOffer* owner = nullptr;
        WeatherField             field = WeatherField::Moisture;
        World::Name              id;   // "weather.<field>"; the FieldOffer id points here, so it must stay put
    };

    static void     ReadThunk(void* ctx, float* out, uint32_t count);
    static uint64_t VersionThunk(void* ctx);

    const IWeatherLayerSource&                      mSource;
    std::function<Draoi::HexWorld::Availability()>  mAvailability;
    Draoi::HexWorld::GridDimensions                 mDims;
    uint64_t                                        mRevision = 1;
    Binding                                         mBindings[kOfferCount];   // fixed array: addresses are stable
    mutable bool                                    mMismatchLogged = false;
};

} // namespace WeatherDebug
} // namespace CoW
