#include <World/Hydrology/Debug/HydrologyMetrics.h>

#include <Shared/WorldSimNames.h>

#include <DiaCore/CRC/StringCRC.h>
#include <DiaObservation/Metric/Counter.h>
#include <DiaObservation/Metric/Gauge.h>
#include <DiaObservation/Metric/MetricRegistry.h>

#include <cmath>

namespace CoW {
namespace Hydrology {

HydrologyMetrics::HydrologyMetrics()
{
    using Dia::Observation::Metric::MetricInfo;
    static const MetricInfo kBalanceInfo{ "Hydrology balance error", "Absolute water balance error of the last committed hydrology week", "units" };
    static const MetricInfo kDroppedInfo{ "Hydrology events dropped", "History events beyond the per-type weekly cap", "count" };
    auto& metrics = Dia::Observation::Metric::MetricRegistry::Instance();
    mBalanceError = metrics.RegisterGauge(
        Dia::Core::StringCRC(World::MetricName(World::kHydro, "balance_error").c_str()), kBalanceInfo);
    mEventsDropped = metrics.RegisterCounter(
        Dia::Core::StringCRC(World::MetricName(World::kHydro, "events_dropped").c_str()), kDroppedInfo);
}

void HydrologyMetrics::RecordBalance(double error)
{
    if (mBalanceError != nullptr) { mBalanceError->Set(std::fabs(error)); }
}

void HydrologyMetrics::RecordEventsDropped(uint64_t droppedTotal)
{
    if (mEventsDropped != nullptr && droppedTotal > mDroppedPublished) { mEventsDropped->Inc(droppedTotal - mDroppedPublished); }
    mDroppedPublished = droppedTotal;
}

}  // namespace Hydrology
}  // namespace CoW
