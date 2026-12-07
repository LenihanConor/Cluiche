#pragma once
// Metrics for the bundle loader, published from its counters (cow.worldbundle.*):
// loads, failures, partials, packs_applied (counters) and step_ms (gauge, wall ms of the last loader step).
#include <Modules/HexWorldAssetBundle/BundleLoader.h>

namespace Dia { namespace Observation { namespace Metric { class Gauge; class Counter; } } }

namespace CoW {

class HexWorldAssetBundleMetrics
{
public:
    // Registers the metrics (re-registering returns the existing ones). `counters` must outlive this object.
    explicit HexWorldAssetBundleMetrics(const BundleLoaderCounters& counters);
    // Advances the registry counters by what the loader counted since the last call and sets step_ms.
    void Publish();

private:
    const BundleLoaderCounters& mCounters;
    BundleLoaderCounters mPublished;
    Dia::Observation::Metric::Counter* mLoads = nullptr;
    Dia::Observation::Metric::Counter* mFailures = nullptr;
    Dia::Observation::Metric::Counter* mPartials = nullptr;
    Dia::Observation::Metric::Counter* mPacks = nullptr;
    Dia::Observation::Metric::Gauge* mStepMs = nullptr;
};

} // namespace CoW
