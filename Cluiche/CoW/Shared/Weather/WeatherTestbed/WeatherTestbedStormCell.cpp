#include <Shared/Weather/WeatherTestbed/WeatherTestbedStormCell.h>

#include <Shared/Weather/WeatherTestbed/WeatherTestbedDistance.h>

#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DiaGeometry2D/Grid/HexTopology.h>

namespace CoW {
namespace WeatherTestbed {

bool ChooseStormCell(const Draoi::HexWorld::Weather::WeatherTerrain& terrain, uint32_t& cell)
{
    Dia::Core::Containers::DynamicArray<uint32_t> edgeSteps;
    if (!ComputeDistance(terrain, SourcePredicate::MapEdge, edgeSteps)) { return false; }

    const uint32_t width = terrain.width;
    const uint32_t height = terrain.height;
    const Dia::Geometry2D::HexTopology topo(static_cast<int>(width), static_cast<int>(height));
    const auto centre = topo.ToCoord((height / 2u) * width + (width / 2u));

    bool     found = false;
    uint32_t best = 0;
    uint32_t bestDistance = 0;
    for (uint32_t i = 0; i < width * height; ++i)
    {
        if (terrain.waterSource[i] != Draoi::HexWorld::WaterSource::Ocean) { continue; }
        if (edgeSteps[i] == kUnreachable || edgeSteps[i] < kStormMinEdgeSteps) { continue; }
        const uint32_t d = Dia::Geometry2D::HexTopology::Distance(centre, topo.ToCoord(i));
        if (!found || d < bestDistance)   // strict: the lowest index wins a tie
        {
            found = true;
            best = i;
            bestDistance = d;
        }
    }
    if (found) { cell = best; }
    return found;
}

}  // namespace WeatherTestbed
}  // namespace CoW
