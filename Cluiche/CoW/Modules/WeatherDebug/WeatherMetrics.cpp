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
    static const MetricInfo kActiveInfo{ "Weather influences active", "Live influences in the book after the last applied step", "count" };
    static const MetricInfo kRejectedInfo{ "Weather influences rejected", "AddInfluence calls rejected", "count" };
    mInfluencesActive = metrics.RegisterGauge(
        Dia::Core::StringCRC(World::MetricName(World::kWeather, "influences_active").c_str()), kActiveInfo);
    mInfluencesRejected = metrics.RegisterCounter(
        Dia::Core::StringCRC(World::MetricName(World::kWeather, "influences_rejected").c_str()), kRejectedInfo);
    static const MetricInfo kPassMsInfo{ "Weather influence pass ms", "Wall time of pass 0 (influences) in the last applied step; 0 when skipped", "ms" };
    mInfluencePassMs = metrics.RegisterGauge(
        Dia::Core::StringCRC(World::MetricName(World::kWeather, "influence_pass_ms").c_str()), kPassMsInfo);
    static const MetricInfo kPreviewInfo{ "Weather influence previews active", "Influence previews tracked by the smoothing preview after the last applied step", "count" };
    mPreviewActive = metrics.RegisterGauge(
        Dia::Core::StringCRC(World::MetricName(World::kWeather, "preview_active").c_str()), kPreviewInfo);
}

void WeatherMetrics::RecordPreview(uint32_t active)
{
    if (mPreviewActive != nullptr) { mPreviewActive->Set(static_cast<double>(active)); }
}

void WeatherMetrics::RecordInfluences(uint32_t active, uint32_t rejectedTotal, double passMs)
{
    if (mInfluencePassMs != nullptr) { mInfluencePassMs->Set(passMs); }
    if (mInfluencesActive != nullptr) { mInfluencesActive->Set(static_cast<double>(active)); }
    if (mInfluencesRejected != nullptr && rejectedTotal > mRejectedPublished) { mInfluencesRejected->Inc(rejectedTotal - mRejectedPublished); }
    mRejectedPublished = rejectedTotal;
}

void WeatherMetrics::Record(const Draoi::HexWorld::Weather::WeatherGridTotals& totals, uint32_t tracksDropped)
{
    if (mRaining != nullptr) { mRaining->Set(static_cast<double>(totals.rainingCellCount)); }
    if (mMoisture != nullptr) { mMoisture->Set(totals.meanMoisture); }
    if (mDropped != nullptr && tracksDropped > 0) { mDropped->Inc(tracksDropped); }
}

}  // namespace WeatherDebug
}  // namespace CoW
