#pragma once
#include <DiaObservation/Health/IHealthReporter.h>
#include <Modules/HexWorldAssetBundle/BundleLoader.h>

namespace CoW {

// Degraded while the loader status is partial or failed; OK otherwise (idle, loading, after a good load).
class BundleHealthReporter : public Dia::Observation::Health::IHealthReporter
{
public:
    explicit BundleHealthReporter(const BundleLoader& loader) : mLoader(loader) {}
    Dia::Core::StringCRC GetReporterName() const override;
    Dia::Observation::Health::Health Report() const override;

private:
    const BundleLoader& mLoader;
};

} // namespace CoW
