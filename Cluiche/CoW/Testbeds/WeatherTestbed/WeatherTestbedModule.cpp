#include "WeatherTestbedModule.h"
#include "WeatherTestbedStormCell.h"
#include <World/Weather/WeatherModule.h>
#include <DiaApplicationFlow/Application.h>
#include <DiaApplicationFlow/RegistrationMacrosV2.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Metric/MetricRegistry.h>
#include <DiaObservation/Trace/DiaTrace.h>
#ifdef DIA_DEBUG
#include <DiaObservation/Capture/DiaCapture.h>
#include <DiaGraphics/CellField/CellFieldRegistry.h>
#include <DiaValueSchema/ValueSchemaService.h>
#endif

#include <DiaAPI/CommandRegistry/CommandRegistry.h>
#include <DiaCore/FilePath/Path.h>
#include <DiaCore/FilePath/PathStore.h>
#include <DiaCore/Json/external/json/json.h>
#include <Shared/CoWCalendar.h>
#include <chrono>
#include <filesystem>

namespace CoW {

const Dia::Core::StringCRC WeatherTestbedModule::kTypeId("WeatherTestbedModule");

namespace
{
constexpr const char* kLog = "WeatherTestbed";
constexpr const char* kWorldReadyMetric = "weather_testbed.world_ready_ms";
constexpr const char* kScenarioVocabularyAlias = "json.weather_testbed_scenario_vocabulary";
const Dia::Observation::Metric::MetricInfo kWorldReadyInfo{ "Weather testbed world ready", "Last bundle load request to Ready", "ms" };

// The real sink: every command is a sim-hosted command posted by name through DiaAPI.
class ApiCommandSink : public IWeatherTestbedCommandSink
{
public:
    bool Post(const WeatherTestbedCardCommand& command, std::string* outError) override
    {
        const Json::Value result = Dia::API::ExecuteCommandJson(Dia::Core::StringCRC(command.name.c_str()), command.args);
        if (result.isObject() && result.get("success", false).asBool()) { return true; }
        if (outError != nullptr) { *outError = result.isObject() ? result.get("error", "command failed").asString() : "command failed"; }
        return false;
    }
};
}

//-----------------------------------------------------------------------------
WeatherTestbedModule::WeatherTestbedModule(const Dia::Core::StringCRC& instanceId)
    : SimModule(instanceId)
{
    mCommands.SetViewSource([this]() { return ViewStatus(); });
#ifdef DIA_DEBUG
    // Acceptance screenshot: queue a DiaObservation frame capture; the PNG lands in <out>/captures/run/<tag>.png.
    {
        static const Dia::API::ValueParam kCaptureParams[] = { { "tag", "string", true, "Capture tag (file name without extension)" } };
        Debug::SimCommandEntry cap;
        cap.name = "cow.weathertestbed.capture";
        cap.kind = Debug::EntryKind::kCommand;
        cap.help.meta.description = "Queue a frame capture of the next presented frame under {tag} (PNG written to captures/run/<tag>.png)";
        cap.help.meta.category = WeatherTestbedCommandList::kCategory;
        cap.help.meta.owner = WeatherTestbedCommandList::kOwner;
        cap.help.meta.params = kCaptureParams;
        cap.help.meta.paramCount = 1;
        cap.help.meta.effect = Dia::API::CommandEffect::kControl;
        cap.handler = [](const Json::Value& args) -> Json::Value
        {
            Json::Value r(Json::objectValue);
            const std::string tag = args.isObject() && args["tag"].isString() ? args["tag"].asString() : std::string();
            auto* cm = Dia::Observation::SessionManager::GetActiveCaptureManager();
            if (tag.empty() || cm == nullptr)
            {
                r["success"] = false;
                r["error"] = tag.empty() ? "tag is required" : "no active capture manager";
                return r;
            }
            Dia::Observation::Capture::CaptureMetadata meta;
            meta.tag = Dia::Core::StringCRC(tag.c_str());
            meta.trigger = Dia::Observation::Capture::TriggerSource::kCode;
            strncpy_s(meta.context, sizeof(meta.context), "weathertestbed acceptance", _TRUNCATE);
            const auto status = cm->RequestCapture(meta);
            r["success"] = status == Dia::Observation::Capture::CaptureRequestStatus::kAccepted;
            r["status"] = static_cast<int>(status);
            return r;
        };
        mCommands.Add(cap);
    }
#endif
    // Day and last step duration come from the world step; there is no testbed copy of either.
    mCommands.SetClockSource([this]() {
        WeatherTestbedCommandList::ClockReading c;
        if (WorldStepModule* worldStep = mWorldStepRef.Get())
        {
            c.valid = true;
            c.day = worldStep->GetCurrentKey();
            c.hasStepMs = true;
            c.stepMs = worldStep->LastStepMs();
            c.withinBudget = c.stepMs <= 4.2;  // Plan row 24 (AC 26): step budget is 4.2 ms
        }
        return c;
    });
}

namespace
{
// Registration surface over the SimQueryHostModule, so every name is also announced to the Main-side DebugServer.
class SimQueryModuleHost : public Debug::ISimCommandHost
{
public:
    explicit SimQueryModuleHost(Cluiche::AppFlow::SimQueryHostModule& host) : mHost(host) {}
    bool RegisterQuery(const Dia::Core::StringCRC& name, const Dia::DebugServer::SimHelpInfo& help, Handler handler) override
    {
        return mHost.RegisterQuery(name.AsChar(), help, handler);
    }
    bool RegisterCommand(const Dia::Core::StringCRC& name, const Dia::DebugServer::SimHelpInfo& help, Handler handler) override
    {
        return mHost.RegisterCommand(name.AsChar(), help, handler);
    }
    bool Unregister(const Dia::Core::StringCRC& name, Debug::EntryKind) override
    {
        mHost.UnregisterQuery(name.AsChar());
        return true;
    }
private:
    Cluiche::AppFlow::SimQueryHostModule& mHost;
};

// ---- Guided scenarios: the seams the stage supplies to WeatherScenarioHost ----

// The stage's world load, as a scenario sees it.
class ModuleWorldSource : public Scenarios::IWorldSource
{
public:
    explicit ModuleWorldSource(WeatherTestbedModule& module) : mModule(module) {}
    std::string CurrentWorld() const override
    {
        return !mModule.GetRequestedBundleId().empty() ? mModule.GetRequestedBundleId() : mModule.GetBundleStatus().bundleId;
    }
    bool IsReady() const override
    {
        return mModule.GetBundleState() == WeatherTestbedBundleState::kReady
            && mModule.GetBundleStatus().bundleId == mModule.GetRequestedBundleId();
    }
    bool Request(const std::string& world, std::string& error) override
    {
        if (mModule.LoadBundle(world.c_str())) { return true; }
        error = mModule.GetLastBundleError().empty() ? std::string("the world load was refused") : mModule.GetLastBundleError();
        return false;
    }
    bool HasFailed(std::string& why) const override
    {
        if (mModule.GetBundleState() != WeatherTestbedBundleState::kFailed) { return false; }
        why = mModule.GetLastBundleError();
        return true;
    }
private:
    WeatherTestbedModule& mModule;
};

class ModuleClockControl : public Scenarios::IClockControl
{
public:
    explicit ModuleClockControl(std::function<void()> pause) : mPause(std::move(pause)) {}
    void Pause() override { if (mPause) { mPause(); } }
private:
    std::function<void()> mPause;
};

#ifdef DIA_DEBUG
// The walkthrough drives the shared view through its own layer and overlay calls. The overlay states found when the first step
// changes one are what "restore defaults" returns to, together with the stage's start layer.
class ModuleViewControl : public Scenarios::IViewControl
{
public:
    explicit ModuleViewControl(std::function<WeatherViewHost*()> host) : mHost(std::move(host)) {}
    void ShowLayer(const std::string& layerId) override
    {
        if (WeatherViewHost* host = mHost()) { if (Draoi::HexWorld::HexWorldView* v = host->View()) { v->SetLayer(layerId.c_str()); } }
    }
    void SetOverlay(const std::string& overlayId, bool on) override
    {
        WeatherViewHost* host = mHost();
        if (host == nullptr || host->View() == nullptr) { return; }
        if (!mSaved)
        {
            mSaved = true;
            mDefaults.clear();
            const Json::Value status = host->Status();
            for (const Json::Value& o : status["overlays"]) { mDefaults.emplace_back(o["id"].asString(), o["enabled"].asBool()); }
        }
        host->View()->SetOverlayEnabled(overlayId.c_str(), on);
    }
    void RestoreDefaults() override
    {
        WeatherViewHost* host = mHost();
        if (host == nullptr || host->View() == nullptr) { return; }
        for (const auto& d : mDefaults) { host->View()->SetOverlayEnabled(d.first.c_str(), d.second); }
        mDefaults.clear();
        mSaved = false;
        host->View()->SetLayer(WeatherViewHost::kStartLayer);
    }
private:
    std::function<WeatherViewHost*()> mHost;
    std::vector<std::pair<std::string, bool>> mDefaults;
    bool mSaved = false;
};
#else
// Release has no view; the walkthrough then shows its text only.
class NullViewControl : public Scenarios::IViewControl
{
public:
    void ShowLayer(const std::string&) override {}
    void SetOverlay(const std::string&, bool) override {}
    void RestoreDefaults() override {}
};
#endif
}

//-----------------------------------------------------------------------------
// Registers the cow.weathertestbed names once a sim query host exists (DoStart tries; DoUpdate retries). All-or-nothing:
// a refusal leaves none registered and logs an Error. Gives up (Warning) after kCommandWaitFrames updates with no host.
void WeatherTestbedModule::TryRegisterCommands()
{
    if (!mCommandsPending) { return; }
    static constexpr uint32_t kCommandWaitFrames = 300;
    Debug::ISimCommandHost* host = mCommandHost;
    if (host == nullptr)
    {
        if (Cluiche::AppFlow::SimQueryHostModule* queryHost = mSimQueryRef.Get())
        {
            if (!mOwnedCommandHost) { mOwnedCommandHost.reset(new SimQueryModuleHost(*queryHost)); }
            host = mOwnedCommandHost.get();
        }
    }
    if (host == nullptr)
    {
        if (++mCommandWaitFrames >= kCommandWaitFrames)
        {
            DIA_LOG_WARNING(kLog, "WeatherTestbedModule: no sim query host after %u updates - cow.weathertestbed.* not registered",
                            kCommandWaitFrames);
            mCommandsPending = false;
        }
        return;
    }
    mCommandsPending = false;
    if (!mCommands.Register(*host))
    {
        DIA_LOG_ERROR(kLog, "WeatherTestbedModule: registration of cow.weathertestbed.* was rejected, none registered");
    }
    // Scenarios start with the real sim query host only (their dispatch and export are that host's).
    if (mCommandHost == nullptr && mOwnedCommandHost)
    {
        if (Cluiche::AppFlow::SimQueryHostModule* queryHost = mSimQueryRef.Get()) { StartScenarios(*queryHost, *host); }
    }
}

//-----------------------------------------------------------------------------
// The scenario host over this stage: the world load, the game-speed pause, the shared view, and the sim-hosted dispatch.
void WeatherTestbedModule::StartScenarios(Cluiche::AppFlow::SimQueryHostModule& queryHost, Debug::ISimCommandHost& host)
{
    StopScenarios();
    mScenarioWorld.reset(new ModuleWorldSource(*this));
    mScenarioClock.reset(new ModuleClockControl([this]()
    {
        Cluiche::AppFlow::SimQueryHostModule* q = mSimQueryRef.Get();
        if (q == nullptr) { return; }
        Json::Value args(Json::objectValue);
        args["tier"] = 0;
        Json::Value reply;
        q->GetHost().Execute(Dia::Core::StringCRC(GameSpeedControllerModule::kSetSpeedCommandName), args, reply);
    }));
#ifdef DIA_DEBUG
    mScenarioView.reset(new ModuleViewControl([this]() -> WeatherViewHost* { return mViewHost.get(); }));
#else
    mScenarioView.reset(new NullViewControl());
#endif

    WeatherScenarioHost::Deps deps;
    // The scenario files are catalogued assets: the deployed folder is wherever the vocabulary's alias resolves. With no alias
    // (a bare dev run) the host's repo-relative defaults stand.
    {
        const Dia::Core::Path::Alias vocabularyAlias(kScenarioVocabularyAlias);
        if (Dia::Core::PathStore::IsPathAliasRegistered(vocabularyAlias))
        {
            deps.vocabularyPath = Dia::Core::PathStore::ResolvePathToCString(vocabularyAlias);
            deps.folderPath = std::filesystem::path(deps.vocabularyPath).parent_path().string();
        }
    }
    deps.world = mScenarioWorld.get();
    deps.clock = mScenarioClock.get();
    deps.view = mScenarioView.get();
    deps.exportHost = &queryHost.GetHost();
    deps.execute = [this](const std::string& name, const Json::Value& args, Json::Value& result)
    {
        Cluiche::AppFlow::SimQueryHostModule* q = mSimQueryRef.Get();
        if (q == nullptr) { return Dia::DebugServer::SimReplyStatus::UnknownName; }
        return q->GetHost().Execute(Dia::Core::StringCRC(name.c_str()), args, result);
    };
    deps.worldIds = [this]() { return ListBundleIds(); };
    deps.chosenCell = [this](std::string& value, std::string& error)
    {
        WeatherModule* weather = mWeatherRef.Get();
        const Draoi::HexWorld::Weather::WeatherSimulation* sim = weather != nullptr ? weather->GetStage().ReadableSim() : nullptr;
        uint32_t cell = 0;
        if (sim != nullptr && WeatherTestbed::ChooseStormCell(sim->Terrain(), cell)) { value = std::to_string(cell); return true; }
        error = "the loaded world has no open ocean cell for a storm";
        return false;
    };
    mScenarioHost.reset(new WeatherScenarioHost(deps));
    if (!mScenarioHost->Start(host))
    {
        DIA_LOG_ERROR(kLog, "WeatherTestbedModule: the scenario host did not start, cow.scenario.* not registered");
        mScenarioHost.reset();
        return;
    }
    if (!mLaunchScenario.empty()) { mScenarioHost->SetLaunchScenario(mLaunchScenario); }
    mCommands.SetScenarioSource([this]() { return mScenarioHost ? mScenarioHost->Status() : Json::Value(); });
}

//-----------------------------------------------------------------------------
void WeatherTestbedModule::StopScenarios()
{
    mCommands.SetScenarioSource(nullptr);
    if (mScenarioHost) { mScenarioHost->Stop(); }
    mScenarioHost.reset();
    mScenarioView.reset();
    mScenarioClock.reset();
    mScenarioWorld.reset();
}

//-----------------------------------------------------------------------------
WeatherTestbedStepMode WeatherTestbedModule::GetStepMode() const
{
    return (mWorldStep != nullptr && mWorldStep->IsDeferred()) ? WeatherTestbedStepMode::kDeferred : WeatherTestbedStepMode::kSync;
}

//-----------------------------------------------------------------------------
const char* WeatherTestbedModule::StepLabel() const
{
    return GetStepMode() == WeatherTestbedStepMode::kDeferred ? "advance 7 days" : "step one week";
}

//-----------------------------------------------------------------------------
bool WeatherTestbedModule::SetStepMode(WeatherTestbedStepMode mode, std::string* outReason)
{
    const bool deferred = (mode == WeatherTestbedStepMode::kDeferred);
    const char* reason = nullptr;
    if (mWorldStep == nullptr)
    {
        mStepModeError = "no world step available";
        DIA_LOG_WARNING(kLog, "WeatherTestbedModule: step mode switch refused: %s", mStepModeError.c_str());
        if (outReason != nullptr) { *outReason = mStepModeError; }
        return false;
    }
    if (!mWorldStep->SetDeferred(deferred, &reason))
    {
        mStepModeError = (reason != nullptr) ? reason : "";
        DIA_LOG_WARNING(kLog, "WeatherTestbedModule: step mode switch to %s refused: %s", deferred ? "Deferred" : "Sync",
                        mStepModeError.c_str());
        if (outReason != nullptr) { *outReason = mStepModeError; }
        return false;
    }
    mStepModeError.clear();
    DIA_LOG_INFO(kLog, "WeatherTestbedModule: step mode now %s", deferred ? "Deferred" : "Sync");
    return true;
}

//-----------------------------------------------------------------------------
bool WeatherTestbedModule::StepOneWeek(std::string* outReason)
{
    auto refuse = [&](const char* why)
    {
        DIA_LOG_WARNING(kLog, "WeatherTestbedModule: step one week refused: %s", why);
        if (outReason != nullptr) { *outReason = why; }
        return false;
    };
    if (mBundleState != WeatherTestbedBundleState::kReady) { return refuse("the world is not ready yet"); }
    if (mSink == nullptr) { return refuse("no command sink available"); }

    const WeatherTestbedStepMode mode = GetStepMode();
    const std::vector<WeatherTestbedCardCommand> commands = WeatherTestbedCardModel::StepOneWeekCommands(mode);
    for (const WeatherTestbedCardCommand& command : commands)
    {
        std::string error;
        if (!mSink->Post(command, &error))
        {
            DIA_LOG_WARNING(kLog, "WeatherTestbedModule: step one week: '%s' failed: %s", command.name.c_str(), error.c_str());
            if (outReason != nullptr) { *outReason = error; }
            return false;
        }
    }
    DIA_LOG_INFO(kLog, "WeatherTestbedModule: stepped one week (%s)", mode == WeatherTestbedStepMode::kDeferred ? "Deferred" : "Sync");
    return true;
}

//-----------------------------------------------------------------------------
Dia::ApplicationFlow::StartResult WeatherTestbedModule::DoStart()
{
    if (mSink == nullptr)
    {
        mOwnedSink.reset(new ApiCommandSink());
        mSink = mOwnedSink.get();
    }
    if (mLoader == nullptr)
    {
        // Real path: the adapter reaches the bundle module's API and session hint through the ModuleRef on each call.
        mOwnedLoader.reset(new HexWorldBundleLoaderAdapter(
            [this]() -> IHexWorldAssetBundleApi* { HexWorldAssetBundleModule* m = mBundleRef.Get(); return m != nullptr ? m->Api() : nullptr; },
            [this]() -> SessionHint* { HexWorldAssetBundleModule* m = mBundleRef.Get(); return m != nullptr ? m->Hint() : nullptr; }));
        mLoader = mOwnedLoader.get();
    }
    if (mWorldStep == nullptr)
    {
        mOwnedWorldStep.reset(new WorldStepModuleAdapter([this]() -> WorldStepModule* { return mWorldStepRef.Get(); }));
        mWorldStep = mOwnedWorldStep.get();
    }
    if (mLoader != nullptr)
    {
        const std::string initial = mLoader->ResolveInitialBundle(mConfiguredBundle);
        if (initial != mConfiguredBundle)
        {
            DIA_LOG_INFO(kLog, "WeatherTestbedModule: session hint selects bundle '%s' over '%s'", initial.c_str(),
                         mConfiguredBundle.c_str());
        }
        // A hint naming a bundle that cannot be loaded falls back to the configured one (AC 21), at request or poll time.
        mHintFallbackId = (initial != mConfiguredBundle) ? mConfiguredBundle : std::string();
        if (!LoadBundle(initial.c_str())) { FallBackFromHint(); }
    }
    else { DIA_LOG_WARNING(kLog, "WeatherTestbedModule: no bundle loader, '%s' not requested", mConfiguredBundle.c_str()); }
#ifdef DIA_DEBUG
    // The shared view registers the weather layers, wind overlay and detail rows itself (row 39): the weather module must not.
    if (WeatherModule* weather = mWeatherRef.Get()) { weather->SetViewHosted(true); }
    mViewGaveUp = false;
    mViewWaitFrames = 0;
#endif
    mCommandsPending = true;
    mCommandWaitFrames = 0;
    TryRegisterCommands();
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

void WeatherTestbedModule::ApplyLaunchScenario(const char* json, const char* source)
{
    if (json == nullptr || json[0] == 0) { return; }
    Json::Value root;
    if (!Json::Reader().parse(json, root) || !root.isObject() || !root.isMember("scenario")) { return; }
    const Json::Value& v = root["scenario"];
    if (!v.isString())
    {
        DIA_LOG_WARNING(kLog, "WeatherTestbedModule: %s scenario must be a string, ignored", source);
        return;
    }
    mLaunchScenario = v.asString();
    if (mScenarioHost) { mScenarioHost->SetLaunchScenario(mLaunchScenario); }
}

void WeatherTestbedModule::OnConfigure(const char* configJson)
{
    ApplyWorldBundle(configJson, "config");
    ApplyLaunchScenario(configJson, "config");
}
void WeatherTestbedModule::OnStageLaunch(const char* overridesJson)
{
    ApplyWorldBundle(overridesJson, "preset override");
    ApplyLaunchScenario(overridesJson, "preset override");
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
// The session-hinted initial load failed: warn and request the configured bundle instead (once).
void WeatherTestbedModule::FallBackFromHint()
{
    if (mHintFallbackId.empty()) { return; }
    const std::string fallback = std::move(mHintFallbackId);
    mHintFallbackId.clear();
    DIA_LOG_WARNING(kLog, "WeatherTestbedModule: hinted bundle '%s' could not be loaded, falling back to '%s'", mRequestedId.c_str(),
                    fallback.c_str());
    LoadBundle(fallback.c_str());
}

//-----------------------------------------------------------------------------
bool WeatherTestbedModule::LoadBundle(const char* bundleId)
{
    DIA_TRACE_ZONE("WeatherTestbedModule::LoadBundle", Dia::Observation::Trace::Category::kNone);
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
WeatherTestbedCardStats WeatherTestbedModule::BuildCardStats()
{
    WeatherTestbedHealthInput health;
    if (mWeatherHealth) { health = mWeatherHealth(); }
    else if (WeatherModule* weather = mWeatherRef.Get())
    {
        const Dia::Observation::Health::Health h = weather->GetStage().GetHealth();
        health.status = h.status;
        const char* reason = h.reason.AsChar();
        health.cause = (reason != nullptr) ? reason : "";
    }
    return WeatherTestbedCardModel::Make(mBundleStatus, GetStepMode(), health);
}

//-----------------------------------------------------------------------------
void WeatherTestbedModule::DoUpdate(const Dia::SimTime::SimTimeContext& ctx)
{
    TryWireWeatherDebug();
    TryRegisterCommands();
#ifdef DIA_DEBUG
    TryBuildView();
    if (mViewHost) { mViewHost->Update(ctx); }
#else
    (void)ctx;
#endif
    if (mScenarioHost)
    {
        const GameSpeedControllerModule* speed = mGameSpeedRef.Get();
        mScenarioHost->Update(speed != nullptr && !speed->GetController().IsPaused());
    }

    // Plan row 24 (AC 26): log weekly step ms at most once per week if we have new data
    if (mBundleState == WeatherTestbedBundleState::kReady)
    {
        if (WorldStepModule* worldStep = mWorldStepRef.Get())
        {
            uint64_t currentWeek = WeekOf(worldStep->GetCurrentKey());
            if (currentWeek != mLastLoggedWeek)
            {
                mLastLoggedWeek = currentWeek;
                double lastStepMs = worldStep->LastStepMs();
                if (lastStepMs > 0.0)
                {
                    bool withinBudget = lastStepMs <= 4.2;
                    DIA_LOG_INFO(kLog, "WeatherTestbedModule: week %llu step took %.1f ms (budget 4.2 ms, %s)",
                                 static_cast<unsigned long long>(currentWeek), lastStepMs,
                                 withinBudget ? "within budget" : "OVER budget");
                }
            }
        }
    }

    if (mBundleState != WeatherTestbedBundleState::kRequested) { return; }
    if (!mPendingLoaded)
    {
        std::string error;
        switch (mLoader->Poll(mPendingBundle, error))
        {
        case WeatherTestbedLoadPoll::kPending: return;
        case WeatherTestbedLoadPoll::kFailed: FailBundle(mRequestedId.c_str(), error); FallBackFromHint(); return;
        case WeatherTestbedLoadPoll::kLoaded: mPendingLoaded = true; break;
        }
    }
    if (!WeatherReady(mPendingBundle.revision)) { return; }
    DIA_TRACE_ZONE("WeatherTestbedModule::BundleReady", Dia::Observation::Trace::Category::kNone);
    mBundleStatus = mPendingBundle;
    mHintFallbackId.clear();
    // The world changed: the selector cells are per world, so resolve them over the weather the new bundle just spun up.
    if (WeatherModule* weather = mWeatherRef.Get())
    {
        ResolveSelectors(weather->GetStage());
        weather->SetDebugWorldName(mBundleStatus.bundleId);   // the weather card's world footer
#ifdef DIA_DEBUG
        weather->RefreshDebugStats();
#endif
    }
    else { mSelectors.Clear(); mSelectorsLoaded = false; }
    mBundleState = WeatherTestbedBundleState::kReady;
    mPendingLoaded = false;
    mWorldReadyMs = NowMs() - mRequestedAtMs;
    mLastLoggedWeek = static_cast<uint64_t>(-1);  // Reset to log the first week when Ready is reached
    if (mWorldReadyGauge == nullptr)
    {
        mWorldReadyGauge = Dia::Observation::Metric::MetricRegistry::Instance().RegisterGauge(
            Dia::Core::StringCRC(kWorldReadyMetric), kWorldReadyInfo);
    }
    if (mWorldReadyGauge != nullptr) { mWorldReadyGauge->Set(mWorldReadyMs); }
    DIA_LOG_INFO(kLog, "WeatherTestbedModule: bundle '%s' ready (revision %u, %.0f ms)", mBundleStatus.bundleId.c_str(),
                 mBundleStatus.revision, mWorldReadyMs);
}

//-----------------------------------------------------------------------------
Dia::ApplicationFlow::StopResult WeatherTestbedModule::DoStop()
{
    StopScenarios();   // first: a running scenario restores the view and unregisters while the view and command host still live
    if (mWorldReadyGauge != nullptr)
    {
        Dia::Observation::Metric::MetricRegistry::Instance().Unregister(Dia::Core::StringCRC(kWorldReadyMetric));
        mWorldReadyGauge = nullptr;
    }
    mCommands.Unregister();
    mCommandsPending = false;
    mOwnedCommandHost.reset();
#ifdef DIA_DEBUG
    TeardownView();   // the view's layers, overlay and detail rows go before the weather module stops
#endif
    UnwireWeatherDebug();   // adapter out of the registry and the relay slot freed BEFORE WeatherModule's DoStop
    if (mOwnedLoader != nullptr && mLoader == mOwnedLoader.get()) { mLoader = nullptr; }
    mOwnedLoader.reset();
    if (mOwnedWorldStep != nullptr && mWorldStep == mOwnedWorldStep.get()) { mWorldStep = nullptr; }
    mOwnedWorldStep.reset();
    if (mOwnedSink != nullptr && mSink == mOwnedSink.get()) { mSink = nullptr; }
    mOwnedSink.reset();
    // A second visit starts from a clean world state: no in-flight load blocking its request, no stale bundle or selectors.
    mBundleState = WeatherTestbedBundleState::kIdle;
    mHintFallbackId.clear();
    mBundleStatus = WeatherTestbedBundleStatus();
    mPendingBundle = WeatherTestbedBundleStatus();
    mPendingLoaded = false;
    mRequestedId.clear();
    mBundleError.clear();
    mWorldReadyMs = -1.0;
    mSelectors.Clear();
    mSelectorsLoaded = false;
    mLastLoggedWeek = static_cast<uint64_t>(-1);
    DIA_LOG_INFO(kLog, "WeatherTestbedModule: stopped");
    return Dia::ApplicationFlow::StopResult::kDone;
}

//-----------------------------------------------------------------------------
void WeatherTestbedModule::OnConnectStreams(Dia::ApplicationFlow::Application& app)
{
    (void)app;
#ifdef DIA_DEBUG
    mCellFieldStream.Connect(app);
    mSchemaStream.Connect(app);
    mLayerRegistryStream.Connect(app);
#endif
}

//-----------------------------------------------------------------------------
Json::Value WeatherTestbedModule::ViewStatus() const
{
#ifdef DIA_DEBUG
    if (mViewHost) { return mViewHost->Status(); }
#endif
    Json::Value r(Json::objectValue);
    r["built"] = false;
    return r;
}

#ifdef DIA_DEBUG
//-----------------------------------------------------------------------------
// Builds the shared view once its services exist: the layer registry and cell field registry stream a few frames after
// start, and Camera2D / the weather and world gen modules must resolve. Gives up (one Warning) after kViewWaitFrames.
void WeatherTestbedModule::TryBuildView()
{
    constexpr uint32_t kViewWaitFrames = 900;
    if (mViewHost || mViewGaveUp) { return; }
    WeatherModule* weather = mWeatherRef.Get();
    WorldGenerationModule* wg = mWorldGenRef.Get();
    Cluiche::AppFlow::VisualDebuggerModule* vd = mVisualDebuggerRef.Get();
    Dia::CellLayers::CellLayerRegistry* registry = Dia::CellLayers::FindCellLayerRegistry(mLayerRegistryStream);
    const bool ready = weather != nullptr && wg != nullptr && vd != nullptr && registry != nullptr &&
                       mCellFieldStream.IsAvailable() && mCameraRef.Get() != nullptr;
    if (!ready)
    {
        if (++mViewWaitFrames >= kViewWaitFrames)
        {
            DIA_LOG_WARNING(kLog, "WeatherTestbedModule: weather view unavailable after %u updates (CellLayerRegistry / CellFieldRegistry / Camera2D / VisualDebugger) - giving up", kViewWaitFrames);
            mViewGaveUp = true;
        }
        return;
    }

    WeatherViewHost::Deps deps;
    deps.registry   = registry;
    deps.cellField  = &mCellFieldStream.Get();
    deps.schema     = mSchemaStream.IsAvailable() ? &mSchemaStream.Get() : nullptr;
    deps.sharedGrid = &wg->HexGridOwner();   // one grid for every registrant of this world
    deps.camera     = mCameraRef.Get();
    deps.input      = mInputRef.Get();
    if (Cluiche::AppFlow::SimQueryHostModule* host = mSimQueryRef.Get())
    {
        mViewRegistrar = std::make_unique<WorldGenMirrorRegistrar>(*host);
        deps.registrar = mViewRegistrar.get();
    }
    if (deps.schema == nullptr) { DIA_LOG_WARNING(kLog, "WeatherTestbedModule: no ValueSchemaService - weather layers show without schema data"); }

    mViewHost = std::make_unique<WeatherViewHost>(*weather, wg->GetSession(), deps);
    if (!mViewHost->Build())
    {
        DIA_LOG_ERROR(kLog, "WeatherTestbedModule: the weather view could not be built");
        mViewHost.reset();
        mViewRegistrar.reset();
        mViewGaveUp = true;
        return;
    }
    vd->GetLayerManager().Register(&mViewHost->DebugLayer(), 10, Dia::Core::StringCRC("WeatherTestbed"));
    mViewLayerRegistered = true;
    // The viewer domain is relayed to Main and registered like any other card (the HexWorld Viewer panel reads it).
    if (Dia::CellLayers::CellLayerViewerDomain* viewer = mViewHost->Viewer())
    {
        if (Cluiche::AppFlow::DomainStateRelayModule* relay = mRelayRef.Get())
        {
            if (Dia::VisualDebugger::IDebugDomain* adapter = relay->Attach(*viewer))
            {
                vd->RegisterDomain(*adapter);
                mViewerAdapter = adapter;
            }
            else { DIA_LOG_WARNING(kLog, "WeatherTestbedModule: DomainStateRelay has no free slot - the viewer panel has no source domain"); }
        }
    }
    DIA_LOG_INFO(kLog, "WeatherTestbedModule: weather view hosted");
}

//-----------------------------------------------------------------------------
void WeatherTestbedModule::TeardownView()
{
    Cluiche::AppFlow::VisualDebuggerModule* vd = mVisualDebuggerRef.Get();
    if (mViewerAdapter != nullptr)
    {
        if (vd != nullptr) { vd->UnregisterDomain(*mViewerAdapter); }
        if (Cluiche::AppFlow::DomainStateRelayModule* relay = mRelayRef.Get())
        {
            if (mViewHost && mViewHost->Viewer() != nullptr) { relay->Detach(*mViewHost->Viewer()); }
        }
        mViewerAdapter = nullptr;
    }
    if (mViewLayerRegistered)
    {
        if (vd != nullptr && mViewHost) { vd->GetLayerManager().Unregister(mViewHost->DebugLayer().GetLayerName()); }
        mViewLayerRegistered = false;
    }
    if (mViewHost) { mViewHost->Teardown(); }
    mViewHost.reset();
    mViewRegistrar.reset();
    mViewGaveUp = false;
    mViewWaitFrames = 0;
}
#endif

} // namespace CoW

namespace { using WeatherTestbedModule_ = CoW::WeatherTestbedModule; }
DIA_MODULE(WeatherTestbedModule_);
DIA_DESCRIBE(WeatherTestbedModule_::kTypeId, "WeatherTestbed stage state owner (shell).");
