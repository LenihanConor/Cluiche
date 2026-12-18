// Spec: docs/specs/features/draoi/extract-hexworld-view.md (AD-001, AC 2)
#include <DraoiHexWorldTerrain/TerrainFieldOffer.h>

namespace Draoi {
namespace HexWorld {

TerrainFieldOffer::TerrainFieldOffer(const WorldGenSession& session)
    : mSession(session)
    , mExtras(WorldLayerSource::ExtraStrataLayers(session.BiomeRegistryPtr()))
{
    const uint32_t staticCount = WorldLayerSource::Count();
    mBindings.resize(staticCount + mExtras.size());
    for (uint32_t i = 0; i < staticCount; ++i)
    {
        mBindings[i].owner = this;
        mBindings[i].desc  = &WorldLayerSource::At(i);
    }
    for (uint32_t i = 0; i < mExtras.size(); ++i)
    {
        Binding& b = mBindings[staticCount + i];
        b.owner = this;
        b.extra = i;
    }
}

GridDimensions TerrainFieldOffer::Dimensions() const
{
    return mSession.Revision() > 0 ? mSession.World().dimensions : mSession.Dimensions();
}

uint64_t TerrainFieldOffer::Revision() const
{
    return WorldLayerSource::Version(mSession);
}

Availability TerrainFieldOffer::GetAvailability() const
{
    return Availability{ true, "" };
}

uint32_t TerrainFieldOffer::OfferCount() const
{
    return static_cast<uint32_t>(mBindings.size());
}

FieldOffer TerrainFieldOffer::OfferAt(uint32_t index) const
{
    const Binding& b = mBindings[index];
    FieldOffer o{};
    if (b.desc != nullptr)
    {
        o.id            = b.desc->id;
        o.group         = b.desc->group;
        o.kind          = b.desc->kind == WorldLayerKind::Category ? FieldKind::Categorical : FieldKind::Continuous;
        o.categoryCount = o.kind == FieldKind::Categorical && mSession.BiomeRegistryPtr() != nullptr
                              ? WorldLayerSource::CategoryCount(*b.desc, *mSession.BiomeRegistryPtr())
                              : b.desc->categoryCount;
    }
    else
    {
        const ExtraStrataLayerDesc& e = mExtras[b.extra];
        o.id            = e.id.c_str();
        o.group         = kExtraStrataGroup;
        o.kind          = FieldKind::Categorical;
        o.categoryCount = e.categoryCount;
    }
    o.read    = &TerrainFieldOffer::ReadThunk;
    o.version = &TerrainFieldOffer::VersionThunk;
    o.ctx     = const_cast<Binding*>(&b);
    return o;
}

void TerrainFieldOffer::ReadThunk(void* ctx, float* out, uint32_t count)
{
    const Binding& b = *static_cast<const Binding*>(ctx);
    const WorldGenSession& s = b.owner->mSession;
    if (static_cast<uint32_t>(s.World().CellCount()) != count)
    {
        for (uint32_t i = 0; i < count; ++i)
            out[i] = 0.0f;   // grid and world disagree for a frame: show nothing, never overrun
        return;
    }
    if (b.desc != nullptr)
        b.desc->read(s, out, count);
    else
        WorldLayerSource::ReadExtraStrata(s, b.owner->mExtras[b.extra].setId.c_str(), out, count);
}

uint64_t TerrainFieldOffer::VersionThunk(void* ctx)
{
    const Binding& b = *static_cast<const Binding*>(ctx);
    return static_cast<uint64_t>(WorldLayerSource::Version(b.owner->mSession));
}

} // namespace HexWorld
} // namespace Draoi
