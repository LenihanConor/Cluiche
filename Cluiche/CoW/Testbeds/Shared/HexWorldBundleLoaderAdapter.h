#pragma once
// HexWorldBundleLoaderAdapter: the real IWeatherTestbedBundleLoader (plan row 32). A thin wrapper over
// HexWorldAssetBundleModule's in-process API (IHexWorldAssetBundleApi): load by id, status from the poll, readiness from
// the module's participants, and the initial bundle through the module's SessionHint and InitialBundlePicker.
// The module and hint are reached through lookups (the owner passes ModuleRef-backed lambdas), so the adapter holds no
// pointer that can outlive the module and uses no singleton. SimPU only.
#include <Testbeds/WeatherTestbed/IWeatherTestbedBundleLoader.h>
#include <World/AssetBundle/IHexWorldAssetBundleApi.h>
#include <World/AssetBundle/SessionHint.h>

#include <functional>

namespace CoW {

class HexWorldBundleLoaderAdapter : public IWeatherTestbedBundleLoader
{
public:
    using ApiLookup = std::function<IHexWorldAssetBundleApi*()>;   // null while the bundle module is not active
    using HintLookup = std::function<SessionHint*()>;              // null when there is no hint reader

    HexWorldBundleLoaderAdapter(ApiLookup api, HintLookup hint);

    bool RequestLoad(const char* bundleId, std::string& error) override;
    WeatherTestbedLoadPoll Poll(WeatherTestbedBundleStatus& status, std::string& error) override;
    bool IsWorldReady(uint32_t revision) override;
    std::vector<std::string> ListBundleIds() override;
    std::string ResolveInitialBundle(const std::string& configured) override;

private:
    ApiLookup mApi;
    HintLookup mHint;
};

} // namespace CoW
