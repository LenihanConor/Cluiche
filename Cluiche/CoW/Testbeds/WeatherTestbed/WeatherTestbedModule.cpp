#include "WeatherTestbedModule.h"
#include <World/Weather/WeatherModule.h>
#include <DiaApplicationFlow/Application.h>
#include <DiaApplicationFlow/RegistrationMacrosV2.h>
#include <DiaObservation/Log/DiaLog.h>

#include <DiaCore/Json/external/json/json.h>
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
    if (mLoader == nullptr)
    {
        // Real path: the adapter reaches the bundle module's API and session hint through the ModuleRef on each call.
        mOwnedLoader.reset(new HexWorldBundleLoaderAdapter(
            [this]() -> IHexWorldAssetBundleApi* { HexWorldAssetBundleModule* m = mBundleRef.Get(); return m != nullptr ? m->Api() : nullptr; },
            [this]() -> SessionHint* { HexWorldAssetBundleModule* m = mBundleRef.Get(); return m != nullptr ? m->Hint() : nullptr; }));
        mLoader = mOwnedLoader.get();
    }
    if (mLoader != nullptr)
    {
        const std::string initial = mLoader->ResolveInitialBundle(mConfiguredBundle);
        if (initial != mConfiguredBundle)
        {
            DIA_LOG_INFO(kLog, "WeatherTestbedModule: session hint selects bundle '%s' over '%s'", initial.c_str(),
                         mConfiguredBundle.c_str());
        }
        LoadBundle(initial.c_str());
    }
    else { DIA_LOG_WARNING(kLog, "WeatherTestbedModule: no bundle loader, '%s' not requested", mConfiguredBundle.c_str()); }
    DIA_LOG_INFO(kLog, "WeatherTestbedModule: started (bundle '%s')", mConfiguredBundle.c_str());
    return Dia::ApplicationFlow::StartResult::kReady;
}

//-----------------------------------------------------------------------------
void WeatherTestbedModule::ApplyWorldBundle(const char* json, const char* source)
{
    if (json == nullptr || json[0] == 0) { return; }
    Json::Value root;
    if (!Json::Reader().parse(json, root) || !root.isObject())
    {
        DIA_LOG_WARNING(kLog, "WeatherTestbedModule: %s is not a JSON object, ignored", source);
        return;
    }
    if (!root.isMember("world_bundle")) { return; }
    const Json::Value& v = root["world_bundle"];
    if (!v.isString() || v.asString().empty())
    {
        DIA_LOG_WARNING(kLog, "WeatherTestbedModule: %s world_bundle must be a non-empty string, using '%s'", source,
                        kDefaultBundleId);
        mConfiguredBundle = kDefaultBundleId;
        return;
    }
    // "@default" is the game default world (cow.diagame default_world); the asset bundle module that owns that lookup
    // is not built yet, so it resolves to the shipped default id.
    mConfiguredBundle = (v.asString() == "@default") ? std::string(kDefaultBundleId) : v.asString();
}

void WeatherTestbedModule::OnConfigure(const char* configJson) { ApplyWorldBundle(configJson, "config"); }
void WeatherTestbedModule::OnStageLaunch(const char* overridesJson) { ApplyWorldBundle(overridesJson, "preset override"); }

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
    if (mLoader != nullptr && !mLoader->IsWorldReady(revision)) { return false; }   // the bundle's own participants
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
bool WeatherTestbedModule::ResolveSelectors(const Weather::WeatherStage& stage)
{
    std::string error;
    if (!mSelectorsLoaded)
    {
        if (!mSelectors.LoadFile(mSelectorsPath.c_str(), error)) { mSelectors.Clear(); return false; }   // logged; retried on the next bundle
        mSelectorsLoaded = true;
    }
    return mSelectors.Resolve(stage, error);   // a failure is logged and leaves no set: set_region names `selector`
}

//-----------------------------------------------------------------------------
bool WeatherTestbedModule::WireWeatherDebug(WeatherModule& weather, const WeatherTestbedDebugWiring::Hosts& hosts)
{
    WeatherTestbedDebugWiring::Targets targets;
    targets.commands = &weather.GetCommands();
    targets.events = &weather.GetHistoryEvents();
#ifdef DIA_DEBUG
    targets.domain = &weather.GetDebugDomain();
#endif
    return mDebugWiring.Wire(targets, hosts);
}

//-----------------------------------------------------------------------------
void WeatherTestbedModule::UnwireWeatherDebug()
{
    mDebugWiring.Unwire();
    mDebugWired = false;
    mDebugWaitFrames = 0;
    mDebugMissingWarned = false;
}

//-----------------------------------------------------------------------------
// Resolves the real collaborators each update until everything is wired (the recorder only exists after CellHistoryModule's
// first update). After kDebugWaitFrames it gives up with a Warning naming what is missing; nothing fails silently.
void WeatherTestbedModule::TryWireWeatherDebug()
{
    if (mDebugWired) { return; }
    static constexpr uint32_t kDebugWaitFrames = 300;
    WeatherModule* weather = mWeatherRef.Get();
    if (weather == nullptr)
    {
        if (++mDebugWaitFrames >= kDebugWaitFrames)
        {
            DIA_LOG_WARNING(kLog, "WeatherTestbedModule: WeatherModule unavailable - weather debug hand-offs not wired");
            mDebugWired = true;
        }
        return;
    }

    WeatherTestbedDebugWiring::Hosts hosts;
    Dia::CellHistory::CellHistoryModule* history = mHistoryRef.Get();
    hosts.recorder = history != nullptr ? history->GetRecorder() : nullptr;
    hosts.selectors = mSelectorSource ? mSelectorSource
                                      : std::function<const Draoi::HexWorld::CellSelectorSet*()>([this]() { return mSelectors.Set(); });
    hosts.day = [this]() -> Debug::ParamDayInfo
    {
        WorldStepModule* worldStep = mWorldStepRef.Get();
        if (worldStep == nullptr) { return Debug::ParamDayInfo(); }
        return WeatherTestbedDebugWiring::NextCaptureDay(worldStep->GetCurrentKey(), worldStep->IsDeferred() ? worldStep->GetConfig().applyAfterSteps : 0u);
    };
#ifdef DIA_DEBUG
    // The relay publishes the card's state to Main; the registry (read on Main) gets the relay's adapter, never the domain.
    if (mRelayRef.Get() != nullptr && mVisualDebuggerRef.Get() != nullptr)
    {
        hosts.attach = [this](Dia::VisualDebugger::IDebugDomain& d) -> Dia::VisualDebugger::IDebugDomain*
        {
            Cluiche::AppFlow::DomainStateRelayModule* relay = mRelayRef.Get();
            return relay != nullptr ? relay->Attach(d) : nullptr;
        };
        hosts.detach = [this](Dia::VisualDebugger::IDebugDomain& d)
        {
            if (Cluiche::AppFlow::DomainStateRelayModule* relay = mRelayRef.Get()) { relay->Detach(d); }
        };
        hosts.registerDomain = [this](Dia::VisualDebugger::IDebugDomain& d)
        {
            if (Cluiche::AppFlow::VisualDebuggerModule* vd = mVisualDebuggerRef.Get()) { vd->RegisterDomain(d); }
        };
        hosts.unregisterDomain = [this](Dia::VisualDebugger::IDebugDomain& d)
        {
            if (Cluiche::AppFlow::VisualDebuggerModule* vd = mVisualDebuggerRef.Get()) { vd->UnregisterDomain(d); }
        };
    }
#endif

    if (WireWeatherDebug(*weather, hosts)) { mDebugWired = true; return; }
    if (++mDebugWaitFrames >= kDebugWaitFrames)
    {
        DIA_LOG_WARNING(kLog, "WeatherTestbedModule: weather debug hand-offs incomplete after %u updates (%s) - giving up",
                        kDebugWaitFrames, mDebugWiring.IsRecorderWired() ? "card not registered" : "no CellHistoryRecorder");
        mDebugWired = true;
    }
}

//-----------------------------------------------------------------------------
void WeatherTestbedModule::DoUpdate(const Dia::SimTime::SimTimeContext&)
{
    TryWireWeatherDebug();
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
    // The world changed: the selector cells are per world, so resolve them over the weather the new bundle just spun up.
    if (WeatherModule* weather = mWeatherRef.Get()) { ResolveSelectors(weather->GetStage()); }
    else { mSelectors.Clear(); mSelectorsLoaded = false; }
    mBundleState = WeatherTestbedBundleState::kReady;
    mPendingLoaded = false;
    mWorldReadyMs = NowMs() - mRequestedAtMs;
    DIA_LOG_INFO(kLog, "WeatherTestbedModule: bundle '%s' ready (revision %u, %.0f ms)", mBundleStatus.bundleId.c_str(),
                 mBundleStatus.revision, mWorldReadyMs);
}

//-----------------------------------------------------------------------------
Dia::ApplicationFlow::StopResult WeatherTestbedModule::DoStop()
{
    UnwireWeatherDebug();   // adapter out of the registry and the relay slot freed BEFORE WeatherModule's DoStop
    if (mOwnedLoader != nullptr && mLoader == mOwnedLoader.get()) { mLoader = nullptr; }
    mOwnedLoader.reset();
    DIA_LOG_INFO(kLog, "WeatherTestbedModule: stopped");
    return Dia::ApplicationFlow::StopResult::kDone;
}

} // namespace CoW

namespace { using WeatherTestbedModule_ = CoW::WeatherTestbedModule; }
DIA_MODULE(WeatherTestbedModule_);
DIA_DESCRIBE(WeatherTestbedModule_::kTypeId, "WeatherTestbed stage state owner (shell).");
