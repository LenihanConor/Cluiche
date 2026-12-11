// Weather testbed Aggregates helpers (Feature 2): means and snow coverage of one layer in one week.
// All sums accumulate in double in ascending cell order, so results are bit-reproducible.
#pragma once

#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DraoiHexWorldSimRunner/WorldSimTrace.h>

#include <stdint.h>

namespace CoW {
namespace WeatherTestbed {

// Same value as Draoi::HexWorld::Weather::kSnowCoverThreshold (SmoothedWeather.h); a cell is snow-covered when the
// layer value is strictly greater than this. A test pins the two together.
constexpr float kSnowCoverPercentThreshold = 0.1f;

// Mean over every cell of the world (sum / CellCount). 0.0 when the world has no cells (never NaN).
double MeanGlobal(const Draoi::HexWorld::SimRunner::IWorldSimTrace& trace,
                  Draoi::HexWorld::SimRunner::LayerId layer, uint32_t week);

// Mean over the listed cells, summed in the order given (callers pass ascending indices). 0.0 when the list is empty.
// Indices at or beyond CellCount() are skipped and not counted.
double MeanOverCells(const Draoi::HexWorld::SimRunner::IWorldSimTrace& trace,
                     Draoi::HexWorld::SimRunner::LayerId layer, uint32_t week,
                     const Dia::Core::Containers::DynamicArray<uint32_t>& cells);

// Per-region means (arrays are Reserve()d inside). mean/count have RegionCount() entries indexed by region id. A region with no cells has
// count 0 and mean NaN (quiet NaN), so callers can report InvalidWorld on an empty band.
struct RegionMeans
{
    Dia::Core::Containers::DynamicArray<double>   mean;
    Dia::Core::Containers::DynamicArray<uint32_t> count;
};
void MeanPerRegion(const Draoi::HexWorld::SimRunner::IWorldSimTrace& trace,
                   Draoi::HexWorld::SimRunner::LayerId layer, uint32_t week, RegionMeans& out);

// 100 * snowCells / CellCount, where snowCells counts cells with value > kSnowCoverPercentThreshold (strict).
// The denominator is every cell of the world. 0.0 when the world has no cells (never NaN).
double SnowCoveragePercent(const Draoi::HexWorld::SimRunner::IWorldSimTrace& trace,
                           Draoi::HexWorld::SimRunner::LayerId layer, uint32_t week);

}  // namespace WeatherTestbed
}  // namespace CoW
