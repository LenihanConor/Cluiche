#include "WeatherMetrics.h"

#include <DiaCore/CRC/StringCRC.h>
#include <DiaObservation/Metric/Counter.h>
#include <DiaObservation/Metric/Gauge.h>
#include <DiaObservation/Metric/MetricRegistry.h>
#include <DraoiHexWorldWeather/WeatherForcing.h>
#include <Shared/World/WorldSimNames.h>

namespace CoW {
namespace WeatherDebug {

WeatherMetrics::WeatherMetrics()
{
    using Dia::Observation::Metric::MetricInfo;
    static const MetricInfo kRainingInfo{ "Weather raining cells", "Cells with rain in the last committed weather step", "cells" };
    static const MetricInfo kMoistureInfo{ "Weather mean moisture", "Mean moisture over the grid, 0 dry to 1 saturated", "ratio" };
    static const MetricInfo kDroppedInfo{ "Weather storm tracks dropped", "Storm tracks beyond the per-week event cap", "count" };
    auto& metrics = Dia::Observation::Metric::MetricRegistry::Instance();
    mRaining = metrics.RegisterGauge(
        Dia::Core::StringCRC(World::MetricName(World::kWeather, "raining_cells").c_str()), kRainingInfo);
    mMoisture = metrics.RegisterGauge(
        Dia::Core::StringCRC(World::MetricName(World::kWeather, "mean_moisture").c_str()), kMoistureInfo);
    mDropped = metrics.RegisterCounter(
        Dia::Core::StringCRC(World::MetricName(World::kWeather, "storm_tracks_dropped").c_str()), kDroppedInfo);
}

void WeatherMetrics::Record(const Draoi::HexWorld::Weather::WeatherGridTotals& totals, uint32_t tracksDropped)
{
    if (mRaining != nullptr) { mRaining->Set(static_cast<double>(totals.rainingCellCount)); }
    if (mMoisture != nullptr) { mMoisture->Set(totals.meanMoisture); }
    if (mDropped != nullptr && tracksDropped > 0) { mDropped->Inc(tracksDropped); }
}

}  // namespace WeatherDebug
}  // namespace CoW
