#include <DraoiHexWorldSimRunner/Bake/Prechecks.h>

#include <DraoiHexWorldSimRunner/Bake/HexDistance.h>

#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DraoiHexWorld/CellVocabulary.h>
#include <DraoiHexWorldWeather/WindDirection.h>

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

    namespace
    {
        using ::Draoi::HexWorld::Cell;
        using ::Draoi::HexWorld::WaterSource;

        bool IsRidge(const Cell& c, const Thresholds& t)
        {
            return (c.terrainFlags & ::Draoi::HexWorld::TerrainFlag::Ridge) != 0 && c.elevation >= t.ridgeElevation;
        }

        uint32_t Downwind(const Dia::Geometry2D::HexTopology& topo, uint32_t cell, float angle)
        {
            const uint32_t col = static_cast<uint32_t>(cell % static_cast<uint32_t>(topo.Width()));
            return topo.NeighbourAt(cell, ::Draoi::HexWorld::Weather::SnapWindDirection(angle, col));
        }

        uint32_t Upwind(const Dia::Geometry2D::HexTopology& topo, uint32_t cell, float angle)
        {
            const uint32_t col = static_cast<uint32_t>(cell % static_cast<uint32_t>(topo.Width()));
            const uint32_t d = ::Draoi::HexWorld::Weather::SnapWindDirection(angle, col);
            return topo.NeighbourAt(cell, (d + 3u) % 6u);
        }

        // Crossed ridge cell indices (see header).
        std::vector<uint32_t> CrossedRidgeCells(const ::Draoi::HexWorld::WorldStructure& world, const Thresholds& t, float angle)
        {
            std::vector<uint32_t> crossed;
            const int32_t count = world.CellCount();
            if (count <= 0)
            {
                return crossed;
            }
            const Dia::Geometry2D::HexTopology topo(world.dimensions.width, world.dimensions.height);
            const Cell* cells = world.Cells();

            std::vector<int32_t> crestSize(static_cast<size_t>(count), 0);
            std::vector<uint32_t> stack;
            std::vector<uint32_t> members;
            for (int32_t i = 0; i < count; ++i)
            {
                if (crestSize[static_cast<size_t>(i)] != 0 || !IsRidge(cells[i], t))
                {
                    continue;
                }
                members.clear();
                stack.clear();
                stack.push_back(static_cast<uint32_t>(i));
                crestSize[static_cast<size_t>(i)] = -1;   // visited
                while (!stack.empty())
                {
                    const uint32_t c = stack.back();
                    stack.pop_back();
                    members.push_back(c);
                    for (uint32_t d = 0; d < Dia::Geometry2D::kHexDirections; ++d)
                    {
                        const uint32_t n = topo.NeighbourAt(c, d);
                        if (n != Dia::Geometry2D::kNoCell && crestSize[n] == 0 && IsRidge(cells[n], t))
                        {
                            crestSize[n] = -1;
                            stack.push_back(n);
                        }
                    }
                }
                for (uint32_t m : members)
                {
                    crestSize[m] = static_cast<int32_t>(members.size());
                }
            }

            auto openLand = [&](uint32_t n)
            {
                return n != Dia::Geometry2D::kNoCell && cells[n].waterSource == WaterSource::None && !IsRidge(cells[n], t);
            };
            for (int32_t i = 0; i < count; ++i)
            {
                if (crestSize[static_cast<size_t>(i)] >= t.minRidgeCells && crestSize[static_cast<size_t>(i)] > 0
                    && openLand(Upwind(topo, static_cast<uint32_t>(i), angle))
                    && openLand(Downwind(topo, static_cast<uint32_t>(i), angle)))
                {
                    crossed.push_back(static_cast<uint32_t>(i));
                }
            }
            return crossed;
        }
    }

    PrecheckResult CheckRidgeCrossesWind(const ::Draoi::HexWorld::WorldStructure& world, const Thresholds& thresholds, const WindInput& wind)
    {
        const size_t n = CrossedRidgeCells(world, thresholds, wind.prevailingRadians).size();
        return MakeResult(kRidgeCrossesWind, static_cast<double>(n), thresholds.minRidgeCells);
    }

    PrecheckResult CheckLowlandsDownstream(const ::Draoi::HexWorld::WorldStructure& world, const Thresholds& thresholds, const WindInput& wind)
    {
        const std::vector<uint32_t> crossed = CrossedRidgeCells(world, thresholds, wind.prevailingRadians);
        int n = 0;
        if (!crossed.empty())
        {
            const Dia::Geometry2D::HexTopology topo(world.dimensions.width, world.dimensions.height);
            const Cell* cells = world.Cells();
            std::vector<char> seen(static_cast<size_t>(world.CellCount()), 0);
            for (uint32_t start : crossed)
            {
                uint32_t cur = start;
                for (int step = 0; step < thresholds.lowlandSteps; ++step)
                {
                    cur = Downwind(topo, cur, wind.prevailingRadians);
                    if (cur == Dia::Geometry2D::kNoCell)
                    {
                        break;
                    }
                    const Cell& c = cells[cur];
                    if (!seen[cur] && c.waterSource == WaterSource::None && !IsRidge(c, thresholds) && c.elevation < thresholds.lowlandElevation)
                    {
                        seen[cur] = 1;
                        ++n;
                    }
                }
            }
        }
        return MakeResult(kLowlandsDownstream, n, thresholds.minLowlandCells);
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

namespace Draoi::HexWorld::SimRunner::Bake
{
    namespace
    {
        using Fn = PrecheckResult (*)(const ::Draoi::HexWorld::WorldStructure&, const Thresholds&, const WindInput&);

        struct PrecheckEntry
        {
            const Dia::Core::StringCRC* id;
            const char*                 name;
            Fn                          run;
        };

        // The one table: used for dispatch (RunPrecheck) and for recipe validation (PrecheckName).
        const PrecheckEntry kPrecheckTable[] = {
            {&kOceanPresent,         "ocean_present",           [](const ::Draoi::HexWorld::WorldStructure& w, const Thresholds& t, const WindInput&) { return CheckOceanPresent(w, t); }},
            {&kCoastBand,            "coast_band",              [](const ::Draoi::HexWorld::WorldStructure& w, const Thresholds& t, const WindInput&) { return CheckCoastBand(w, t); }},
            {&kInteriorFarFromWater, "interior_far_from_water", [](const ::Draoi::HexWorld::WorldStructure& w, const Thresholds& t, const WindInput&) { return CheckInteriorFarFromWater(w, t); }},
            {&kRidgeCrossesWind,     "ridge_crosses_wind",      [](const ::Draoi::HexWorld::WorldStructure& w, const Thresholds& t, const WindInput& wi) { return CheckRidgeCrossesWind(w, t, wi); }},
            {&kLowlandsDownstream,   "lowlands_downstream",     [](const ::Draoi::HexWorld::WorldStructure& w, const Thresholds& t, const WindInput& wi) { return CheckLowlandsDownstream(w, t, wi); }},
        };

        const PrecheckEntry* FindEntry(const Dia::Core::StringCRC& id)
        {
            for (const PrecheckEntry& e : kPrecheckTable)
            {
                if (*e.id == id)
                {
                    return &e;
                }
            }
            return nullptr;
        }
    }

    const char* PrecheckName(Dia::Core::StringCRC id)
    {
        const PrecheckEntry* e = FindEntry(id);
        return e ? e->name : nullptr;
    }

    PrecheckResult RunPrecheck(Dia::Core::StringCRC id, const ::Draoi::HexWorld::WorldStructure& world, const Thresholds& thresholds, const WindInput& wind)
    {
        if (const PrecheckEntry* e = FindEntry(id))
        {
            return e->run(world, thresholds, wind);
        }
        return MakeResult(id, 0.0, 1.0);   // unknown: measured 0 vs threshold 1, never passes
    }
}
