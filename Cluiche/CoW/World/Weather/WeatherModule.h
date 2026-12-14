#pragma once
// A4 WeatherModule: the SimModule that hosts the weather stage and registers it with WorldStepModule.
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/weather-module.md. Scaffold (plan Task 1): lifecycle and
// registration only; world ingest, parameters, subscriptions and health arrive in Tasks 2-5.
#include <World/WorldGen/WorldGenerationModule.h>   // first: RandomStream.h must precede windows.h (min/max macros)
#include <DiaApplicationFlow/SimModule.h>
#include <DiaApplicationFlow/PUAffinity.h>
#include <DiaApplicationFlow/ModuleRefV2.h>
#include <DiaApplicationFlow/Application.h>
#include <DiaStreams/ServiceStreamReader.h>
#include <DiaThreading/JobSystem.h>
#include <DiaCore/FilePath/FileWatcher.h>
#include <DiaMessageBus/Bus.h>
#include <DiaMessageBus/BusSubscriptionHandle.h>
#include <DiaCore/CRC/StringCRC.h>
#include <Game/GameSpeed/GameSpeedMessages.h>
#include <Modules/MessageBusHostModule.h>
#include <World/WorldStep/WorldStepModule.h>
#include <World/Weather/WeatherStage.h>
#include <World/Weather/WeatherSaveParticipant.h>
#include <World/Weather/WeatherPackParticipant.h>
#include <World/AssetBundle/IWorldAssetParticipantProvider.h>
#include <Game/Plumbing/SaveLoadModule.h>
#include <Modules/SimQueryHostModule.h>
#include <Modules/CellLayersModule.h>
#include <World/Weather/Debug/WeatherCellFields.h>
#include <World/Weather/Debug/WeatherLayerRegistration.h>
#include <World/Weather/Debug/WeatherLayerSource.h>
#include <World/Weather/Debug/WeatherCellDetails.h>
#include <World/Weather/Debug/WeatherCommands.h>
#include <World/Weather/Debug/WeatherHistoryEvents.h>
#include <World/Weather/Debug/WeatherMetrics.h>
#include <World/Weather/Debug/WeatherWindOverlay.h>
#include <World/Weather/Debug/WeatherDebugDomain.h>
#include <World/Weather/Debug/WindOverlayPlan.h>
#include <DraoiHexWorld/WorldCellFields.h>
#include <DraoiHexWorldWeather/InfluenceBookPreviewSource.h>
#include <DraoiHexWorldWeather/InfluencePreview.h>
#include <DraoiHexWorldWeather/SmoothedWeather.h>
#include <DiaValueSchema/ValueSchemaRegistry.h>
#include <DiaValueSchema/ValueSchemaService.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace CoW {

// Keys the weather module writes on the world blackboard (WorldStepModule::GetWorldBoard) at each applied step.
// All are committed-week values, never smoothed ones. Registered at the first applied step, unregistered on a world
// change, a failure and DoStop.
namespace WeatherBoardKeys
{
    const Dia::Core::StringCRC kSeason("weather.season");                   // int32_t, Draoi Weather::Season of the step day (0..3)
    const Dia::Core::StringCRC kClimatePhase("weather.climate_phase");      // float [0,1): phase of the first enabled climate cycle at the step day, 0 with none
    const Dia::Core::StringCRC kDrought("weather.drought");                 // bool: any region in drought (as of the last evaluation, every Nth applied week)
    const Dia::Core::StringCRC kDroughtRegions("weather.drought_regions");  // int32_t: regions currently in drought
}

class WeatherModule : public Dia::ApplicationFlow::SimModule, public IWorldAssetParticipantProvider
{
public:
    static const Dia::Core::StringCRC kTypeId;
    static constexpr Dia::ApplicationFlow::PUAffinity kAllowedPUs = Dia::ApplicationFlow::PUAffinity::kSim;
    static constexpr const char* kDescription = "A4 weather: the world-step weather stage host";

    explicit WeatherModule(const Dia::Core::StringCRC& instanceId);
    ~WeatherModule() override;

    // True when the stage is ready for world `revision` (spun up and targeting it). SimPU only.
    bool IsReady(uint32_t revision) const { return mStage.IsReadyForRevision(revision); }
    Weather::WeatherStage& GetStage() { return mStage; }
    const Weather::WeatherStage& GetStage() const { return mStage; }
    // The cow.weather save participant (owned here; registered with SaveLoadModule in DoStart when one resolves).
    Weather::WeatherSaveParticipant& GetSaveParticipant() { return *mSaveParticipant; }

    // Asset-bundle participants (HexWorldAssetBundleModule finds this module by name): the "weather" kind is the
    // WeatherPackParticipant owned here, returned by reference; any other kind is null.
    Draoi::HexWorld::AssetBundle::IWorldAssetParticipant* GetParticipant(Dia::Core::StringCRC kind) override;

    // Parameters: the sidecar is read through this source (borrowed; null = the stage keeps the parameters it was handed).
    // Task 5 supplies the production file source from config. Packs are applied after each load and reload.
    void SetSidecarSource(Weather::IWeatherSidecarSource* source) { mSidecarSource = source; }
    void SetActivePacks(const std::vector<Json::Value>& packs) { mPacks = packs; }
    void SetSpinupWeeks(uint32_t weeks) { mStage.SetSpinupWeeks(weeks); }

    // The WorldCellFields slot 'weather' (committed fields by cell index; empty before the first world and after DoStop;
    // rebuilt on every WorldGenerationComplete). SimPU only. Reading while the step runs asserts in Debug.
    Draoi::HexWorld::WorldCellFields& GetCellFields() { return mCellFields; }
    const WeatherDebug::WeatherLayerRegistration& GetLayers() const { return mLayers; }
    const WeatherDebug::IWeatherLayerSource& GetLayerSource() const { return mLayerSource; }
    const WeatherDebug::WeatherCellDetails& GetCellDetails() const { return mDetails; }
    WeatherDebug::WeatherCellDetails& GetCellDetails() { return mDetails; }
    // Roadmap W2: the host stage shows the weather through the shared Draoi HexWorldView, which registers the weather layers,
    // the wind overlay and the detail provider itself. When set (before the first world is announced), this module skips its own
    // CellLayerRegistry registrations (the view would collide on the same layer ids). Default false.
    void SetViewHosted(bool hosted) { mViewHosted = hosted; }
    bool IsViewHosted() const { return mViewHosted; }
    // The world bundle id the debug card's footer shows (the host stage sets it when a bundle is Ready). SimPU.
    void SetDebugWorldName(const std::string& name) { mDebugWorldName = name; }
    // The sim-hosted cow.weather.* commands. The host stage (S-2.5) wires the seams it owns through this: the precipitation
    // history, the selector resolver, the preset source and the day provider.
    WeatherDebug::WeatherCommands& GetCommands() { return mCommands; }
    // The four history events (weather.storm, storm_track, drought, drought_end), emitted once per applied step. The host
    // stage (S-2.5) wires the sink (a RecorderEventSink over its CellHistoryRecorder) and the precipitation history.
    WeatherDebug::WeatherHistoryEvents& GetHistoryEvents() { return mHistoryEvents; }
    bool CommandsRegistered() const { return mCommands.IsRegistered(); }
#ifdef DIA_DEBUG
    WeatherDebug::WeatherWindOverlay& GetWindOverlay() { return mOverlay; }
    // The weather debug domain (Task 22), owned here and kept fresh on SimPU (stats refreshed once per applied commit and
    // when a registration changes). The module does NOT register it: the host stage (S-2.5) calls
    // DomainStateRelayModule::Attach(GetDebugDomain()), registers the returned adapter with the debug-domain registry, and on
    // shutdown unregisters the adapter and calls Detach BEFORE this module's DoStop.
    WeatherDebug::WeatherDebugDomain& GetDebugDomain() { return mDebugDomain; }
    // The coordinator's slack for the card (days). DoStart wires WorldStepModule::LastSlackDays unless a provider was set
    // here first; with none, the card shows "n/a". SimPU.
    void SetSlackProvider(std::function<double()> provider) { mSlackProvider = std::move(provider); mSlackFromWorldStep = false; RefreshDebugStats(); }
    // Rebuilds the card's stats copy from the committed sim and the module's state. SimPU only; public for tests.
    void RefreshDebugStats();
#endif
    // The `wind_overlay` config block (defaults when absent or invalid; an invalid block never stops the module).
    const Weather::WindOverlayConfig& GetWindOverlayConfig() const { return mOverlayConfig; }
    bool WindOverlayConfigValid() const { return mOverlayConfigValid; }

    // Config result (OnConfigure). A config error (key named) stops the module from starting: DoStart returns kFailed.
    bool ConfigOk() const { return mConfigOk; }
    const std::string& ConfigErrorKey() const { return mConfigErrorKey; }
    const std::string& ConfigErrorReason() const { return mConfigErrorReason; }
    uint32_t ConfiguredSpinupWeeks() const { return mSpinupWeeks; }
    // The parsed `climate` block (present false when the config has none).
    const Draoi::HexWorld::Weather::ClimateConfig& GetClimateConfig() const { return mClimateConfig; }
    // Dev-build sidecar watch (queues a Reload when the file changes). 0 when not watching.
    size_t SidecarWatchCount() const { return mWatcher.GetWatchCount(); }

    // Influence kinds: the data file and its sidecar are read through these sources (borrowed; null = production default
    // from the catalogue aliases json.influence_kinds and json.influence_kinds_schema; test-hosts runs load nothing unless
    // both are injected). A bad file puts the stage in Failing (no fallback).
    void SetInfluenceKindSources(Weather::IWeatherSidecarSource* data, Weather::IWeatherSidecarSource* sidecar) { mKindsData = data; mKindsSidecar = sidecar; }

    // Filesystem paths of the kinds data file and its sidecar for the dev-build watch (empty = the catalogue alias outside
    // test-hosts runs, else not watched). Set before Start; the watch follows the same dev_reload rules as the params sidecar.
    void SetInfluenceKindPaths(const std::string& data, const std::string& sidecar) { mKindsDataPath = data; mKindsSidecarPath = sidecar; }

    // Climate cycles: the cycle file and its sidecar are read through these sources (borrowed; null = production default: the
    // config `climate.file` (else the alias json.climate_cycles) and json.climate_cycles_schema, loaded only when the config has a
    // `climate` block; test-hosts runs load nothing unless both are injected). A bad file puts the stage in Failing (no fallback);
    // a missing one means no cycles.
    void SetClimateCycleSources(Weather::IWeatherSidecarSource* data, Weather::IWeatherSidecarSource* sidecar) { mClimateData = data; mClimateSidecar = sidecar; }
    // Filesystem paths of the cycle file and its sidecar for the dev-build watch (same rules as SetInfluenceKindPaths).
    void SetClimateCyclePaths(const std::string& data, const std::string& sidecar) { mClimateDataPath = data; mClimateSidecarPath = sidecar; }

    // Influence API (SimPU). Thin over the stage; see WeatherStage for the contracts.
    Draoi::HexWorld::Weather::InfluenceResult AddInfluence(const Draoi::HexWorld::Weather::InfluenceDesc& desc) { return mStage.AddInfluence(desc); }
    bool RemoveInfluence(Draoi::HexWorld::Weather::InfluenceId id) { return mStage.RemoveInfluence(id); }
    void ListInfluences(Dia::Core::Containers::DynamicArray<Draoi::HexWorld::Weather::InfluenceInfo>& out) const { mStage.ListInfluences(out); }
    uint32_t GetInfluenceRevision() const { return mStage.GetInfluenceRevision(); }
    // The influence preview source (Feature 9, weather-influence AC 51a): each live influence's kind, id, requestDay
    // (addedDay), landedDay (kNotLanded until its first Commit; not saved) and per-cell weight. A read-only view over the
    // stage's book; the grid follows the current world. The reference is stable for the module's lifetime. SimPU only.
    const Draoi::HexWorld::Weather::IInfluencePreviewSource& GetInfluencePreviewSource();

    // Smoothing (Feature 9). The module owns a SmoothedWeather and an InfluencePreview, both SimPU only (another PU must
    // reach them through a stream, never by reading these). The smoothed view is bound to (previous, committed, commitDay)
    // in the stage's commit hook and re-bound after a load, a preset or a state replace; it is unbound (IsBound() false)
    // before the first world, after a failed or changed world and after DoStop. Both snapshot views stay valid and
    // unchanged until the next commit. The preview is cleared on a save load and on a world change.
    const Draoi::HexWorld::Weather::SmoothedWeather& GetSmoothed() const { return mSmoothed; }
    const Draoi::HexWorld::Weather::InfluencePreview& GetPreview() const { return mPreview; }
    // Per frame (SimPU): t = WeekFraction(day, dayFraction), then InfluencePreview::Update over the book. No-op while unbound.
    void UpdatePreview(uint64_t day, float dayFraction);
    // What the weather debug card shows for smoothing: the bound commit day, the blend position used by the last
    // UpdatePreview, and the previews tracked. Zeros while unbound. SimPU; no per-read telemetry (SD-PERF-7).
    struct SmoothingStats { uint64_t commitDay = 0; float t = 0.0f; uint32_t previewCount = 0; };
    SmoothingStats GetSmoothingStats() const;

    // Queue API (SimPU, any time). Thin over the stage; see WeatherStage for the contracts.
    bool QueueParameterSet(const char* dottedKey, float value, Weather::ParamError& err) { return mStage.QueueParameterSet(dottedKey, value, err); }
    bool QueueParameterOverrides(const Json::Value& pack, Weather::ParamError& err) { return mStage.QueueParameterOverrides(pack, err); }
    bool QueueReload() { return mStage.QueueReload(); }
    bool QueueForcing(const Draoi::HexWorld::Weather::WeatherForcing& f) { return mStage.QueueForcing(f); }
    bool QueueRegionForcing(const Draoi::HexWorld::Weather::WeatherForcing& f, const Dia::Core::Containers::DynamicArray<uint32_t>& cells) { return mStage.QueueRegionForcing(f, cells); }
    bool QueueBiomeChange(uint32_t cell, Draoi::HexWorld::BiomeIndex biome) { return mStage.QueueBiomeChange(cell, biome); }
    bool QueuePreset(Weather::WeatherPreset&& preset) { return mStage.QueuePreset(std::move(preset)); }
    bool QueueStateReplace(const Weather::WeatherStateRecord& record) { return mStage.QueueStateReplace(record); }
    bool QueueClearWindOverrides() { return mStage.QueueClearWindOverrides(); }

    // Test seam: injects collaborators so the module runs without a ProcessingUnit (no ModuleRef resolution).
    struct TestHosts
    {
        WorldStepModule* worldStep = nullptr;
        Dia::MessageBus::Bus* bus = nullptr;                    // null: no subscriptions
        Weather::IWeatherWorldSource* worldSource = nullptr;    // hand-built terrain instead of WorldGenerationModule
        WorldStep::IGenerationHold* generationHold = nullptr;
        SaveLoadModule* saveLoad = nullptr;                     // null: the participant is not registered
        const Dia::ValueSchema::ValueSchemaRegistry* schema = nullptr;   // null: no save schema is configured from hosts
        Dia::CellLayers::CellLayerRegistry* layerRegistry = nullptr;     // null: the cell layers are not registered
        const Dia::Graphics::CellGridDesc* layerGrid = nullptr;          // the shared hex grid's desc (with layerRegistry)
        Debug::ISimCommandHost* commandHost = nullptr;                   // null: the cow.weather commands are not registered
    };
    void UseTestHosts(const TestHosts& hosts) { mTestHosts = hosts; mUseTestHosts = true; }

protected:
    void OnConfigure(const char* configJson) override;
    void OnConnectStreams(Dia::ApplicationFlow::Application& app) override { mJobsReader.Connect(app); mSchemaReader.Connect(app); mLayerRegistryReader.Connect(app); }
    Dia::ApplicationFlow::StartResult DoStart() override;
    void DoUpdate(const Dia::SimTime::SimTimeContext& ctx) override;
    Dia::ApplicationFlow::StopResult DoStop() override;

private:
    class WorldGenAdapter;   // IWeatherWorldSource + IGenerationHold over WorldGenerationModule
    class LauncherAdapter;   // ILauncherSource over DeferredStepModule::GetLauncher

    Dia::Core::StringCRC StageId() const;
    void OnWorldComplete(const WorldGenerationComplete& msg);
    void OnWorldFailed();
    void Unsubscribe();
    void StartSidecarWatch();
    void RegisterSaveParticipant(SaveLoadModule* saveLoad);
    void UnregisterSaveParticipant();
    void TryConfigureSaveSchema();   // once per start, as soon as a schema source is available
    void TryLoadInfluenceKinds();   // once per start, before the stage registers
    void TryLoadClimateCycles();    // once per start, before the stage registers
    void TryLoadParameters();   // once per start, as soon as the stage has a biome registry
    void RebuildCellFields();   // WorldCellFields slot 'weather': cleared, then filled (a world was announced)
    void TryRegisterLayers();   // after a world was announced, as soon as the layer registry and the shared grid exist
    void TryRegisterCommands(); // after a world was announced, as soon as a SimQueryHost exists (all-or-nothing)
    void BindSmoothing(const Draoi::HexWorld::Weather::WeatherSimulation& sim);   // commit hook and re-bind
    void SyncSmoothing();       // DoUpdate: re-binds after a load, preset, state replace or new sim; unbinds with no sim
    void UnbindSmoothing();     // world change, failure, stop: unbound and previews cleared
    void RefreshRegionIds();    // per-cell region ids of the current world, for `find droughts`
    // A4 amendment 5: committed-week summaries on the world board (WorldStepModule owns it). No board = skipped.
    void WriteWorldSummaries(const Draoi::HexWorld::Weather::WeatherSimulation& sim);
    void ClearWorldSummaries();   // unregisters the four keys; the next applied step re-registers them

    std::unique_ptr<WorldGenAdapter> mAdapter;
    std::unique_ptr<LauncherAdapter> mLauncherAdapter;
    Dia::MessageBus::BusSubscriptionHandle mSubscriptions[2];
    WorldGenerationModule* mWorldGen = nullptr;   // borrowed; null in test-hosts mode

    bool BuildActivePacks();   // injected + config packs; false (logged, stage Failing) when a config pack cannot be read

    Weather::IWeatherSidecarSource* mSidecarSource = nullptr;   // borrowed (injected) or points at mOwnedSource
    std::unique_ptr<Weather::IWeatherSidecarSource> mOwnedSource;
    std::string mKindsDataPath, mKindsSidecarPath;
    Weather::IWeatherSidecarSource* mKindsData = nullptr;      // borrowed (injected)
    Weather::IWeatherSidecarSource* mKindsSidecar = nullptr;   // borrowed (injected)
    std::string mClimateDataPath, mClimateSidecarPath;
    Weather::IWeatherSidecarSource* mClimateData = nullptr;      // borrowed (injected)
    Weather::IWeatherSidecarSource* mClimateSidecar = nullptr;   // borrowed (injected)
    std::unique_ptr<Weather::IWeatherSidecarSource> mKindsOwnedData, mKindsOwnedSidecar;   // production kinds sources; the stage keeps pointers for reloads
    std::unique_ptr<Weather::IWeatherSidecarSource> mClimateOwnedData, mClimateOwnedSidecar;   // production sources; the stage keeps pointers for reloads
    Draoi::HexWorld::Weather::ClimateConfig mClimateConfig;
    std::vector<Json::Value> mPacks;          // injected
    std::vector<Json::Value> mActivePacks;    // injected + config packs, built per start

    // Config (OnConfigure). `sidecar` and each string pack are a catalogue alias or a file path.
    bool mConfigOk = true;
    std::string mConfigErrorKey;
    std::string mConfigErrorReason;
    uint32_t mSpinupWeeks = Weather::kDefaultSpinupWeeks;
    bool mSpinupConfigured = false;
    std::string mSidecarRef = "json.weather_parameters_schema";
    std::vector<Json::Value> mConfigPacks;   // objects (inline) or strings (alias/path)
    bool mSidecarGiven = false;
    bool mParamsAttempted = false;
    bool mDevReload = false;       // watch the sidecar file and queue a Reload on change (dev builds / config dev_reload)
    bool mDevReloadGiven = false;  // config dev_reload present
    Dia::Core::FileWatcher mWatcher;

    Weather::WeatherStage mStage;
    Draoi::HexWorld::Weather::InfluenceBookPreviewSource mPreviewSource;   // after mStage: borrows its book
    Draoi::HexWorld::Weather::SmoothedWeather mSmoothed;   // after mStage: views of its sim buffers
    // The real WTH channel behind InfluencePreview's log seam.
    class PreviewLog : public Draoi::HexWorld::Weather::IPreviewLog
    {
    public:
        void Warning(const char* message) override;
        void Info(const char* message) override;
    };
    PreviewLog mPreviewLog;
    Draoi::HexWorld::Weather::InfluencePreview mPreview;
    float mLastT = 0.0f;
    bool mNoBoardLogged = false;   // the one Info for "no world blackboard"
    bool mLateWarned = false;  // one Warning per bound commit when t had to be clamped by more than a day
    const Draoi::HexWorld::Weather::WeatherSimulation* mBoundSim = nullptr;   // identity only
    uint64_t mBoundCommit = 0;
    uint32_t mBoundLoad = 0;
    uint32_t mBoundRevision = 0;
    std::unique_ptr<Weather::WeatherSaveParticipant> mSaveParticipant;   // after mStage: destroyed first
    WeatherPackParticipant mPackParticipant{*this};   // asset-bundle "weather" kind; reaches the stage only when called
    // Task 11 (after mStage: the source borrows it). The layers unregister in DoStop and in the destructor.
    WeatherDebug::StageLayerSource mLayerSource{mStage};
    WeatherDebug::WeatherCellFields mCellFieldBinder{mLayerSource};
    WeatherDebug::WeatherLayerRegistration mLayers;
    Draoi::HexWorld::WorldCellFields mCellFields;
    // Task 13: the per-cell detail rows (all configurations) and the wind overlay (DIA_DEBUG only). Both unregister in
    // DoStop and are registered again for each world, after the layers.
    WeatherDebug::StageExplainSource mExplainSource{mStage};
    WeatherDebug::WeatherCellDetails mDetails{mExplainSource, mCellFields};
#ifdef DIA_DEBUG
    WeatherDebug::WeatherWindOverlay mOverlay{mLayerSource};
    // Task 22: the debug card's domain and the slack seam. Declared after mOverlay (its handler drives it).
    WeatherDebug::WeatherDebugDomain mDebugDomain;
    std::function<double()> mSlackProvider;
    bool mSlackFromWorldStep = false;   // DoStart set the provider (DoStop clears it again)
#endif
    // Task 15a: the seven cow.weather names. The adapter is declared first so it outlives the registration (the set
    // unregisters through it, in DoStop and in the destructor).
    std::unique_ptr<Debug::ISimCommandHost> mCommandHostAdapter;
    WeatherDebug::WeatherCommands mCommands{mStage};
    std::vector<Draoi::HexWorld::RegionId> mRegionIds;
    // Task 20: history events and metrics, driven by the stage's commit observer (set in DoStart, cleared in DoStop).
    WeatherDebug::WeatherHistoryEvents mHistoryEvents;
    WeatherDebug::WeatherMetrics mMetrics;
    bool mCommandsPending = false;     // a world was announced and the commands are not registered yet
    bool mCommandsDegraded = false;    // this module set the stage's Degraded cause (a command registration failed)
    Weather::WindOverlayConfig mOverlayConfig;
    bool mOverlayConfigValid = true;
    bool mViewHosted = false;        // the shared HexWorldView registers the layers, overlay and details (SetViewHosted)
    std::string mDebugWorldName;     // the card's world footer (SetDebugWorldName)
    // The card's history across commits: the previous committed week's totals and the last step costs (RefreshDebugStats).
    uint64_t mDebugLastWeek = static_cast<uint64_t>(-1);
    bool     mDebugHasLast = false;
    double   mDebugLastMoisture = 0.0;
    double   mDebugLastSnow = 0.0;
    uint32_t mDebugLastRaining = 0;
    bool     mDebugHasPrevious = false;
    double   mDebugPrevMoisture = 0.0;
    double   mDebugPrevSnow = 0.0;
    uint32_t mDebugPrevRaining = 0;
    std::vector<double> mDebugStepHistory;
    bool mLayersPending = false;     // a world was announced and the layers are not registered for it yet
    bool mLayersDegraded = false;    // this module set the stage's Degraded cause (a layer registration failed)
    WorldStepModule* mWorldStep = nullptr;   // borrowed; set while registered
    bool mRegistered = false;
    SaveLoadModule* mSaveLoad = nullptr;   // borrowed; set while the participant is registered
    bool mSchemaAttempted = false;
    TestHosts mTestHosts;
    bool mUseTestHosts = false;

    Dia::ApplicationFlow::ServiceStreamReader<Dia::Threading::JobSystem> mJobsReader{this, "JobSystemService"};
    Dia::ApplicationFlow::ServiceStreamReader<Dia::ValueSchema::ValueSchemaService> mSchemaReader{this, "ValueSchemaService"};
    Dia::ApplicationFlow::ServiceStreamReader<Dia::CellLayers::CellLayerRegistry> mLayerRegistryReader{this, Dia::CellLayers::CellLayersModule::kServiceStreamId};
    Dia::ApplicationFlow::ModuleRef<WorldStepModule> mWorldStepRef{this};
    Dia::ApplicationFlow::ModuleRef<Cluiche::AppFlow::MessageBusHostModule> mBusRef{this};
    Dia::ApplicationFlow::ModuleRef<WorldGenerationModule> mWorldGenRef{this};
    Dia::ApplicationFlow::ModuleRef<Cluiche::AppFlow::SimQueryHostModule> mSimQueryRef{this};   // soft: absent means no commands
    Dia::ApplicationFlow::ModuleRef<SaveLoadModule> mSaveLoadRef{this};   // soft: absent means nothing is registered
    Dia::ApplicationFlow::ModuleRef<Dia::DeferredStep::DeferredStepModule> mDeferredRef{this};   // spin-up capped launcher (WorldStepModule already hard-depends on it)
};

} // namespace CoW
