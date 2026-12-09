#include "BundleHealthReporter.h"

namespace CoW {

Dia::Core::StringCRC BundleHealthReporter::GetReporterName() const { return Dia::Core::StringCRC("cow.worldbundle"); }

Dia::Observation::Health::Health BundleHealthReporter::Report() const
{
    using Dia::Observation::Health::HealthStatus;
    Dia::Observation::Health::Health h;
    h.status = HealthStatus::kOK;
    h.errors = mLoader.Counters().failures;
    h.warnings = mLoader.Counters().partials;
    h.reason = Dia::Core::StringCRC::kZero;
    if (mLoader.State() == BundleLoadState::Failed)
    {
        h.status = HealthStatus::kDegraded;
        h.reason = Dia::Core::StringCRC("failed");
    }
    else if (mLoader.Degraded())
    {
        h.status = HealthStatus::kDegraded;
        h.reason = Dia::Core::StringCRC("partial");
    }
    return h;
}

} // namespace CoW
