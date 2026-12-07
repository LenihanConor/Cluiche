#include "HexWorldAssetBundleMetrics.h"

#include <DiaCore/CRC/StringCRC.h>
#include <DiaObservation/Metric/Counter.h>
#include <DiaObservation/Metric/Gauge.h>
#include <DiaObservation/Metric/MetricRegistry.h>

namespace CoW {

HexWorldAssetBundleMetrics::HexWorldAssetBundleMetrics(const BundleLoaderCounters& counters) : mCounters(counters)
{
    using Dia::Observation::Metric::MetricInfo;
    static const MetricInfo kLoadsInfo{ "World bundle loads", "Bundles that loaded completely", "count" };
    static const MetricInfo kFailuresInfo{ "World bundle failures", "Bundle loads that failed and rolled back", "count" };
    static const MetricInfo kPartialsInfo{ "World bundle partials", "Bundle loads that finished partial (start state skipped)", "count" };
    static const MetricInfo kPacksInfo{ "World bundle packs applied", "Packs and start states handed to participants", "count" };
    static const MetricInfo kStepInfo{ "World bundle step ms", "Wall time of the most recent loader step", "ms" };
    auto& metrics = Dia::Observation::Metric::MetricRegistry::Instance();
    mLoads = metrics.RegisterCounter(Dia::Core::StringCRC("cow.worldbundle.loads"), kLoadsInfo);
    mFailures = metrics.RegisterCounter(Dia::Core::StringCRC("cow.worldbundle.failures"), kFailuresInfo);
    mPartials = metrics.RegisterCounter(Dia::Core::StringCRC("cow.worldbundle.partials"), kPartialsInfo);
    mPacks = metrics.RegisterCounter(Dia::Core::StringCRC("cow.worldbundle.packs_applied"), kPacksInfo);
    mStepMs = metrics.RegisterGauge(Dia::Core::StringCRC("cow.worldbundle.step_ms"), kStepInfo);
}

void HexWorldAssetBundleMetrics::Publish()
{
    auto advance = [](Dia::Observation::Metric::Counter* c, uint32_t now, uint32_t& published)
    {
        if (c != nullptr && now > published) { c->Inc(now - published); }
        published = now;
    };
    advance(mLoads, mCounters.loads, mPublished.loads);
    advance(mFailures, mCounters.failures, mPublished.failures);
    advance(mPartials, mCounters.partials, mPublished.partials);
    advance(mPacks, mCounters.packsApplied, mPublished.packsApplied);
    if (mStepMs != nullptr) { mStepMs->Set(mCounters.lastStepMs); }
}

} // namespace CoW
