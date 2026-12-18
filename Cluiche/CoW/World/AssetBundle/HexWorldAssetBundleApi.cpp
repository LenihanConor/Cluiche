#include "HexWorldAssetBundleApi.h"

namespace CoW {

HexWorldAssetBundleApi::HexWorldAssetBundleApi(BundleLoader& loader, Draoi::HexWorld::AssetBundle::ParticipantRegistry& registry,
    const Draoi::HexWorld::AssetBundle::PartKinds& kinds, std::function<bool(const char*)> isStale)
    : mLoader(loader), mRegistry(registry), mKinds(kinds), mIsStale(std::move(isStale))
{
}

bool HexWorldAssetBundleApi::RequestLoad(const char* bundleId, std::string& error)
{
    if (!mLoader.RequestLoad(bundleId != nullptr ? bundleId : "", error)) { return false; }
    mRequested = true;
    return true;
}

WorldBundlePoll HexWorldAssetBundleApi::Poll(WorldBundleStatus& status, std::string& error)
{
    if (mLoader.IsLoading()) { return WorldBundlePoll::kPending; }
    if (!mRequested)
    {
        error = "no load was requested";
        return WorldBundlePoll::kFailed;
    }
    switch (mLoader.State())
    {
    case BundleLoadState::Done:
    case BundleLoadState::Partial:
        status = Describe();
        return WorldBundlePoll::kLoaded;
    case BundleLoadState::Failed:
        error = mLoader.LastError();
        return WorldBundlePoll::kFailed;
    default:
        error = "no load was requested";
        return WorldBundlePoll::kFailed;
    }
}

bool HexWorldAssetBundleApi::IsReady(uint32_t worldRevision) const
{
    for (const Dia::Core::StringCRC& kind : { mKinds.weather, mKinds.ecology, mKinds.hydro })
    {
        Draoi::HexWorld::AssetBundle::IWorldAssetParticipant* p = mRegistry.Find(kind);
        if (p != nullptr && !p->IsReady(worldRevision)) { return false; }
    }
    return true;
}

WorldBundleStatus HexWorldAssetBundleApi::Describe() const
{
    WorldBundleStatus s;
    s.state = BundleLoader::StateName(mLoader.State());
    s.bundleId = mLoader.LoadedBundleId();
    s.lastError = mLoader.LastError();
    s.partial = mLoader.Partial();
    s.worldRevision = mLoader.WorldRevision();

    // The terrain participant's Capture() is {source, id, hash, size}; a null-object participant yields null Json.
    if (Draoi::HexWorld::AssetBundle::IWorldAssetParticipant* terrain = mRegistry.Find(mKinds.terrain))
    {
        const Json::Value capture = terrain->Capture();
        if (capture.isObject())
        {
            if (capture["size"].isString()) { s.terrainSize = capture["size"].asString(); }
            if (capture["hash"].isString()) { s.contentHash = capture["hash"].asString(); }
        }
    }

    if (mIsStale)
    {
        const BundleLoader::LoadedParts& parts = mLoader.Loaded();
        const struct { const char* name; const std::string& path; } checks[] = {
            { "weather", parts.weather }, { "ecology", parts.ecology }, { "hydro", parts.hydro }, { "startState", parts.startState } };
        for (const auto& c : checks)
            if (!c.path.empty() && mIsStale(c.name)) { s.staleParts.push_back(c.name); }
    }
    return s;
}

} // namespace CoW
