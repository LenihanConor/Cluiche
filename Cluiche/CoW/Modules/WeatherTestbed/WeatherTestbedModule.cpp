#include "WeatherTestbedModule.h"
#include <Modules/Weather/WeatherModule.h>
#include <DiaApplicationFlow/Application.h>
#include <DiaApplicationFlow/RegistrationMacrosV2.h>
#include <DiaObservation/Log/DiaLog.h>

#include <chrono>

namespace CoW {

const Dia::Core::StringCRC WeatherTestbedModule::kTypeId("WeatherTestbedModule");

namespace { constexpr const char* kLog = "WeatherTestbed"; }

//-----------------------------------------------------------------------------
WeatherTestbedModule::WeatherTestbedModule(const Dia::Core::StringCRC& instanceId)
    : SimModule(instanceId)
{
}

//-----------------------------------------------------------------------------
Dia::ApplicationFlow::StartResult WeatherTestbedModule::DoStart()
{
    DIA_LOG_INFO(kLog, "WeatherTestbedModule: started (shell)");
    return Dia::ApplicationFlow::StartResult::kReady;
}

//-----------------------------------------------------------------------------
double WeatherTestbedModule::NowMs() const
{
    if (mClockMs) { return mClockMs(); }
    using namespace std::chrono;
    return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}

//-----------------------------------------------------------------------------
bool WeatherTestbedModule::WeatherReady(uint32_t revision)
{
    if (mWeatherReady) { return mWeatherReady(revision); }
    WeatherModule* weather = mWeatherRef.Get();
    return weather != nullptr && weather->IsReady(revision);
}

//-----------------------------------------------------------------------------
void WeatherTestbedModule::FailBundle(const char* bundleId, const std::string& why)
{
    mBundleState = WeatherTestbedBundleState::kFailed;
    mBundleError = why;
    mPendingLoaded = false;
    DIA_LOG_WARNING(kLog, "WeatherTestbedModule: bundle '%s' load failed (%s); keeping '%s'", bundleId, why.c_str(),
                    mBundleStatus.bundleId.c_str());
}

//-----------------------------------------------------------------------------
bool WeatherTestbedModule::LoadBundle(const char* bundleId)
{
    if (mBundleState == WeatherTestbedBundleState::kRequested)
    {
        mBundleError = "a bundle load is already in flight";
        DIA_LOG_WARNING(kLog, "WeatherTestbedModule: load of '%s' refused: %s ('%s')", bundleId, mBundleError.c_str(),
                        mRequestedId.c_str());
        return false;
    }
    if (mLoader == nullptr)
    {
        FailBundle(bundleId, "no bundle loader");
        return false;
    }
    std::string error;
    if (!mLoader->RequestLoad(bundleId, error))
    {
        FailBundle(bundleId, error);
        return false;
    }
    mBundleState = WeatherTestbedBundleState::kRequested;
    mBundleError.clear();
    mPendingLoaded = false;
    mRequestedId = bundleId;
    mRequestedAtMs = NowMs();
    DIA_LOG_INFO(kLog, "WeatherTestbedModule: bundle '%s' load requested", bundleId);
    return true;
}

//-----------------------------------------------------------------------------
void WeatherTestbedModule::DoUpdate(const Dia::SimTime::SimTimeContext&)
{
    if (mBundleState != WeatherTestbedBundleState::kRequested) { return; }
    if (!mPendingLoaded)
    {
        std::string error;
        switch (mLoader->Poll(mPendingBundle, error))
        {
        case WeatherTestbedLoadPoll::kPending: return;
        case WeatherTestbedLoadPoll::kFailed: FailBundle(mRequestedId.c_str(), error); return;
        case WeatherTestbedLoadPoll::kLoaded: mPendingLoaded = true; break;
        }
    }
    if (!WeatherReady(mPendingBundle.revision)) { return; }
    mBundleStatus = mPendingBundle;
    mBundleState = WeatherTestbedBundleState::kReady;
    mPendingLoaded = false;
    mWorldReadyMs = NowMs() - mRequestedAtMs;
    DIA_LOG_INFO(kLog, "WeatherTestbedModule: bundle '%s' ready (revision %u, %.0f ms)", mBundleStatus.bundleId.c_str(),
                 mBundleStatus.revision, mWorldReadyMs);
}

//-----------------------------------------------------------------------------
Dia::ApplicationFlow::StopResult WeatherTestbedModule::DoStop()
{
    DIA_LOG_INFO(kLog, "WeatherTestbedModule: stopped");
    return Dia::ApplicationFlow::StopResult::kDone;
}

} // namespace CoW

namespace { using WeatherTestbedModule_ = CoW::WeatherTestbedModule; }
DIA_MODULE(WeatherTestbedModule_);
DIA_DESCRIBE(WeatherTestbedModule_::kTypeId, "WeatherTestbed stage state owner (shell).");
