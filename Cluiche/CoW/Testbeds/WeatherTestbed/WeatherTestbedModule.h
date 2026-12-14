#pragma once
// WeatherTestbedModule: the WeatherTestbed stage's own state owner. Shell only for now (Feature 1, plan task 2): it
// registers with the application and logs its lifecycle. World load, step mode and the checks attach here in later tasks.
// Spec: docs/specs/applications/cow/systems/weathertestbed/stage-and-world.md (WeatherTestbedModule).
#include <DiaApplicationFlow/SimModule.h>
#include <DiaApplicationFlow/PUAffinity.h>
#include <World/Weather/WeatherModule.h>
#include <World/AssetBundle/HexWorldAssetBundleModule.h>
#include <Testbeds/WeatherTestbed/HexWorldBundleLoaderAdapter.h>
#include <Testbeds/WeatherTestbed/WeatherTestbedDebugWiring.h>
#include <World/WorldStep/WorldStepModule.h>
#include <Modules/CellHistoryModule.h>
#ifdef DIA_DEBUG
#include <Modules/DomainStateRelayModule.h>
#include <Modules/VisualDebuggerModule.h>
#include <Modules/Camera2DModule.h>
#include <Modules/InputStreamModule.h>
#include <Modules/CellLayersModule.h>
#include <World/WorldGen/WorldGenerationModule.h>
#include <World/WorldGen/WorldGenMirrorRegistrar.h>
#include <Testbeds/WeatherTestbed/WeatherViewHost.h>
#include <DiaStreams/ServiceStreamReader.h>
#endif
#include <DiaApplicationFlow/ModuleRefV2.h>
#include <DiaCore/CRC/StringCRC.h>
#include <Testbeds/WeatherTestbed/IWeatherTestbedBundleLoader.h>
#include <Testbeds/WeatherTestbed/IWeatherTestbedWorldStep.h>
#include <Testbeds/WeatherTestbed/IWeatherTestbedCommandSink.h>
#include <Testbeds/WeatherTestbed/WeatherTestbedCardModel.h>   // WeatherTestbedStepMode
#include <Testbeds/WeatherTestbed/WorldStepModuleAdapter.h>
#include <Testbeds/WeatherTestbed/WeatherTestbedBundleStatus.h>
#include <Testbeds/WeatherTestbed/WeatherTestbedSelectors.h>
#include <Testbeds/WeatherTestbed/WeatherTestbedCommandList.h>
#include <Testbeds/WeatherTestbed/WeatherScenarioHost.h>
#include <Game/GameSpeed/GameSpeedControllerModule.h>
#include <Modules/SimQueryHostModule.h>
#include <DiaObservation/Metric/Gauge.h>

#include <functional>
#include <memory>
#include <string>

namespace Dia { namespace Graphics { class CellFieldRegistry; } }
namespace Dia { namespace ValueSchema { class ValueSchemaService; } }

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
    // The ids the loader can load (empty when there is no loader or it cannot list them).
    std::vector<std::string> ListBundleIds() { return mLoader != nullptr ? mLoader->ListBundleIds() : std::vector<std::string>(); }

    // ---- Commands (plan row 16, ACs 9 and 22). SimPU only. ----
    // `cow.weathertestbed.*` registered through one all-or-nothing list in DoStart (retried each update until a sim query
    // host exists), unregistered in DoStop. A later feature adds its entries with Commands().Add() before DoStart.
    WeatherTestbedCommandList& Commands() { return mCommands; }
    // Borrowed. With none set, DoStart uses the SimQueryHostModule (through a ModuleRef); tests set a fake.
    void SetCommandHost(Debug::ISimCommandHost* host) { mCommandHost = host; }

    // ---- Step mode (plan row 10, ACs 12, 14, 16). SimPU only. ----
    // Mirrors the world step; Sync is the default. SetStepMode calls only IWeatherTestbedWorldStep::SetDeferred. On refusal
    // it returns false, leaves the mode unchanged and gives the world step's reason text verbatim (also GetLastStepModeError).
    WeatherTestbedStepMode GetStepMode() const;
    bool SetStepMode(WeatherTestbedStepMode mode, std::string* outReason = nullptr);
    const std::string& GetLastStepModeError() const { return mStepModeError; }
    // The step button's label for the current mode.
    const char* StepLabel() const;
    // Borrowed. With none set, DoStart wires the real WorldStepModuleAdapter over mWorldStepRef; tests set a fake.
    void SetWorldStep(IWeatherTestbedWorldStep* worldStep) { mWorldStep = worldStep; }

    // ---- Step one week (plan row 11, ACs 12, 13). SimPU only. ----
    // Refused (false, nothing posted, reason in `outReason`) until the bundle is Ready (the weather-ready check is part of
    // Ready), or with no command sink. Otherwise posts WeatherTestbedCardModel::StepOneWeekCommands for the current mode
    // through the sink: Sync = world step kick then cow.gamespeed.set_speed {tier:0}; Deferred = cow.gamespeed.step {days:7}. Speed and pause go only
    // through the cow.gamespeed.* commands. A sink failure stops the hand-off and returns its error. Changes no other state.
    bool StepOneWeek(std::string* outReason = nullptr);
    // Borrowed. With none set, DoStart wires the real sink (sim-hosted command registry); tests set a fake.
    void SetCommandSink(IWeatherTestbedCommandSink* sink) { mSink = sink; }
    // The sink in use (null before DoStart wires the real one). The card section posts its control commands through it (row 18).
    IWeatherTestbedCommandSink* CommandSink() const { return mSink; }

    // ---- Launch (plan row 34, ACs 2 and 21). ----
    // `world_bundle` comes from the module config (stage default) and is overridden by a launch preset's module override.
    // "@default" and anything unusable resolve to the game default (kDefaultBundleId). DoStart requests it through the
    // loader seam; with no loader the request is skipped (logged).
    static constexpr const char* kDefaultBundleId = "coast_range";
    const std::string& GetConfiguredBundleId() const { return mConfiguredBundle; }
    const std::string& GetLaunchScenarioId() const { return mLaunchScenario; }
    // The id of the last accepted load request (empty before the first).
    const std::string& GetRequestedBundleId() const { return mRequestedId; }

    // Seams. The loader is borrowed. With none set, DoStart wires the real HexWorldBundleLoaderAdapter over the
    // HexWorldAssetBundleModule (plan row 32); tests set a fake. With no probe the weather is
    // resolved through ModuleRef<WeatherModule>; a missing WeatherModule counts as not ready.
    void SetBundleLoader(IWeatherTestbedBundleLoader* loader) { mLoader = loader; }
    void SetWeatherReadyProbe(std::function<bool(uint32_t)> probe) { mWeatherReady = std::move(probe); }
    void SetClockMs(std::function<double()> clock) { mClockMs = std::move(clock); }
    // Where wind set_region gets its CellSelectorSet (the resolved selector set of the loaded world; null = none). Set before start.
    void SetSelectorSource(std::function<const Draoi::HexWorld::CellSelectorSet*()> source) { mSelectorSource = std::move(source); }

    // ---- Selector source (plan row 14b). SimPU only. ----
    // The stage's named selectors (selectors.json), resolved over `stage`'s committed sim. DoUpdate runs this when a bundle
    // becomes Ready; wind set_region uses the result unless SetSelectorSource overrides it. False (and no set) on any failure.
    bool ResolveSelectors(const Weather::WeatherStage& stage);
    // Where the selector block is read from (default WeatherTestbedSelectors::kDefaultPath). Set before the first bundle Ready.
    void SetSelectorsPath(std::string path) { mSelectorsPath = std::move(path); }
    const Draoi::HexWorld::CellSelectorSet* WorldSelectors() const { return mSelectors.Set(); }

    // ---- Card stats and health (plan row 17). SimPU only. ----
    // The stats the card shows, copied from module state. The weather module's health is passed through verbatim (a Failing
    // one is never masked); this module has no health of its own. SetWeatherHealthSource is the test seam; with none set the
    // WeatherModule's stage health is read through the ModuleRef (no module = OK).
    WeatherTestbedCardStats BuildCardStats();
    void SetWeatherHealthSource(std::function<WeatherTestbedHealthInput()> source) { mWeatherHealth = std::move(source); }

    // ---- Debug hand-offs (plan row 14a). SimPU only. ----
    // Wires `weather`'s debug card (through the relay and registry in `hosts`), history events, precipitation history,
    // wind selector resolver and day provider. Repeatable: each piece wires once, when its host exists. True when nothing is
    // left to wire. DoUpdate drives this with the real collaborators; tests pass fakes.
    bool WireWeatherDebug(WeatherModule& weather, const WeatherTestbedDebugWiring::Hosts& hosts);
    // Reverses it: unregister the adapter, detach the relay slot, then clear every seam. Runs in DoStop BEFORE the weather
    // module stops (the testbed depends on it, so it stops first). Idempotent.
    void UnwireWeatherDebug();
    const WeatherTestbedDebugWiring& DebugWiring() const { return mDebugWiring; }

    // ---- Shared world view (plan row 39, roadmap W2). SimPU only. DIA_DEBUG builds only; Release has no view. ----
    // DoUpdate builds the shared HexWorldView over the weather once its services exist (the layer registry, the cell field
    // registry, Camera2D) and drives it each frame; DoStop tears it down BEFORE the weather module stops. The view status
    // is also in the `cow.weathertestbed.status` reply under "view".
    Json::Value ViewStatus() const;

    // ---- Guided scenarios (scenarios-and-walkthrough plan rows 16, 18, 19). SimPU only. ----
    // The scenario host starts with the real sim query host (the production path; a test that injects its own command host
    // does not get one): it validates against that host's real export, registers cow.scenario.*, and runs setup lines through
    // SimQueryHost::Execute. The status reply carries its status under "scenarios" (absent until it starts).
    WeatherScenarioHost* ScenarioHost() { return mScenarioHost.get(); }

protected:
    void OnConfigure(const char* configJson) override;
    void OnStageLaunch(const char* overridesJson) override;
    Dia::ApplicationFlow::StartResult DoStart() override;
    void DoUpdate(const Dia::SimTime::SimTimeContext& ctx) override;
    Dia::ApplicationFlow::StopResult DoStop() override;
    void OnConnectStreams(Dia::ApplicationFlow::Application& app) override;

private:
    bool WeatherReady(uint32_t revision);
    double NowMs() const;
    void ApplyWorldBundle(const char* json, const char* source);
    // `scenario` (config or launch-preset override): the scenario id the stage runs once its library has loaded.
    void ApplyLaunchScenario(const char* json, const char* source);
    void FailBundle(const char* bundleId, const std::string& why);
    void FallBackFromHint();
    void TryWireWeatherDebug();
    void TryRegisterCommands();
    void StartScenarios(Cluiche::AppFlow::SimQueryHostModule& queryHost, Debug::ISimCommandHost& host);
    void StopScenarios();
#ifdef DIA_DEBUG
    void TryBuildView();
    void TeardownView();
#endif

    IWeatherTestbedBundleLoader* mLoader = nullptr;
    IWeatherTestbedWorldStep* mWorldStep = nullptr;
    IWeatherTestbedCommandSink* mSink = nullptr;
    std::unique_ptr<IWeatherTestbedCommandSink> mOwnedSink;
    std::unique_ptr<WorldStepModuleAdapter> mOwnedWorldStep;
    std::string mStepModeError;
    std::function<bool(uint32_t)> mWeatherReady;
    std::function<double()> mClockMs;
    Dia::ApplicationFlow::ModuleRef<WeatherModule> mWeatherRef{this};
    Dia::ApplicationFlow::ModuleRef<HexWorldAssetBundleModule> mBundleRef{this};
    Dia::ApplicationFlow::ModuleRef<WorldStepModule> mWorldStepRef{this};
    Dia::ApplicationFlow::ModuleRef<Dia::CellHistory::CellHistoryModule> mHistoryRef{this};
#ifdef DIA_DEBUG
    Dia::ApplicationFlow::ModuleRef<Cluiche::AppFlow::DomainStateRelayModule> mRelayRef{this};
    Dia::ApplicationFlow::ModuleRef<Cluiche::AppFlow::VisualDebuggerModule> mVisualDebuggerRef{this};
    // The shared world view (row 39).
    Dia::ApplicationFlow::ModuleRef<Cluiche::AppFlow::Camera2DModule> mCameraRef{this};
    Dia::ApplicationFlow::ModuleRef<Cluiche::AppFlow::InputStreamModule> mInputRef{this};
    Dia::ApplicationFlow::ModuleRef<WorldGenerationModule> mWorldGenRef{this};
    Dia::ApplicationFlow::ServiceStreamReader<Dia::Graphics::CellFieldRegistry> mCellFieldStream{this, "KernelCellFieldRegistry"};
    Dia::ApplicationFlow::ServiceStreamReader<Dia::ValueSchema::ValueSchemaService> mSchemaStream{this, "ValueSchemaService"};
    Dia::ApplicationFlow::ServiceStreamReader<Dia::CellLayers::CellLayerRegistry> mLayerRegistryStream{this, Dia::CellLayers::CellLayersModule::kServiceStreamId};
    std::unique_ptr<WorldGenMirrorRegistrar> mViewRegistrar;   // outlives mViewHost: Teardown unregisters the cells.* commands through it
    std::unique_ptr<WeatherViewHost> mViewHost;
    bool mViewLayerRegistered = false;
    bool mViewGaveUp = false;
    uint32_t mViewWaitFrames = 0;
    Dia::VisualDebugger::IDebugDomain* mViewerAdapter = nullptr;   // relay adapter of the viewer domain
#endif
    std::function<const Draoi::HexWorld::CellSelectorSet*()> mSelectorSource;
    WeatherTestbedDebugWiring mDebugWiring;
    WeatherTestbedSelectors mSelectors;
    std::string mSelectorsPath = WeatherTestbedSelectors::kDefaultPath;
    bool mSelectorsLoaded = false;   // the block was read (once); a failed read is not retried every bundle
    bool mDebugWired = false;          // Wire reported nothing left to do
    uint32_t mDebugWaitFrames = 0;     // updates spent waiting for the recorder
    bool mDebugMissingWarned = false;
    Debug::ISimCommandHost* mCommandHost = nullptr;
    std::unique_ptr<Debug::ISimCommandHost> mOwnedCommandHost;   // the real adapter over SimQueryHostModule
    Dia::ApplicationFlow::ModuleRef<Cluiche::AppFlow::SimQueryHostModule> mSimQueryRef{this};
    WeatherTestbedCommandList mCommands{*this};
    bool mCommandsPending = false;
    uint32_t mCommandWaitFrames = 0;
    std::unique_ptr<HexWorldBundleLoaderAdapter> mOwnedLoader;   // the real adapter, created in DoStart when none was set

    WeatherTestbedBundleState mBundleState = WeatherTestbedBundleState::kIdle;
    WeatherTestbedBundleStatus mBundleStatus;     // last Ready bundle
    WeatherTestbedBundleStatus mPendingBundle;    // loaded, waiting for the weather
    bool mPendingLoaded = false;
    std::string mConfiguredBundle = kDefaultBundleId;
    std::string mLaunchScenario;   // the `scenario=<id>` launch parameter; empty = none
    std::string mRequestedId;
    std::string mHintFallbackId;   // set while a session-hinted initial load is pending: the configured bundle to fall back to
    double mRequestedAtMs = 0.0;
    double mWorldReadyMs = -1.0;
    std::string mBundleError;
    std::function<WeatherTestbedHealthInput()> mWeatherHealth;
    Dia::Observation::Metric::Gauge* mWorldReadyGauge = nullptr;
    uint64_t mLastLoggedWeek = static_cast<uint64_t>(-1);  // Plan row 24 (AC 26): track week for logging step ms

    // Guided scenarios. Declared last: the host is destroyed first, so it unregisters while the command host above still lives.
    Dia::ApplicationFlow::ModuleRef<GameSpeedControllerModule> mGameSpeedRef{this};
    std::unique_ptr<Scenarios::IWorldSource> mScenarioWorld;
    std::unique_ptr<Scenarios::IClockControl> mScenarioClock;
    std::unique_ptr<Scenarios::IViewControl> mScenarioView;
    std::unique_ptr<WeatherScenarioHost> mScenarioHost;
};

} // namespace CoW
