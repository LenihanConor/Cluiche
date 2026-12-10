#pragma once
#include <World/AssetBundle/BundleLoader.h>
#include <World/AssetBundle/IHexWorldAssetBundleApi.h>

#include <functional>

namespace CoW {

// Adapter from the loader and the participant registry to IHexWorldAssetBundleApi. Plain class: no bus, no singletons.
class HexWorldAssetBundleApi : public IHexWorldAssetBundleApi
{
public:
    // `isStale` is optional ("weather" | "ecology" | "hydro" | "startState"), like WorldBundleCommandSeams::isStale.
    HexWorldAssetBundleApi(BundleLoader& loader, Draoi::HexWorld::AssetBundle::ParticipantRegistry& registry,
                           const Draoi::HexWorld::AssetBundle::PartKinds& kinds,
                           std::function<bool(const char*)> isStale = nullptr);

    bool RequestLoad(const char* bundleId, std::string& error) override;
    WorldBundlePoll Poll(WorldBundleStatus& status, std::string& error) override;
    bool IsReady(uint32_t worldRevision) const override;
    WorldBundleStatus Describe() const override;
    std::vector<std::string> ListBundleIds() const override { return mLoader.ListBundleIds(); }

private:
    BundleLoader& mLoader;
    Draoi::HexWorld::AssetBundle::ParticipantRegistry& mRegistry;
    Draoi::HexWorld::AssetBundle::PartKinds mKinds;
    std::function<bool(const char*)> mIsStale;
    bool mRequested = false;
};

} // namespace CoW
