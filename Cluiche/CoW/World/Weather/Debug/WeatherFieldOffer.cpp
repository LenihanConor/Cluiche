#include <World/Weather/Debug/WeatherFieldOffer.h>

#include <DiaObservation/Log/DiaLog.h>

#include <cstring>

namespace CoW {
namespace WeatherDebug {

using Draoi::HexWorld::Availability;
using Draoi::HexWorld::FieldKind;
using Draoi::HexWorld::FieldOffer;
using Draoi::HexWorld::GridDimensions;

WeatherFieldOffer::WeatherFieldOffer(const IWeatherLayerSource& source, std::function<Availability()> availability)
    : mSource(source)
    , mAvailability(std::move(availability))
{
    for (uint32_t i = 0; i < kOfferCount; ++i)
    {
        mBindings[i].owner = this;
        mBindings[i].field = WeatherLayerRegistration::LayerField(i);
        mBindings[i].id    = World::LayerId(World::kWeather, WeatherLayerRegistration::LayerName(i));
    }
}

void WeatherFieldOffer::SetDimensions(GridDimensions dims)
{
    if (dims.width != mDims.width || dims.height != mDims.height)
    {
        mDims = dims;
        ++mRevision;
    }
}

Availability WeatherFieldOffer::GetAvailability() const
{
    if (mAvailability)
    {
        return mAvailability();
    }
    if (mSource.CellCount() == 0)
    {
        return Availability{ false, "weather spinning up" };
    }
    return Availability{ true, "" };
}

FieldOffer WeatherFieldOffer::OfferAt(uint32_t index) const
{
    const Binding& b = mBindings[index < kOfferCount ? index : 0];
    FieldOffer o{};
    o.id            = b.id.c_str();
    o.group         = "Weather";
    o.kind          = FieldKind::Continuous;
    o.categoryCount = 0;
    o.read          = &WeatherFieldOffer::ReadThunk;
    o.version       = &WeatherFieldOffer::VersionThunk;
    o.ctx           = const_cast<Binding*>(&b);
    return o;
}

// Same rule as WeatherLayerRegistration: no cells yet writes zeros silently, a count that is not the active cell count
// writes zeros and logs once per offer.
void WeatherFieldOffer::ReadThunk(void* ctx, float* out, uint32_t count)
{
    if (out == nullptr || count == 0) { return; }
    const Binding& b = *static_cast<const Binding*>(ctx);
    const IWeatherLayerSource& src = b.owner->mSource;
    const uint32_t active = src.CellCount();
    const float* data = src.Field(b.field);
    if (active == 0 || data == nullptr)
    {
        std::memset(out, 0, sizeof(float) * count);
        return;
    }
    if (active != count)
    {
        std::memset(out, 0, sizeof(float) * count);
        if (!b.owner->mMismatchLogged)
        {
            b.owner->mMismatchLogged = true;
            DIA_LOG_WARNING(Weather::kLogChannel,
                            "WTH: weather field offer read asked for %u cells but the weather has %u; writing zeros (logged once)",
                            static_cast<unsigned>(count), static_cast<unsigned>(active));
        }
        return;
    }
    std::memcpy(out, data, sizeof(float) * count);
}

uint64_t WeatherFieldOffer::VersionThunk(void* ctx)
{
    return static_cast<const Binding*>(ctx)->owner->mSource.Version();
}

} // namespace WeatherDebug
} // namespace CoW
