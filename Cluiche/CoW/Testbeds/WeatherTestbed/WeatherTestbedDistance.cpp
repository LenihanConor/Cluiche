#include "WeatherTestbedDistance.h"

#include <DiaGeometry2D/Grid/HexTopology.h>

namespace CoW {
namespace WeatherTestbed {

namespace HW = Draoi::HexWorld;

bool ComputeDistance(const Draoi::HexWorld::Weather::WeatherTerrain& terrain, SourcePredicate predicate,
                     Dia::Core::Containers::DynamicArray<uint32_t>& out)
{
    out.RemoveAll();
    if (!terrain.IsConsistent()) return false;

    const int w = static_cast<int>(terrain.width);
    const int h = static_cast<int>(terrain.height);
    const Dia::Geometry2D::HexTopology topo(w, h);
    const uint32_t n = topo.CellCount();

    out.Reserve(n);
    for (uint32_t i = 0; i < n; ++i) out.Add(kUnreachable);

    // Each cell is queued at most once (only unreached cells are queued), so capacity n suffices.
    Dia::Core::Containers::DynamicArray<uint32_t> queue(n);
    for (uint32_t i = 0; i < n; ++i)
    {
        bool source = false;
        switch (predicate)
        {
        case SourcePredicate::OceanOnly: source = terrain.waterSource[i] == HW::WaterSource::Ocean; break;
        case SourcePredicate::AnyWater:  source = terrain.waterSource[i] != HW::WaterSource::None; break;
        case SourcePredicate::MapEdge:
        {
            const Dia::Geometry2D::CellCoord c = topo.ToCoord(i);
            source = c.x == 0 || c.y == 0 || c.x == w - 1 || c.y == h - 1;
            break;
        }
        }
        if (source)
        {
            out[i] = 0;
            queue.Add(i);
        }
    }

    for (uint32_t head = 0; head < queue.Size(); ++head)
    {
        const uint32_t c = queue[head];
        for (uint32_t d = 0; d < Dia::Geometry2D::kHexDirections; ++d)
        {
            const uint32_t nb = topo.NeighbourAt(c, d);
            if (nb == Dia::Geometry2D::kNoCell || out[nb] != kUnreachable) continue;
            out[nb] = out[c] + 1;
            queue.Add(nb);
        }
    }
    return true;
}

}  // namespace WeatherTestbed
}  // namespace CoW
