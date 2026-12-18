#include <DraoiHexWorldSimRunner/Bake/HexDistance.h>

#include <DiaGeometry2D/Grid/HexTopology.h>

#include <vector>

namespace Draoi::HexWorld::SimRunner::Bake
{
    void ComputeDistanceFromWater(const ::Draoi::HexWorld::WorldStructure& world, int32_t* outDistances, int32_t count)
    {
        if (outDistances == nullptr || count != world.CellCount() || count <= 0)
        {
            return;
        }

        const Dia::Geometry2D::HexTopology topology(world.dimensions.width, world.dimensions.height);
        const ::Draoi::HexWorld::Cell* cells = world.Cells();

        std::vector<uint32_t> queue;
        queue.reserve(static_cast<size_t>(count));
        for (int32_t i = 0; i < count; ++i)
        {
            if (cells[i].waterSource != ::Draoi::HexWorld::WaterSource::None)
            {
                outDistances[i] = 0;
                queue.push_back(static_cast<uint32_t>(i));
            }
            else
            {
                outDistances[i] = kUnreachable;
            }
        }

        for (size_t head = 0; head < queue.size(); ++head)
        {
            const uint32_t cell = queue[head];
            const int32_t next = outDistances[cell] + 1;
            for (uint32_t dir = 0; dir < Dia::Geometry2D::kHexDirections; ++dir)
            {
                const uint32_t n = topology.NeighbourAt(cell, dir);
                if (n == Dia::Geometry2D::kNoCell || outDistances[n] <= next)
                {
                    continue;
                }
                outDistances[n] = next;
                queue.push_back(n);
            }
        }
    }
}
