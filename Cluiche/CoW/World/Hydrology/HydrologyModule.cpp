#include "World/Hydrology/HydrologyModule.h"

#include <DiaApplicationFlow/RegistrationMacrosV2.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Trace/DiaTrace.h>
#include <DiaCore/FilePath/PathStore.h>
#include <DraoiHexWorldWeather/WeatherInfluence.h>
#include <Shared/WorldSimNames.h>
#include <World/Hydrology/HydrologySidecarSource.h>
#include <World/Hydrology/HydrologyTerrainBuilder.h>

namespace CoW {

// The generation hold over WorldGenerationModule (the stage takes it in Start and releases it via NotifySubscribed).
class HydrologyModule::WorldGenHold : public WorldStep::IGenerationHold
{
public:
    explicit WorldGenHold(WorldGenerationModule& worldGen) : mWorldGen(worldGen) {}
    void Hold() override { mWorldGen.HoldGeneration(); }
    void Release() override { mWorldGen.ReleaseGeneration(); }

private:
    WorldGenerationModule& mWorldGen;
};

// The production world source: reads WorldGenerationModule's current world and terrain cell fields on SimPU and copies them
// into a HydrologyTerrain through BuildHydrologyTerrain. Nothing from the world is kept after the call.
// A false return with an empty `err` means "no world for this revision" (a newer one exists, or generation is mid-rebuild:
// its own event follows); a non-empty `err` is a rejection.
class HydrologyModule::WorldGenSource : public Hydrology::IHydrologyWorldSource
{
public:
    explicit WorldGenSource(WorldGenerationModule& worldGen) : mWorldGen(worldGen) {}

    bool GetWorld(WorldStep::WorldView& view, Draoi::HexWorld::Hydrology::HydrologyTerrain& terrain,
                  Dia::Core::Containers::String256& err) override
    {
        const Draoi::HexWorld::WorldStructure* world = mWorldGen.GetCurrentWorld();
        if (world == nullptr) { err.Format("no current world"); return false; }
        if (mWorldGen.GetWorldRevision() != view.revision || mWorldGen.AreCellFieldReadsForbidden()) { return false; }
        if (!mWorldGen.AreBiomesLoaded()) { err.Format("the biome registry is not loaded"); return false; }
        const Draoi::HexWorld::TerrainRules* rules =
            mWorldGen.GetSession().RulesLoaded() ? &mWorldGen.GetSession().Rules() : nullptr;
        if (!Hydrology::BuildHydrologyTerrain(*world, mWorldGen.GetCellFields(), mWorldGen.GetBiomeRegistry(), rules, terrain, err))
        {
            if (err.AsCStr()[0] == '\0') { err.Format("the hydrology terrain could not be built"); }
            return false;
        }
        view.present = true;
        view.width = terrain.width;
        view.height = terrain.height;
        view.seed = world->provenance.seed;
        return true;
    }

private:
    WorldGenerationModule& mWorldGen;
};

// The shared step launcher, fetched fresh on every call (the module may swap it while idle).
class HydrologyModule::LauncherAdapter : public Hydrology::ILauncherSource
{
public:
    explicit LauncherAdapter(Dia::ApplicationFlow::ModuleRef<Dia::DeferredStep::DeferredStepModule>& ref) : mRef(ref) {}
    Dia::DeferredStep::IStepLauncher* Get() override
    {
        Dia::DeferredStep::DeferredStepModule* host = mRef.Get();
        return host != nullptr ? host->GetLauncher() : nullptr;
    }

private:
    Dia::ApplicationFlow::ModuleRef<Dia::DeferredStep::DeferredStepModule>& mRef;
};

// IWeatherWorkingView over the WeatherModule's stage: its working copy (valid Capture to Commit) and hand-off, read on SimPU
// inside this stage's Capture. The sim is the stage's readable one; no pointer is kept between calls.
class HydrologyModule::WeatherViewAdapter : public Hydrology::IWeatherWorkingView
{
public:
    explicit WeatherViewAdapter(WeatherModule& weather) : mWeather(weather) {}

    bool GetWorkingOutput(Hydrology::WeatherWorkingPointers& out) const override
    {
        const Draoi::HexWorld::Weather::WeatherSimulation* sim = mWeather.GetStage().CommittedSim();
        if (sim == nullptr) { return false; }
        const Draoi::HexWorld::Weather::WeatherFields& fields = sim->GetWorkingFields();
        const Draoi::HexWorld::Weather::WeatherHandoff& handoff = sim->GetHandoff();
        const uint32_t count = fields.CellCount();
        if (count == 0) { return false; }
        out.waterToGround = fields.waterToGround.Size() == count ? &fields.waterToGround[0] : nullptr;
        out.temperature = fields.temperature.Size() == count ? &fields.temperature[0] : nullptr;
        out.snowPack = fields.snowPack.Size() == count ? &fields.snowPack[0] : nullptr;
        out.glacierInput = handoff.glacierInput.Size() == count ? &handoff.glacierInput[0] : nullptr;
        out.cellCount = count;
        return true;
    }

    bool FillGroundWaterInfluence(Dia::Core::Containers::DynamicArray<float>& out) const override
    {
        const Draoi::HexWorld::Weather::WeatherSimulation* sim = mWeather.GetStage().CommittedSim();
        if (sim == nullptr) { return false; }
        Draoi::HexWorld::Weather::WeatherParameters params;
        mWeather.GetStage().SnapshotParameters(params);
        return Draoi::HexWorld::Weather::FillGroundWaterInfluence(sim->GetHandoff(), params.influenceGroundWaterFactor,
                                                                  mWeather.GetStage().InfluenceCount() > 0, out);
    }

private:
    WeatherModule& mWeather;
};

namespace {

// `ref` is a catalogue alias (registered by AssetServiceModule::DoStart) or a literal path. Resolved when the module starts.
std::string ResolveRef(const std::string& ref)
{
    const Dia::Core::Path::Alias alias(ref.c_str());
    if (Dia::Core::PathStore::IsPathAliasRegistered(alias))
        return Dia::Core::PathStore::ResolvePathToCString(alias);
    return ref;
}

constexpr const char* kSidecarAlias = "json.hydro_params_schema";

} // namespace

const Dia::Core::StringCRC HydrologyModule::kTypeId("HydrologyModule");

HydrologyModule::HydrologyModule(const Dia::Core::StringCRC& instanceId)
    : SimModule(instanceId)
{
}

HydrologyModule::~HydrologyModule() {}

Dia::Core::StringCRC HydrologyModule::StageId() const
{
    return Dia::Core::StringCRC(World::StageId(World::kHydro).c_str());
}

bool HydrologyModule::RegisterSinkProvider(Dia::Core::StringCRC id, Hydrology::IWaterSinkProvider* provider)
{
    if (!mStage.RegisterSinkProvider(id, provider)) { return false; }
    mSinkIds.push_back(id);
    return true;
}

bool HydrologyModule::UnregisterSinkProvider(Dia::Core::StringCRC id)
{
    if (!mStage.UnregisterSinkProvider(id)) { return false; }
    for (size_t i = 0; i < mSinkIds.size(); ++i)
    {
        if (mSinkIds[i] == id) { mSinkIds.erase(mSinkIds.begin() + static_cast<std::ptrdiff_t>(i)); break; }
    }
    return true;
}

void HydrologyModule::SetWeatherView(const Hydrology::IWeatherWorkingView* view)
{
    mExplicitView = view;
    mViewWired = view != nullptr ? view : (mViewAdapter ? mViewAdapter.get() : nullptr);
    mStage.SetWeatherView(mViewWired);
}

void HydrologyModule::SetFixedInput(const Draoi::HexWorld::Hydrology::FixedWaterInput& driver)
{
    mFixed = std::make_unique<Draoi::HexWorld::Hydrology::FixedWaterInput>(driver);
    mStage.SetFixedInput(mFixed.get());
}

void HydrologyModule::ClearFixedInput()
{
    mStage.SetFixedInput(nullptr);
    mFixed.reset();
}

WeatherModule* HydrologyModule::ResolveWeather()
{
    return mUseTestHosts ? mTestHosts.weather : mWeatherRef.Get();
}

// Weather present: Weather's Capture reads this stage's committed week through the provider, and this stage's Capture reads
// Weather's working copy through the view (an explicit view wins). Weather absent: neither is set, the fixed driver is the input.
void HydrologyModule::WireWeather(WeatherModule* weather)
{
    if (weather == nullptr) { return; }
    mViewAdapter = std::make_unique<WeatherViewAdapter>(*weather);
    mViewWired = mExplicitView != nullptr ? mExplicitView : mViewAdapter.get();
    mStage.SetWeatherView(mViewWired);
    weather->GetStage().SetHydrologyProvider(&mProvider);
    mProviderSet = true;
    mWeatherCoupled = true;
    DIA_LOG_INFO(Hydrology::kLogChannel, "HYD: HydrologyModule coupled to WeatherModule (provider and working view wired)");
}

void HydrologyModule::UnwireWeather()
{
    if (mProviderSet)
    {
        if (WeatherModule* weather = ResolveWeather()) { weather->GetStage().SetHydrologyProvider(nullptr); }
    }
    mProviderSet = false;
    mWeatherCoupled = false;
    mStage.SetWeatherView(nullptr);
    mViewWired = nullptr;
    mExplicitView = nullptr;
    mViewAdapter.reset();
}

void HydrologyModule::RefreshFieldSource()
{
    mFieldSource.SetSimulation(mStage.CommittedSim());
}

// Clear first (the readers point into mFieldSource), then register again: no duplicates, no stale readers.
void HydrologyModule::RebuildCellFields()
{
    mCellFields.Clear();
    Draoi::HexWorld::Hydrology::RegisterHydrologyFields(mCellFields, mFieldSource);
    mCellFields.SetReadsForbiddenFlag(&mCellReadsForbidden);
}

Dia::ApplicationFlow::StartResult HydrologyModule::DoStart()
{
    using Dia::ApplicationFlow::StartResult;
    DIA_TRACE_ZONE("HydrologyModule::DoStart", Dia::Observation::Trace::Category::kNone);

    WorldStepModule* worldStep = nullptr;
    Dia::MessageBus::Bus* bus = nullptr;
    if (mUseTestHosts)
    {
        worldStep = mTestHosts.worldStep;
        bus = mTestHosts.bus;
        mStage.SetWorldSource(mTestHosts.worldSource);
        mStage.SetGenerationHold(mTestHosts.generationHold);
    }
    else
    {
        worldStep = mWorldStepRef.Get();
        Cluiche::AppFlow::MessageBusHostModule* busHost = mBusRef.Get();
        WorldGenerationModule* worldGen = mWorldGenRef.Get();
        if (busHost == nullptr || worldGen == nullptr)
            return StartResult::kLoading;
        bus = &busHost->GetBus();
        mWorldGen = worldGen;
        mHold = std::make_unique<WorldGenHold>(*worldGen);
        mStage.SetGenerationHold(mHold.get());
        mSource = std::make_unique<WorldGenSource>(*worldGen);
        mStage.SetWorldSource(mSource.get());
    }
    if (worldStep == nullptr)
        return StartResult::kLoading;

    // The production sidecar source unless one was injected; a test-hosts run without one keeps the parameters it was handed.
    if (mSidecarSource == nullptr && !mUseTestHosts)
    {
        mOwnedSource = std::make_unique<Hydrology::HydrologyFileSidecarSource>(ResolveRef(kSidecarAlias));
        mSidecarSource = mOwnedSource.get();
    }
    if (mSidecarSource != nullptr)
    {
        mStage.SetSidecarSource(mSidecarSource);
        mStage.SetActivePacks(mPacks);
        DIA_LOG_INFO(Hydrology::kLogChannel, "HYD: HydrologyModule parameter source %s, %u pack(s)",
                     mOwnedSource ? kSidecarAlias : "<injected>", static_cast<unsigned>(mPacks.size()));
    }
    // Spin-up runs through the DeferredStep launcher (the same strict worker cap as the weekly step); with no launcher the stage
    // runs it inline with one Warning.
    if (mUseTestHosts)
    {
        if (mTestHosts.launcherSource != nullptr)
        {
            mStage.SetLauncherSource(mTestHosts.launcherSource);
            mStage.SetLaunchMode(Hydrology::HydrologyStage::LaunchMode::kCappedLauncher);
        }
    }
    else
    {
        mLauncherAdapter = std::make_unique<LauncherAdapter>(mDeferredRef);
        mStage.SetLauncherSource(mLauncherAdapter.get());
        mStage.SetLaunchMode(Hydrology::HydrologyStage::LaunchMode::kCappedLauncher);
    }
    mStage.Start();   // takes the generation hold
    if (mWorldGen != nullptr && mWorldGen->AreBiomesLoaded()) { mRegistry = &mWorldGen->GetBiomeRegistry(); }
    if (mRegistry != nullptr) { mStage.SetRegistry(mRegistry); }
    TryLoadParameters();   // strict: a fault leaves the stage Failing (logged), never a fallback

    if (!worldStep->RegisterStage(StageId(), mStage))
    {
        DIA_LOG_ERROR(Hydrology::kLogChannel, "HYD: WorldStepModule refused stage id '%s'", World::StageId(World::kHydro).c_str());
        mStage.Stop();
        return StartResult::kFailed;
    }
    mWorldStep = worldStep;
    mRegistered = true;
    WireWeather(ResolveWeather());

    if (bus != nullptr)
    {
        bus->RegisterType<WorldGenerationComplete, 4>();
        bus->RegisterType<WorldGenerationFailed, 4>();
        bus->RegisterType<HydrologyUpdated, 4>();
        mStage.SetPublishSeam([bus](uint64_t week) {
            HydrologyUpdated msg;
            msg.week = week;
            bus->Broadcast(msg);
        });
        mSubscriptions[0] = bus->Subscribe<WorldGenerationComplete>(
            GetInstanceId(), [this](const WorldGenerationComplete& msg) { OnWorldComplete(msg); });
        mSubscriptions[1] = bus->Subscribe<WorldGenerationFailed>(
            GetInstanceId(), [this](const WorldGenerationFailed&) { OnWorldFailed(); });
        if (!mSubscriptions[0].IsValid() || !mSubscriptions[1].IsValid())
        {
            DIA_LOG_ERROR(Hydrology::kLogChannel, "HYD: a bus subscription failed (handler pool full?)");
        }
    }
    mStage.NotifySubscribed();   // generation may now announce worlds: we are listening
    if (mWorldGen != nullptr && mWorldGen->GetWorldRevision() > 0)
    {
        // A world already exists (imported before we started): ingest it now.
        RebuildCellFields();
        mStage.OnWorldComplete(mWorldGen->GetWorldRevision());
    }
    DIA_LOG_INFO(Hydrology::kLogChannel, "HYD: HydrologyModule: stage '%s' registered", World::StageId(World::kHydro).c_str());
    return StartResult::kReady;
}

// Loads the sidecar once per start, as soon as a registry and a source exist. Without a source the stage keeps the parameters it
// was handed (tests). A fault fails the stage (Failing naming the dotted key, never ready); the module itself still starts.
void HydrologyModule::TryLoadParameters()
{
    if (mParamsAttempted || mSidecarSource == nullptr || mRegistry == nullptr) { return; }
    mParamsAttempted = true;
    Hydrology::ParamError err;
    mStage.LoadParameters(err);
}

void HydrologyModule::DoUpdate(const Dia::SimTime::SimTimeContext&)
{
    mStage.Update();   // spin-up slot poll and the no-water-input fault check
    mCellReadsForbidden = mWorldGen != nullptr && mWorldGen->AreCellFieldReadsForbidden();
    RefreshFieldSource();   // a spun-up world becomes readable here
}

void HydrologyModule::OnWorldComplete(const WorldGenerationComplete& msg)
{
    mFieldSource.SetSimulation(nullptr);   // the target revision changes: the old sim is no longer readable
    RebuildCellFields();
    if (mWorldGen != nullptr && mWorldGen->AreBiomesLoaded())
    {
        mRegistry = &mWorldGen->GetBiomeRegistry();
        mStage.SetRegistry(mRegistry);
    }
    TryLoadParameters();
    mStage.OnWorldComplete(msg.worldRevision);
}

void HydrologyModule::OnWorldFailed()
{
    mFieldSource.SetSimulation(nullptr);   // the stage drops its sims
    mStage.OnWorldFailed();
}

// Order: unregister from the coordinator, drop the Weather coupling, stop the stage (joins its own spin-up job and drops the
// sims and queue), then every borrowed source. Nothing from this visit is kept for the next.
Dia::ApplicationFlow::StopResult HydrologyModule::DoStop()
{
    DIA_TRACE_ZONE("HydrologyModule::DoStop", Dia::Observation::Trace::Category::kNone);
    if (mRegistered && mWorldStep != nullptr)
        mWorldStep->UnregisterStage(StageId());
    mRegistered = false;
    mWorldStep = nullptr;
    mFieldSource.SetSimulation(nullptr);
    mCellFields.Clear();
    mCellReadsForbidden = false;
    UnwireWeather();
    for (Dia::Core::StringCRC& id : mSinkIds) { mStage.UnregisterSinkProvider(id); }
    mSinkIds.clear();
    ClearFixedInput();
    for (auto& handle : mSubscriptions) { handle = Dia::MessageBus::BusSubscriptionHandle(); }
    mStage.SetPublishSeam(nullptr);
    mStage.Stop();   // joins any own or capped spin-up job; releases the hold if still held
    mStage.SetLauncherSource(nullptr);
    mLauncherAdapter.reset();
    mStage.SetWorldSource(nullptr);
    mStage.SetGenerationHold(nullptr);
    mStage.SetSidecarSource(nullptr);
    mStage.SetRegistry(nullptr);
    mWorldGen = nullptr;
    mSource.reset();
    mHold.reset();
    if (mOwnedSource) { mSidecarSource = nullptr; mOwnedSource.reset(); }
    mRegistry = nullptr;
    mParamsAttempted = false;
    return Dia::ApplicationFlow::StopResult::kDone;
}

} // namespace CoW

namespace { using HydrologyModule_ = CoW::HydrologyModule; }
DIA_MODULE(HydrologyModule_);
DIA_DESCRIBE(HydrologyModule_::kTypeId, "A5 hydrology: the world-step hydrology stage host.");
