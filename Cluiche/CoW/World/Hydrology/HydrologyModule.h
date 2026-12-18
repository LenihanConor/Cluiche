#pragma once
// A5 HydrologyModule: the SimModule that hosts the hydrology stage and registers it with WorldStepModule (stage id `hydro`).
// Mirrors WeatherModule. Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-module.md (Lifecycle, Wiring).
// Wiring only: world ingest, spin-up, config parsing and the pack participant arrive in later plan rows.
#include <World/WorldGen/WorldGenerationModule.h>   // first: RandomStream.h must precede windows.h (min/max macros)
#include <DiaApplicationFlow/SimModule.h>
#include <DiaApplicationFlow/PUAffinity.h>
#include <DiaApplicationFlow/ModuleRefV2.h>
#include <DiaApplicationFlow/Application.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/FilePath/FileWatcher.h>
#include <DiaMessageBus/Bus.h>
#include <DraoiHexWorld/WorldCellFields.h>
#include <DraoiHexWorldHydrology/HydrologyFieldContribution.h>
#include <DiaMessageBus/BusSubscriptionHandle.h>
#include <Modules/MessageBusHostModule.h>
#include <Modules/DeferredStepModule.h>
#include <Modules/SimQueryHostModule.h>
#include <Shared/Debug/SimCommandSet.h>
#include <World/Hydrology/Debug/HydroEventConfig.h>
#include <World/Hydrology/Debug/HydrologyCommandSink.h>
#include <World/Hydrology/Debug/HydrologyCommands.h>
#include <World/Hydrology/Debug/HydrologyDebugStats.h>
#include <World/Hydrology/Debug/HydrologyHistoryEvents.h>
#include <World/Hydrology/Debug/HydrologyMetrics.h>
#include <World/Hydrology/Debug/HydrologyObservation.h>
#include <World/Hydrology/HydrologyInputsProvider.h>
#include <World/Hydrology/HydrologyMessages.h>
#include <World/Hydrology/HydrologyStage.h>
#include <World/Hydrology/HydrologyPackParticipant.h>
#include <World/Hydrology/HydrologySaveParticipant.h>
#include <DiaStreams/ServiceStreamReader.h>
#include <DiaValueSchema/ValueSchemaRegistry.h>
#include <DiaValueSchema/ValueSchemaService.h>
#include <Game/Plumbing/SaveLoadModule.h>
#include <World/AssetBundle/IWorldAssetParticipantProvider.h>
#include <World/Weather/WeatherModule.h>
#include <World/WorldStep/WorldStepModule.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace CoW {

class HydrologyModule : public Dia::ApplicationFlow::SimModule, public IWorldAssetParticipantProvider
{
public:
    static const Dia::Core::StringCRC kTypeId;
    static constexpr Dia::ApplicationFlow::PUAffinity kAllowedPUs = Dia::ApplicationFlow::PUAffinity::kSim;
    static constexpr const char* kDescription = "A5 hydrology: the world-step hydrology stage host";

    explicit HydrologyModule(const Dia::Core::StringCRC& instanceId);
    ~HydrologyModule() override;

    // IWorldAssetParticipantProvider: kind "hydro" -> the HydrologyPackParticipant owned here (returned by reference);
    // any other kind is null.
    Draoi::HexWorld::AssetBundle::IWorldAssetParticipant* GetParticipant(Dia::Core::StringCRC kind) override;

    // True when the stage is ready for world `revision` (spun up and targeting it). SimPU only.
    bool IsReady(uint32_t revision) const { return mStage.IsReadyForRevision(revision); }
    // Snapshot of the committed sim (SimPU, valid until the next Commit): GetCellCount() is 0 before the first world is ready.
    Draoi::HexWorld::Hydrology::HydrologySnapshot GetSnapshot() const { return mStage.GetSnapshot(); }
    Hydrology::HydrologyStage& GetStage() { return mStage; }
    const Hydrology::HydrologyStage& GetStage() const { return mStage; }

    // The WorldCellFields slot 'hydro' (committed hydro.* fields by cell index; empty before the first world is ready and after
    // DoStop; cleared and re-registered on every WorldGenerationComplete). A read between Capture and Commit returns the
    // previous committed value. SimPU only. Reads assert in Debug while world generation is rebuilding the world.
    Draoi::HexWorld::WorldCellFields& GetCellFields() { return mCellFields; }

    // Sink providers (forwarded to the stage; the module remembers the ids so DoStop can drop them: nothing survives a visit).
    bool RegisterSinkProvider(Dia::Core::StringCRC id, Hydrology::IWaterSinkProvider* provider);
    bool UnregisterSinkProvider(Dia::Core::StringCRC id);

    // Water input. An explicit view (borrowed) wins over the real Weather view DoStart wires; a null clears it. The fixed
    // driver is copied (the stage borrows the module's copy). Neither survives DoStop.
    void SetWeatherView(const Hydrology::IWeatherWorkingView* view);
    void SetFixedInput(const Draoi::HexWorld::Hydrology::FixedWaterInput& driver);
    void ClearFixedInput();
    // The view the stage currently reads (explicit or the Weather adapter); null when none.
    const Hydrology::IWeatherWorkingView* GetWeatherView() const { return mViewWired; }
    // True while a WeatherModule is wired (provider set on its stage, real view in use unless an explicit one was given).
    bool WeatherCoupled() const { return mWeatherCoupled; }

    // Parameters: the sidecar is read through this source (borrowed; null = production file source over the catalogue alias
    // json.hydro_params_schema). Packs apply after each load and reload. The biome registry the sidecar loads against
    // (borrowed; production takes it from WorldGenerationModule once the biomes are loaded).
    void SetSidecarSource(Hydrology::IHydrologySidecarSource* source) { mSidecarSource = source; }
    void SetActivePacks(const std::vector<Json::Value>& packs) { mPacks = packs; }
    void SetBiomeRegistry(const Draoi::HexWorld::BiomeRegistry* registry) { mRegistry = registry; }

    // Config result (OnConfigure). A config error (key named) stops the module from starting: DoStart returns kFailed.
    bool ConfigOk() const { return mConfigOk; }
    const std::string& ConfigErrorKey() const { return mConfigErrorKey; }
    const std::string& ConfigErrorReason() const { return mConfigErrorReason; }
    uint32_t ConfiguredSpinUpWeeks() const { return mSpinUpWeeks; }
    float ConfiguredStartColdness() const { return mStartColdness; }
    bool HasConfiguredFixedInput() const { return mConfigFixed.present; }
    const std::string& ConfiguredSidecarRef() const { return mSidecarRef; }
    size_t ConfiguredPackCount() const { return mConfigPacks.size(); }
    // Dev reload (Task 23): files under watch (the sidecar plus each file pack); 0 when no watcher runs (shipping config, or
    // test-hosts without `dev_reload`).
    size_t DataWatchCount() const { return mWatcher.GetWatchCount(); }

    // The cow.hydro save participant (registered with SaveLoadModule in DoStart when one exists).
    Hydrology::HydrologySaveParticipant& GetSaveParticipant() { return mSaveParticipant; }

    // Hydrology debug (task 27). The history events (a host sets their event sink and region ids), the six cow.hydro.* commands,
    // and the event config parsed from the `hydro_events` block (defaults when absent).
    Hydrology::HydrologyHistoryEvents& GetHistoryEvents() { return mHistoryEvents; }
    Hydrology::HydrologyCommands& GetCommands() { return mCommands; }
    const Hydrology::HydroEventConfig& EventConfig() const { return mEventConfig; }
    bool CommandsRegistered() const { return mCommands.IsRegistered(); }

    // Debug card stats (task 28). The module builds a HydrologyDebugStats VALUE COPY on SimPU and hands it to this sink once per
    // applied commit, whenever the command registration changes, on world announce and at stop. No sink = nothing is built.
    // The DIA_DEBUG domain (task 29) subscribes here; this module has no dependency on it.
    typedef std::function<void(const Hydrology::HydrologyDebugStats&)> StatsSink;
    void SetStatsSink(StatsSink sink) { mStatsSink = std::move(sink); }
    // Builds the stats now and hands them to the sink (if any). SimPU only.
    void PublishDebugStats();

    // TEST HOOK: the sim the hydro.* readers currently point at (null = reads give 0).
    const Draoi::HexWorld::Hydrology::HydrologySimulation* FieldSourceSimulationForTest() const { return mFieldSource.Simulation(); }

    // Test seam: injects collaborators so the module runs without a ProcessingUnit (no ModuleRef resolution).
    struct TestHosts
    {
        WorldStepModule* worldStep = nullptr;
        Dia::MessageBus::Bus* bus = nullptr;                          // null: no subscriptions
        Hydrology::IHydrologyWorldSource* worldSource = nullptr;      // hand-built terrain instead of WorldGenerationModule
        WorldStep::IGenerationHold* generationHold = nullptr;
        WeatherModule* weather = nullptr;                             // null: no Weather coupling
        Hydrology::ILauncherSource* launcherSource = nullptr;         // null: the spin-up keeps its configured launch mode
        SaveLoadModule* saveLoad = nullptr;                           // null: the participant is not registered
        const Dia::ValueSchema::ValueSchemaRegistry* schema = nullptr;   // null: no save schema is configured from hosts
        Debug::ISimCommandHost* commandHost = nullptr;                   // null: the cow.hydro commands are not registered
    };
    void UseTestHosts(const TestHosts& hosts) { mTestHosts = hosts; mUseTestHosts = true; }

protected:
    Dia::ApplicationFlow::StartResult DoStart() override;
    void OnConfigure(const char* configJson) override;
    void OnConnectStreams(Dia::ApplicationFlow::Application& app) override { mSchemaReader.Connect(app); }
    void DoUpdate(const Dia::SimTime::SimTimeContext& ctx) override;
    Dia::ApplicationFlow::StopResult DoStop() override;

private:
    class WorldGenHold;           // IGenerationHold over WorldGenerationModule
    class WorldGenSource;         // IHydrologyWorldSource over WorldGenerationModule (BuildHydrologyTerrain; never keeps the world pointer)
    class WeatherViewAdapter;     // IWeatherWorkingView over WeatherModule's working sim
    class ConfigDriverSource;     // IHydrologyWorldSource decorator: builds the config fixed driver once the cell count is known
    class LauncherAdapter;        // ILauncherSource over DeferredStepModule::GetLauncher
    class PackRefreshSource;      // sidecar source decorator: re-reads changed pack files inside the reload's own read (at Capture)

    Dia::Core::StringCRC StageId() const;
    void OnWorldComplete(const WorldGenerationComplete& msg);
    void OnWorldFailed();
    void TryLoadParameters();     // once per start, as soon as a registry and a sidecar source exist
    // Programmatic packs, then the config packs (inline objects, or an alias/path to a JSON object file). false + error when a file pack is unreadable.
    bool BuildActivePacks(std::vector<Json::Value>& out, std::string& error) const;
    void RefreshPacksIfDirty();   // called from PackRefreshSource::Read: a bad pack file keeps the previous packs and logs one Error
    void StartDataWatch();        // dev-only FileWatcher over the sidecar and the file packs; a change queues one reload
    void RegisterSaveParticipant(SaveLoadModule* saveLoad);
    void UnregisterSaveParticipant();
    void TryConfigureSaveSchema();   // once per start, as soon as a schema source is available
    void WireWeather(WeatherModule* weather);
    void UnwireWeather();
    void RebuildCellFields();     // clear + re-register hydro.* (a world was announced)
    void RefreshFieldSource();    // points the field source at the stage's committed sim (null before one is ready)
    void ApplyEventConfig();      // the parsed hydro_events block -> history events, commands, balance tolerance
    void OnStageCommit(const Draoi::HexWorld::Hydrology::HydrologySimulation& sim, uint64_t week);   // the one commit observer
    void PublishDebugStatsFor(const Draoi::HexWorld::Hydrology::HydrologySimulation* sim, uint64_t week);
    void TryRegisterCommands();   // soft: needs a command host; a refusal leaves none registered and the stage Degraded
    WeatherModule* ResolveWeather();

    Hydrology::HydrologyStage mStage;
    // Debug and observation (after mStage: all borrow it). One commit observer fans out to history events, observation
    // (health and Warnings) and metrics, once per applied step.
    Hydrology::HydroEventConfig mEventConfig;
    Hydrology::HydrologyMetrics mMetrics;
    Hydrology::HydrologyHistoryEvents mHistoryEvents;
    Hydrology::HydrologyObservation mObservation{ mStage };
    Hydrology::QueuedSink mQueuedSink{ mStage };
    Hydrology::HydrologyCommands mCommands{ mStage, mQueuedSink };
    std::unique_ptr<Debug::ISimCommandHost> mCommandHostAdapter;
    bool mCommandsPending = false;
    StatsSink mStatsSink;
    HydrologyPackParticipant mPackParticipant{*this};   // asset-bundle "hydro" kind; reaches the stage only when called
    Hydrology::HydrologySaveParticipant mSaveParticipant{ mStage };   // after mStage: borrows it
    SaveLoadModule* mSaveLoad = nullptr;   // borrowed; set while the participant is registered
    bool mSchemaAttempted = false;
    Hydrology::HydrologyInputsProvider mProvider{ mStage };   // after mStage: borrows it
    Dia::MessageBus::BusSubscriptionHandle mSubscriptions[2];
    WorldGenerationModule* mWorldGen = nullptr;               // borrowed; null in test-hosts mode
    std::unique_ptr<WorldGenHold> mHold;
    std::unique_ptr<WorldGenSource> mSource;
    std::unique_ptr<WeatherViewAdapter> mViewAdapter;
    std::unique_ptr<LauncherAdapter> mLauncherAdapter;

    Hydrology::IHydrologySidecarSource* mSidecarSource = nullptr;   // borrowed (injected) or points at mOwnedSource
    std::unique_ptr<Hydrology::IHydrologySidecarSource> mOwnedSource;
    std::vector<Json::Value> mPacks;
    const Draoi::HexWorld::BiomeRegistry* mRegistry = nullptr;
    bool mParamsAttempted = false;

    // Data I/O (Task 23). Dev builds (not COW_SHIPPING_BUILD) outside test-hosts, or config `dev_reload`: watch the sidecar and the
    // file packs. Callbacks only set flags; DoUpdate queues ONE reload per update, and nothing is read until the next Capture.
    std::unique_ptr<PackRefreshSource> mReloadSource;
    Dia::Core::FileWatcher mWatcher;
    bool mDevReload = false;
    bool mDevReloadGiven = false;
    bool mSidecarGiven = false;       // config `parameters` present
    bool mReloadWanted = false;       // a watched file changed since the last update
    bool mPackFilesDirty = false;     // a watched pack file changed: the next reload read re-reads the pack files

    // Config (OnConfigure). `parameters` and each string pack are a catalogue alias or a file path.
    struct ConfigFixed
    {
        bool present = false;
        bool script = false;
        float water = 0.0f, temperature = 0.0f;
        std::vector<float> waterScript, temperatureScript;
    };
    bool mConfigOk = true;
    std::string mConfigErrorKey;
    std::string mConfigErrorReason;
    std::string mSidecarRef = "json.hydro_params_schema";
    uint32_t mSpinUpWeeks = 52;
    float mStartColdness = 0.0f;
    std::vector<Json::Value> mConfigPacks;   // objects (inline) or strings (alias/path)
    ConfigFixed mConfigFixed;
    std::unique_ptr<ConfigDriverSource> mDriverSource;
    Hydrology::IHydrologyWorldSource* mInnerSource = nullptr;

    std::unique_ptr<Draoi::HexWorld::Hydrology::FixedWaterInput> mFixed;
    const Hydrology::IWeatherWorkingView* mExplicitView = nullptr;
    const Hydrology::IWeatherWorkingView* mViewWired = nullptr;     // what the stage reads
    std::vector<Dia::Core::StringCRC> mSinkIds;
    bool mWeatherCoupled = false;
    bool mProviderSet = false;
    bool mCoupledHostSet = false;   // Weather's stage holds our spin-up host (cleared in UnwireWeather)

    // hydro.* cell fields: the readers point into mFieldSource, which points at the stage's committed sim (re-pointed by
    // RefreshFieldSource; the stage deletes a replaced sim, so it is nulled before a world change and on stop).
    Draoi::HexWorld::Hydrology::HydrologyFieldSource mFieldSource;
    Draoi::HexWorld::WorldCellFields mCellFields;
    bool mCellReadsForbidden = false;   // mirrors WorldGenerationModule::AreCellFieldReadsForbidden, refreshed each update

    WorldStepModule* mWorldStep = nullptr;   // borrowed; set while registered
    bool mRegistered = false;
    TestHosts mTestHosts;
    bool mUseTestHosts = false;

    Dia::ApplicationFlow::ModuleRef<WorldStepModule> mWorldStepRef{this};
    Dia::ApplicationFlow::ModuleRef<Cluiche::AppFlow::MessageBusHostModule> mBusRef{this};
    Dia::ApplicationFlow::ModuleRef<WorldGenerationModule> mWorldGenRef{this};
    Dia::ApplicationFlow::ModuleRef<Dia::DeferredStep::DeferredStepModule> mDeferredRef{this};   // spin-up capped launcher (WorldStepModule already hard-depends on it)
    Dia::ApplicationFlow::ModuleRef<SaveLoadModule> mSaveLoadRef{this};   // soft: absent means nothing is registered
    Dia::ApplicationFlow::ServiceStreamReader<Dia::ValueSchema::ValueSchemaService> mSchemaReader{this, "ValueSchemaService"};
    Dia::ApplicationFlow::ModuleRef<Cluiche::AppFlow::SimQueryHostModule> mSimQueryRef{this};   // soft: absent means no commands
    Dia::ApplicationFlow::ModuleRef<WeatherModule> mWeatherRef{this};   // soft: absent means the fixed driver
};

} // namespace CoW
