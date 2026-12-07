#pragma once
#include <DraoiHexWorldAssetBundle/ParticipantRegistry.h>
#include <Modules/HexWorldAssetBundle/BundleModuleConfig.h>
#include <Shared/HexWorldAssetBundle/IWorldAssetParticipantProvider.h>

#include <functional>
#include <string>
#include <vector>

namespace CoW {

// Registers the configured participants into a library registry. The resolver maps a module name to its provider
// (null when the module is not in the stage). Absent modules or kinds are not errors.
class ParticipantWiring
{
public:
    using Resolver = std::function<IWorldAssetParticipantProvider*(const std::string& moduleName)>;

    void Register(const BundleModuleConfig& config, const Resolver& resolver);

    Draoi::HexWorld::AssetBundle::ParticipantRegistry& Registry() { return mRegistry; }
    const std::vector<std::string>& PresentKinds() const { return mPresent; }
    const std::vector<std::string>& AbsentKinds() const { return mAbsent; }
    const std::vector<std::string>& RefusedKinds() const { return mRefused; }

private:
    Draoi::HexWorld::AssetBundle::ParticipantRegistry mRegistry;
    std::vector<std::string> mPresent;
    std::vector<std::string> mAbsent;
    std::vector<std::string> mRefused;
};

} // namespace CoW
