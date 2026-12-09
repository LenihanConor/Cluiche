#pragma once
#include <DraoiHexWorldAssetBundle/ParticipantRegistry.h>
#include <Modules/HexWorldAssetBundle/BundleModuleConfig.h>
#include <Shared/HexWorldAssetBundle/IWorldAssetParticipantProvider.h>

#include <functional>
#include <string>
#include <vector>

namespace CoW {

// Registers the configured participants into a library registry. The resolver maps a module name to its provider
// (null when the module is not in the stage). Absent modules or kinds are not errors. The owner re-registers when
// IsCurrent() turns false: the participants' modules can start and stop with stages.
class ParticipantWiring
{
public:
    using Resolver = std::function<IWorldAssetParticipantProvider*(const std::string& moduleName)>;

    // Replaces the whole wiring with what the resolver gives now (a rewire never stacks registrations).
    void Register(const BundleModuleConfig& config, const Resolver& resolver);
    // True while the resolver still gives exactly the participants registered last time (same pointers, same absences).
    bool IsCurrent(const BundleModuleConfig& config, const Resolver& resolver) const;
    void Clear();

    Draoi::HexWorld::AssetBundle::ParticipantRegistry& Registry() { return mRegistry; }
    const std::vector<std::string>& PresentKinds() const { return mPresent; }
    const std::vector<std::string>& AbsentKinds() const { return mAbsent; }
    const std::vector<std::string>& RefusedKinds() const { return mRefused; }

private:
    Draoi::HexWorld::AssetBundle::ParticipantRegistry mRegistry;
    std::vector<Draoi::HexWorld::AssetBundle::IWorldAssetParticipant*> mResolved;   // per config entry; null = absent
    std::vector<std::string> mPresent;
    std::vector<std::string> mAbsent;
    std::vector<std::string> mRefused;
};

} // namespace CoW
