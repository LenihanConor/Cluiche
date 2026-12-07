#pragma once
// WeatherTestbedModule: the WeatherTestbed stage's own state owner. Shell only for now (Feature 1, plan task 2): it
// registers with the application and logs its lifecycle. World load, step mode and the checks attach here in later tasks.
// Spec: docs/specs/applications/cow/systems/weathertestbed/stage-and-world.md (WeatherTestbedModule).
#include <DiaApplicationFlow/SimModule.h>
#include <DiaApplicationFlow/PUAffinity.h>
#include <Modules/Weather/WeatherModule.h>
#include <DiaApplicationFlow/ModuleRefV2.h>
#include <DiaCore/CRC/StringCRC.h>
#include <Shared/Weather/WeatherTestbed/IWeatherTestbedBundleLoader.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedBundleStatus.h>

#include <functional>
#include <string>

namespace CoW {

// Bundle-load state machine: Idle -> Requested -> Ready | Failed (Ready/Failed may start a new load).
enum class WeatherTestbedBundleState : uint8_t { kIdle, kRequested, kReady, kFailed };

class WeatherTestbedModule : public Dia::ApplicationFlow::SimModule
{
public:
    static const Dia::Core::StringCRC kTypeId;
    static constexpr Dia::ApplicationFlow::PUAffinity kAllowedPUs = Dia::ApplicationFlow::PUAffinity::kSim;
    static constexpr const char* kDescription = "WeatherTestbed stage state owner (shell)";

    explicit WeatherTestbedModule(const Dia::Core::StringCRC& instanceId);

    // ---- Bundle load (plan row 31). SimPU only. ----
    // Asks the loader for `bundleId`. False (and the state/previous bundle are unchanged, except a refused request which
    // sets Failed) when a load is already in flight, there is no loader, or the loader refuses. The new bundle becomes
    // the reported one only when the loader has loaded it AND the weather is ready for its revision.
    bool LoadBundle(const char* bundleId);
    WeatherTestbedBundleState GetBundleState() const { return mBundleState; }
    // The last Ready bundle (empty before the first). A failed load never replaces it.
    const WeatherTestbedBundleStatus& GetBundleStatus() const { return mBundleStatus; }
    // Milliseconds from the last load request to Ready; negative until a load has reached Ready.
    double GetWorldReadyMs() const { return mWorldReadyMs; }
    const std::string& GetLastBundleError() const { return mBundleError; }

    // Seams. The loader is borrowed; production wires the real adapter (plan row 32). With no probe the weather is
    // resolved through ModuleRef<WeatherModule>; a missing WeatherModule counts as not ready.
    void SetBundleLoader(IWeatherTestbedBundleLoader* loader) { mLoader = loader; }
    void SetWeatherReadyProbe(std::function<bool(uint32_t)> probe) { mWeatherReady = std::move(probe); }
    void SetClockMs(std::function<double()> clock) { mClockMs = std::move(clock); }

protected:
    Dia::ApplicationFlow::StartResult DoStart() override;
    void DoUpdate(const Dia::SimTime::SimTimeContext& ctx) override;
    Dia::ApplicationFlow::StopResult DoStop() override;

private:
    bool WeatherReady(uint32_t revision);
    double NowMs() const;
    void FailBundle(const char* bundleId, const std::string& why);

    IWeatherTestbedBundleLoader* mLoader = nullptr;
    std::function<bool(uint32_t)> mWeatherReady;
    std::function<double()> mClockMs;
    Dia::ApplicationFlow::ModuleRef<WeatherModule> mWeatherRef{this};

    WeatherTestbedBundleState mBundleState = WeatherTestbedBundleState::kIdle;
    WeatherTestbedBundleStatus mBundleStatus;     // last Ready bundle
    WeatherTestbedBundleStatus mPendingBundle;    // loaded, waiting for the weather
    bool mPendingLoaded = false;
    std::string mRequestedId;
    double mRequestedAtMs = 0.0;
    double mWorldReadyMs = -1.0;
    std::string mBundleError;
};

} // namespace CoW
