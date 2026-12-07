#pragma once
// IWeatherTestbedBundleLoader: the seam between WeatherTestbedModule and whatever loads a baked world bundle by id.
// Shaped after DraoiHexWorldAssetBundle (`cow.world.bundle.load` request, status poll, `IsReady(worldRevision)`) so the
// real adapter (plan row 32) is a thin wrapper; nothing here depends on that system. SimPU only.
#include "WeatherTestbedBundleStatus.h"

namespace CoW {

enum class WeatherTestbedLoadPoll : uint8_t
{
    kPending,   // still loading
    kLoaded,    // `status` is filled in
    kFailed,    // the load failed; `error` names why
};

class IWeatherTestbedBundleLoader
{
public:
    virtual ~IWeatherTestbedBundleLoader() = default;

    // Starts loading `bundleId`. False = the request was not accepted (loader busy or unknown id); `error` says why.
    virtual bool RequestLoad(const char* bundleId, std::string& error) = 0;

    // Progress of the request in flight. On kLoaded `status` holds the bundle; on kFailed `error` holds the reason.
    virtual WeatherTestbedLoadPoll Poll(WeatherTestbedBundleStatus& status, std::string& error) = 0;
};

} // namespace CoW
