#include <DraoiHexWorldSimRunner/Bake/Prechecks.h>

#include <DraoiHexWorldSimRunner/Bake/HexDistance.h>

#include <vector>

namespace Draoi::HexWorld::SimRunner::Bake
{
    namespace
    {
        PrecheckResult MakeResult(const Dia::Core::StringCRC& id, double measured, double threshold)
        {
            PrecheckResult r;
            r.id        = id;
            r.measured  = measured;
            r.threshold = threshold;
            r.margin    = measured - threshold;
            r.passed    = r.margin >= 0.0;
            return r;
        }

        // Land cells whose distance-from-water satisfies the predicate. No cells or no land gives 0.
        template <typename Pred>
        int CountLand(const ::Draoi::HexWorld::WorldStructure& world, Pred pred)
        {
            const int32_t count = world.CellCount();
            if (count <= 0)
            {
                return 0;
            }
            std::vector<int32_t> dist(static_cast<size_t>(count));
            ComputeDistanceFromWater(world, dist.data(), count);
            const ::Draoi::HexWorld::Cell* cells = world.Cells();
            int n = 0;
            for (int32_t i = 0; i < count; ++i)
            {
                if (cells[i].waterSource == ::Draoi::HexWorld::WaterSource::None && pred(dist[static_cast<size_t>(i)]))
                {
                    ++n;
                }
            }
            return n;
        }
    }

    PrecheckResult CheckOceanPresent(const ::Draoi::HexWorld::WorldStructure& world, const Thresholds& thresholds)
    {
        int n = 0;
        const ::Draoi::HexWorld::Cell* cells = world.Cells();
        for (int i = 0; i < world.CellCount(); ++i)
        {
            if (cells[i].waterSource == ::Draoi::HexWorld::WaterSource::Ocean)
            {
                ++n;
            }
        }
        return MakeResult(kOceanPresent, n, thresholds.minOceanCells);
    }

    PrecheckResult CheckCoastBand(const ::Draoi::HexWorld::WorldStructure& world, const Thresholds& thresholds)
    {
        const int steps = thresholds.coastBandSteps;
        const int n = CountLand(world, [steps](int32_t d) { return d <= steps; });
        return MakeResult(kCoastBand, n, thresholds.minCoastCells);
    }

    PrecheckResult CheckInteriorFarFromWater(const ::Draoi::HexWorld::WorldStructure& world, const Thresholds& thresholds)
    {
        const int minDist = thresholds.interiorMinDistance;
        const int n = CountLand(world, [minDist](int32_t d) { return d >= minDist; });
        return MakeResult(kInteriorFarFromWater, n, thresholds.minInteriorCells);
    }
}
