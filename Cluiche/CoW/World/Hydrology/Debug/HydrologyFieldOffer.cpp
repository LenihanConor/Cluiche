#include <World/Hydrology/Debug/HydrologyFieldOffer.h>
#include <World/Hydrology/SinkTable.h>

#include <DiaObservation/Log/DiaLog.h>

#include <cstring>

namespace CoW {
namespace Hydrology {

using Draoi::HexWorld::Availability;
using Draoi::HexWorld::FieldKind;
using Draoi::HexWorld::FieldOffer;
using Draoi::HexWorld::GridDimensions;

HydrologyFieldOffer::HydrologyFieldOffer(const IHydrologyLayerSource& source, std::function<Availability()> availability)
    : mSource(&source)
    , mAvailability(std::move(availability))
{
    for (uint32_t i = 0; i < kOfferCount; ++i)
    {
        mBindings[i].owner = this;
        mBindings[i].field = static_cast<HydrologyField>(i);
        mBindings[i].id    = World::LayerId(World::kHydro, HydrologyFieldName(static_cast<HydrologyField>(i)));
    }
}

void HydrologyFieldOffer::Rebind(const IHydrologyLayerSource& source)
{
    mSource = &source;
    mMismatchLogged = false;
    ++mRevision;
}

void HydrologyFieldOffer::SetDimensions(GridDimensions dims)
{
    if (dims.width != mDims.width || dims.height != mDims.height)
    {
        mDims = dims;
        ++mRevision;
    }
}

Availability HydrologyFieldOffer::GetAvailability() const
{
    if (mAvailability) { return mAvailability(); }
    if (mSource->CellCount() == 0) { return Availability{ false, "hydrology spinning up" }; }
    return Availability{ true, "" };
}

FieldOffer HydrologyFieldOffer::OfferAt(uint32_t index) const
{
    const Binding& b = mBindings[index < kOfferCount ? index : 0];
    const bool categorical = (b.field == HydrologyField::Passability);
    FieldOffer o{};
    o.id            = b.id.c_str();
    o.group         = "Hydrology";
    o.kind          = categorical ? FieldKind::Categorical : FieldKind::Continuous;
    o.categoryCount = categorical ? kPassabilityCategories : 0;
    o.read          = &HydrologyFieldOffer::ReadThunk;
    o.version       = &HydrologyFieldOffer::VersionThunk;
    o.ctx           = const_cast<Binding*>(&b);
    return o;
}

// No cells yet writes zeros silently; a count that is not the captured cell count writes zeros and logs once.
void HydrologyFieldOffer::ReadThunk(void* ctx, float* out, uint32_t count)
{
    if (out == nullptr || count == 0) { return; }
    const Binding& b = *static_cast<const Binding*>(ctx);
    const IHydrologyLayerSource& src = *b.owner->mSource;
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
            DIA_LOG_WARNING(kLogChannel,
                            "HYD: hydrology field offer read asked for %u cells but the hydrology has %u; writing zeros (logged once)",
                            static_cast<unsigned>(count), static_cast<unsigned>(active));
        }
        return;
    }
    std::memcpy(out, data, sizeof(float) * count);
}

uint64_t HydrologyFieldOffer::VersionThunk(void* ctx)
{
    const Binding* b = static_cast<const Binding*>(ctx);
    return b->owner->mSource->Version();
}

} // namespace Hydrology
} // namespace CoW
