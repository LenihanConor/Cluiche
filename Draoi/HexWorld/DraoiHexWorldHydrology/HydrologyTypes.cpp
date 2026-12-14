#include <DraoiHexWorldHydrology/HydrologyTypes.h>

namespace Draoi {
namespace HexWorld {
namespace Hydrology {

namespace
{
    template <class T>
    void Zero(Dia::Core::Containers::DynamicArray<T>& a, uint32_t n)
    {
        a.RemoveAll();
        a.Reserve(n);
        for (uint32_t i = 0; i < n; ++i) a.Add(T());
    }
}

void HydrologyFields::Resize(uint32_t n)
{
    Zero(surfaceWater, n);    Zero(soilMoisture, n);    Zero(groundWater, n);     Zero(riverStore, n);
    Zero(riverFlow, n);       Zero(meanFlow, n);        Zero(ice, n);             Zero(glacier, n);
    Zero(openWater, n);
    Zero(inundatedWeeks, n);  Zero(exposedWeeks, n);    Zero(snowYears, n);       Zero(lowFlowWeeks, n);
    Zero(glacierWeeks, n);    Zero(glacierFreeWeeks, n);
    Zero(glacierEligible, n); Zero(flooded, n);         Zero(passability, n);
}

void BasinState::Resize(uint32_t basinCount)
{
    Zero(volume, basinCount);
    Zero(iceFraction, basinCount);
    Zero(level, basinCount);
}

bool HydrologyTerrain::IsConsistent() const
{
    const uint32_t n = static_cast<uint32_t>(width) * static_cast<uint32_t>(height);
    if (n == 0) return false;
    if (elevation.Size() != n || bedElevation.Size() != n || flowDirection.Size() != n || waterSource.Size() != n ||
        isRiver.Size() != n || isProtected.Size() != n || terrainType.Size() != n || soilDepthMult.Size() != n ||
        biome.Size() != n || flowAccumulation.Size() != n)
        return false;
    const uint64_t total = basinCells.Size();
    for (uint32_t i = 0; i < basins.Size(); ++i)
    {
        const uint64_t end = static_cast<uint64_t>(basins[i].firstCell) + basins[i].cellCount;
        if (end > total) return false;
    }
    return true;
}

} // namespace Hydrology
} // namespace HexWorld
} // namespace Draoi
