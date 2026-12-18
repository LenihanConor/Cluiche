#include <DraoiHexWorldHydrology/HydrologyDerive.h>

#include <algorithm>

namespace Draoi::HexWorld::Hydrology {

bool IsInundated(const HydrologyTerrain& terrain, const BasinState& basins, uint32_t cell, uint32_t basin)
{
    if (basin == kNoBasin) return false;
    if (terrain.basinsFromLakesOnly) return true;
    return terrain.bedElevation[cell] < basins.level[basin];
}

Passability DerivePassability(const HydrologyTerrain& terrain, const HydrologyParameters& params, const HydrologyFields& fields,
                              const BasinState& basins, uint32_t c, uint32_t b)
{
    const bool inundated = IsInundated(terrain, basins, c, b);
    const bool river = terrain.isRiver[c] != 0;
    const float iceFrac = b != kNoBasin ? basins.iceFraction[b] : 0.0f;
    const bool crossing = terrain.isProtected[c] != 0;
    if ((inundated && iceFrac >= params.freezeIceCrossingMin) || (river && fields.ice[c] >= params.freezeIceCrossingMin))
        return Passability::Frozen;
    if (inundated)
    {
        bool deep;
        if (terrain.basinsFromLakesOnly) deep = !crossing;
        else deep = (basins.level[b] - terrain.bedElevation[c]) * params.basinDepthScale > params.basinFordDepth && !crossing;
        return deep ? Passability::Deep : Passability::Fordable;
    }
    return fields.flooded[c] != 0 ? Passability::Wet : Passability::Dry;
}

void RederiveCommitted(const HydrologyTerrain& terrain, const HydrologyParameters& params, const BiomeRegistry& biomes,
                       const BasinCurve* curves, const uint32_t* basinOfCell, uint32_t basinCount,
                       HydrologyFields& fields, BasinState& basins)
{
    RederiveCommitted(terrain, params, biomes.Role(BiomeRole::Ocean), curves, basinOfCell, basinCount, fields, basins);
}

void RederiveCommitted(const HydrologyTerrain& terrain, const HydrologyParameters& params, BiomeIndex ocean,
                       const BasinCurve* curves, const uint32_t* basinOfCell, uint32_t basinCount,
                       HydrologyFields& fields, BasinState& basins)
{
    for (uint32_t b = 0; b < basinCount; ++b) basins.level[b] = curves[b].LevelForVolume(basins.volume[b]);

    const uint32_t n = fields.CellCount();
    for (uint32_t c = 0; c < n; ++c)
    {
        const uint32_t b = basinOfCell[c] < basinCount ? basinOfCell[c] : kNoBasin;
        const bool inundated = IsInundated(terrain, basins, c, b);
        const bool isOcean = terrain.biome[c] == ocean;
        const bool river = terrain.isRiver[c] != 0;
        const float iceFrac = b != kNoBasin ? basins.iceFraction[b] : 0.0f;

        float openWater = 0.0f;
        if (isOcean) openWater = 1.0f;
        else if (inundated) openWater = 1.0f - iceFrac;
        else if (river)
        {
            const float norm = std::max(fields.meanFlow[c], params.floodMinFlow);
            const float frac = norm > 0.0f ? std::min(1.0f, fields.riverFlow[c] / norm) : 0.0f;
            openWater = params.wetnessRiverOpenWater * frac;
        }
        fields.openWater[c] = openWater;

        const Passability p = DerivePassability(terrain, params, fields, basins, c, b);
        fields.passability[c] = static_cast<uint8_t>(p);
    }
}

} // namespace Draoi::HexWorld::Hydrology
