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
#include <DiaMessageBus/Bus.h>
#include <DraoiHexWorld/WorldCellFields.h>
#include <DraoiHexWorldHydrology/HydrologyFieldContribution.h>
#include <DiaMessageBus/BusSubscriptionHandle.h>
#include <Modules/MessageBusHostModule.h>
#include <Modules/DeferredStepModule.h>
#include <World/Hydrology/HydrologyInputsProvider.h>
#include <World/Hydrology/HydrologyMessages.h>
#include <World/Hydrology/HydrologyStage.h>
#include <World/Weather/WeatherModule.h>
#include <World/WorldStep/WorldStepModule.h>

#include <memory>
#include <string>
#include <vector>

namespace CoW {

class HydrologyModule : public Dia::ApplicationFlow::SimModule
{
public:
    static const Dia::Core::StringCRC kTypeId;
    static constexpr Dia::ApplicationFlow::PUAffinity kAllowedPUs = Dia::ApplicationFlow::PUAffinity::kSim;
    static constexpr const char* kDescription = "A5 hydrology: the world-step hydrology stage host";

    explicit HydrologyModule(const Dia::Core::StringCRC& instanceId);
    ~HydrologyModule() override;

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

    // Test seam: injects collaborators so the module runs without a ProcessingUnit (no ModuleRef resolution).
    struct TestHosts
    {
        WorldStepModule* worldStep = nullptr;
        Dia::MessageBus::Bus* bus = nullptr;                          // null: no subscriptions
        Hydrology::IHydrologyWorldSource* worldSource = nullptr;      // hand-built terrain instead of WorldGenerationModule
        WorldStep::IGenerationHold* generationHold = nullptr;
        WeatherModule* weather = nullptr;                             // null: no Weather coupling
        Hydrology::ILauncherSource* launcherSource = nullptr;         // null: the spin-up keeps its configured launch mode
    };
    void UseTestHosts(const TestHosts& hosts) { mTestHosts = hosts; mUseTestHosts = true; }

protected:
    Dia::ApplicationFlow::StartResult DoStart() override;
    void OnConfigure(const char* configJson) override;
    void DoUpdate(const Dia::SimTime::SimTimeContext& ctx) override;
    Dia::ApplicationFlow::StopResult DoStop() override;

private:
    class WorldGenHold;           // IGenerationHold over WorldGenerationModule
    class WorldGenSource;         // IHydrologyWorldSource over WorldGenerationModule (BuildHydrologyTerrain; never keeps the world pointer)
    class WeatherViewAdapter;     // IWeatherWorkingView over WeatherModule's working sim
    class ConfigDriverSource;     // IHydrologyWorldSource decorator: builds the config fixed driver once the cell count is known
    class LauncherAdapter;        // ILauncherSource over DeferredStepModule::GetLauncher

    Dia::Core::StringCRC StageId() const;
    void OnWorldComplete(const WorldGenerationComplete& msg);
    void OnWorldFailed();
    void TryLoadParameters();     // once per start, as soon as a registry and a sidecar source exist
    void WireWeather(WeatherModule* weather);
    void UnwireWeather();
    void RebuildCellFields();     // clear + re-register hydro.* (a world was announced)
    void RefreshFieldSource();    // points the field source at the stage's committed sim (null before one is ready)
    WeatherModule* ResolveWeather();

    Hydrology::HydrologyStage mStage;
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
    Dia::ApplicationFlow::ModuleRef<WeatherModule> mWeatherRef{this};   // soft: absent means the fixed driver
};

} // namespace CoW
