#pragma once
// FakeBundleLoader: scripted IWeatherTestbedBundleLoader for tests. Known bundles are registered with their status; a
// request for a known id completes after `pollsToComplete` polls (0 = first poll), an unknown id is refused at request
// time, and `failNext` makes the next accepted load fail at poll time.
#include "Testbeds/WeatherTestbed/IWeatherTestbedBundleLoader.h"
#include <vector>

namespace CoW {
namespace Testing {

class FakeBundleLoader : public IWeatherTestbedBundleLoader
{
public:
    void AddBundle(const WeatherTestbedBundleStatus& s) { mKnown.push_back(s); }

    bool RequestLoad(const char* bundleId, std::string& error) override
    {
        ++requestCount;
        lastRequested = bundleId;
        for (const WeatherTestbedBundleStatus& s : mKnown)
        {
            if (s.bundleId == bundleId) { mCurrent = s; mPolls = 0; mActive = true; return true; }
        }
        error = std::string("unknown bundle '") + bundleId + "'";
        return false;
    }

    WeatherTestbedLoadPoll Poll(WeatherTestbedBundleStatus& status, std::string& error) override
    {
        ++pollCount;
        if (!mActive) { error = "no load in flight"; return WeatherTestbedLoadPoll::kFailed; }
        if (mPolls++ < pollsToComplete) { return WeatherTestbedLoadPoll::kPending; }
        mActive = false;
        if (failNext) { failNext = false; error = "bundle file unreadable"; return WeatherTestbedLoadPoll::kFailed; }
        status = mCurrent;
        return WeatherTestbedLoadPoll::kLoaded;
    }

    std::vector<std::string> ListBundleIds() override
    {
        std::vector<std::string> ids;
        for (const WeatherTestbedBundleStatus& s : mKnown) { ids.push_back(s.bundleId); }
        return ids;
    }

    uint32_t pollsToComplete = 0;
    bool failNext = false;
    uint32_t requestCount = 0;
    uint32_t pollCount = 0;
    std::string lastRequested;

private:
    std::vector<WeatherTestbedBundleStatus> mKnown;
    WeatherTestbedBundleStatus mCurrent;
    uint32_t mPolls = 0;
    bool mActive = false;
};

} // namespace Testing
} // namespace CoW
