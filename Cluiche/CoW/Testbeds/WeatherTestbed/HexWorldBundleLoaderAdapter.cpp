#include "HexWorldBundleLoaderAdapter.h"
#include <World/AssetBundle/InitialBundlePicker.h>
#include <DiaObservation/Log/DiaLog.h>

#include <cstdlib>

namespace CoW {

namespace { constexpr const char* kLog = "WeatherTestbed"; }

HexWorldBundleLoaderAdapter::HexWorldBundleLoaderAdapter(ApiLookup api, HintLookup hint)
    : mApi(std::move(api)), mHint(std::move(hint))
{
}

//-----------------------------------------------------------------------------
bool HexWorldBundleLoaderAdapter::RequestLoad(const char* bundleId, std::string& error)
{
    IHexWorldAssetBundleApi* api = mApi ? mApi() : nullptr;
    if (api == nullptr)
    {
        error = "HexWorldAssetBundle module is not available";
        DIA_LOG_WARNING(kLog, "HexWorldBundleLoaderAdapter: load of '%s' refused: %s", bundleId, error.c_str());
        return false;
    }
    return api->RequestLoad(bundleId, error);
}

//-----------------------------------------------------------------------------
WeatherTestbedLoadPoll HexWorldBundleLoaderAdapter::Poll(WeatherTestbedBundleStatus& status, std::string& error)
{
    IHexWorldAssetBundleApi* api = mApi ? mApi() : nullptr;
    if (api == nullptr)
    {
        error = "HexWorldAssetBundle module is not available";
        DIA_LOG_WARNING(kLog, "HexWorldBundleLoaderAdapter: poll failed: %s", error.c_str());
        return WeatherTestbedLoadPoll::kFailed;
    }
    WorldBundleStatus s;
    switch (api->Poll(s, error))
    {
    case WorldBundlePoll::kPending: return WeatherTestbedLoadPoll::kPending;
    case WorldBundlePoll::kFailed: return WeatherTestbedLoadPoll::kFailed;   // the module's reason is already in `error`
    case WorldBundlePoll::kLoaded: break;
    }
    status.bundleId = s.bundleId;
    status.size = s.terrainSize;
    status.terrainHash = s.contentHash.empty() ? 0ull : std::strtoull(s.contentHash.c_str(), nullptr, 16);
    status.revision = s.worldRevision;
    return WeatherTestbedLoadPoll::kLoaded;
}

//-----------------------------------------------------------------------------
bool HexWorldBundleLoaderAdapter::IsWorldReady(uint32_t revision)
{
    IHexWorldAssetBundleApi* api = mApi ? mApi() : nullptr;
    return api != nullptr && api->IsReady(revision);
}

//-----------------------------------------------------------------------------
std::vector<std::string> HexWorldBundleLoaderAdapter::ListBundleIds()
{
    IHexWorldAssetBundleApi* api = mApi ? mApi() : nullptr;
    return api != nullptr ? api->ListBundleIds() : std::vector<std::string>();
}

//-----------------------------------------------------------------------------
std::string HexWorldBundleLoaderAdapter::ResolveInitialBundle(const std::string& configured)
{
    SessionHint* hint = mHint ? mHint() : nullptr;
    if (hint == nullptr) { return configured; }
    // SessionHint logs the Warning for an unreadable or invalid hint; Pick then falls through to `configured`.
    const std::string picked = InitialBundlePicker::Pick(*hint, configured, configured);
    return picked.empty() ? configured : picked;
}

} // namespace CoW
