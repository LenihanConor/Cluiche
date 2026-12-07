#include <Shared/Weather/WeatherTestbed/WeatherTestbedAggregates.h>

#include <limits>

namespace CoW {
namespace WeatherTestbed {

using Draoi::HexWorld::SimRunner::IWorldSimTrace;
using Draoi::HexWorld::SimRunner::LayerId;

double MeanGlobal(const IWorldSimTrace& trace, LayerId layer, uint32_t week)
{
    const uint32_t n = trace.World().CellCount();
    if (n == 0) return 0.0;
    double sum = 0.0;
    for (uint32_t c = 0; c < n; ++c) sum += static_cast<double>(trace.Cell(layer, week, c));
    return sum / static_cast<double>(n);
}

double MeanOverCells(const IWorldSimTrace& trace, LayerId layer, uint32_t week,
                     const Dia::Core::Containers::DynamicArray<uint32_t>& cells)
{
    const uint32_t n = trace.World().CellCount();
    double sum = 0.0;
    uint32_t used = 0;
    for (uint32_t i = 0; i < cells.Size(); ++i)
    {
        const uint32_t c = cells[i];
        if (c >= n) continue;
        sum += static_cast<double>(trace.Cell(layer, week, c));
        ++used;
    }
    return used == 0 ? 0.0 : sum / static_cast<double>(used);
}

void MeanPerRegion(const IWorldSimTrace& trace, LayerId layer, uint32_t week, RegionMeans& out)
{
    const uint32_t regions = trace.Regions().RegionCount();
    const uint32_t n = trace.World().CellCount();
    Dia::Core::Containers::DynamicArray<double> sums;
    out.mean.RemoveAll();
    out.count.RemoveAll();
    out.mean.Reserve(regions);
    out.count.Reserve(regions);
    sums.Reserve(regions);
    for (uint32_t r = 0; r < regions; ++r)
    {
        sums.Add(0.0);
        out.count.Add(0u);
    }
    for (uint32_t c = 0; c < n; ++c)
    {
        const uint32_t r = trace.Regions().RegionOf(c);
        if (r >= regions) continue;
        sums[r] += static_cast<double>(trace.Cell(layer, week, c));
        out.count[r] += 1u;
    }
    for (uint32_t r = 0; r < regions; ++r)
    {
        out.mean.Add(out.count[r] == 0 ? std::numeric_limits<double>::quiet_NaN()
                                       : sums[r] / static_cast<double>(out.count[r]));
    }
}

double SnowCoveragePercent(const IWorldSimTrace& trace, LayerId layer, uint32_t week)
{
    const uint32_t n = trace.World().CellCount();
    if (n == 0) return 0.0;
    uint32_t snow = 0;
    for (uint32_t c = 0; c < n; ++c)
        if (trace.Cell(layer, week, c) > kSnowCoverPercentThreshold) ++snow;
    return 100.0 * static_cast<double>(snow) / static_cast<double>(n);
}

}  // namespace WeatherTestbed
}  // namespace CoW
