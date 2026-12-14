#include "World/WorldGen/WorldGenTerrainBaker.h"   // first: RandomStream.h must precede windows.h (min/max macros)
#include "World/AssetBundle/HexWorldAssetBundleModule.h"
#include "World/WorldGen/WorldGenTerrainSignal.h"
#include "World/AssetBundle/ParticipantProviders.h"

#include <DiaApplicationFlow/ProcessingUnit.h>
#include <DiaApplicationFlow/RegistrationMacrosV2.h>
#include <DiaApplicationFlow/Application.h>
#include <DiaThreading/JobSystem.h>
#include <DiaApplicationFlow/IApplicationControl.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Health/HealthRegistry.h>
#include <DiaObservation/Trace/DiaTrace.h>
#include <DiaObservation/Profile/DiaProfile.h>

#include <World/AssetBundle/WorldValidatedFlag.h>

#include <chrono>

namespace CoW {

const Dia::Core::StringCRC HexWorldAssetBundleModule::kTypeId("HexWorldAssetBundleModule");

namespace {

double NowSeconds()
{
    return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
}

void LogLine(BundleLogLevel level, const std::string& text)
{
    switch (level)
    {
    case BundleLogLevel::Info:    DIA_LOG_INFO("WAS", "WAS: %s", text.c_str()); break;
    case BundleLogLevel::Warning: DIA_LOG_WARNING("WAS", "WAS: %s", text.c_str()); break;
    case BundleLogLevel::Error:   DIA_LOG_ERROR("WAS", "WAS: %s", text.c_str()); break;
    }
}

// Registration surface over the SimQueryHostModule, so every name is also announced to the Main-side DebugServer
// (same adapter as GameSpeedControllerModule and WeatherTestbedModule use).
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

} // namespace

HexWorldAssetBundleModule::HexWorldAssetBundleModule(const Dia::Core::StringCRC& instanceId)
    : SimModule(instanceId)
{
}

void HexWorldAssetBundleModule::OnConnectStreams(Dia::ApplicationFlow::Application& app)
{
    // The job pool is optional: connect to it only when the manifest declares the stream (an undeclared one asserts), and
    // check inline when it is absent or not committed.
    unsigned int capacity = 0, blockMs = 0;
    Dia::ApplicationFlow::OverflowPolicy policy{};
    if (app.GetDeclaredEventStreamConfig(Dia::Core::StringCRC("JobSystemService"), capacity, policy, blockMs))
        mJobsReader.Connect(app);
}

HexWorldAssetBundleModule::~HexWorldAssetBundleModule()
{
    mTestWorldCommands.reset();
    mTestWorldHost.reset();
    mTestWorldBaker.reset();
    mCommands.reset();   // unregisters before the managers it points at go
    // A module destroyed without a clean stop must not leave its reporter in the global registry (a later Snapshot would read freed memory).
    if (mHealth) { Dia::Observation::Health::HealthRegistry::Instance().Unregister(mHealth.get()); }
}

void HexWorldAssetBundleModule::OnConfigure(const char* configJson)
{
    mConfig = ParseBundleModuleConfig(configJson);
    for (const std::string& warning : mConfig.warnings)
    {
        DIA_LOG_WARNING("WAS", "WAS: config: %s", warning.c_str());
    }
}

Dia::ApplicationFlow::StartResult HexWorldAssetBundleModule::DoStart()
{
    // Participants and World Generation's bake seam are resolved now and again on every update: this module runs in
    // every stage, the modules that own them start and stop with their stages.
    mWorldGenSignal = new WorldGenTerrainSignal();
    mTerrainSignal.reset(mWorldGenSignal);
    mWorldGen = nullptr;
    mWorldGenBaker.reset();
    mBaker.target = nullptr;
    mWiring.Clear();
    mWiringLogged = false;
    SyncParticipants();
    mTerrainState = TerrainState();

    BundleLoaderSeams ls;
    ls.files = &mFiles;
    ls.registry = &mWiring.Registry();
    ls.kinds.terrain = Dia::Core::StringCRC("terrain");
    ls.kinds.weather = Dia::Core::StringCRC("weather");
    ls.kinds.ecology = Dia::Core::StringCRC("ecology");
    ls.kinds.hydro = Dia::Core::StringCRC("hydro");
    ls.kinds.startState = Dia::Core::StringCRC("ecology_start");
    ls.bundleFolder = BundleFolder();
    ls.terrainTimeoutSeconds = mConfig.terrainTimeoutSeconds;
    ls.readyTimeoutSeconds = mConfig.readyTimeoutSeconds;
    ls.clock = &NowSeconds;
    ls.log = &LogLine;
    ls.terrain = mTerrainSignal.get();
    ls.submit = [this](std::function<void()> job) -> bool
    {
        if (!mJobsReader.IsConnected() || !mJobsReader.IsAvailable()) return false;
        Dia::Threading::JobTag tag;
        tag.owner = kTypeId.Value();
        tag.tag = Dia::Core::StringCRC("bundlecheck").Value();
        return mJobsReader.Get().TrySubmit(std::move(job), tag).IsValid();
    };
    // The bus is resolved per event: the host module may start after this one, and a stage without it still loads bundles.
    mEvents.reset(new BundleBusEventSink([this]() -> Dia::MessageBus::Bus* {
        Cluiche::AppFlow::MessageBusHostModule* host = mBusRef.Get();
        return host != nullptr ? &host->GetBus() : nullptr;
    }));
    ls.events = mEvents.get();
    mLoader.reset(new BundleLoader(ls));
    const LocatorAliasSet aliases = ResolveLocatorAliases(&PathStoreAliasLookup, &RealDirExists);
    if (aliases.worldPresent)
    {
        mLocator.reset(new AssetLocator(mLocatorFs, aliases.sourcePresent ? aliases.source : std::string(), aliases.world));
        mLocator->SetCounters(&mLocatorCounters);
        mFiles.SetLocator(mLocator.get());
    }
    mMetrics.reset(new HexWorldAssetBundleMetrics(mLoader->Counters()));
    mMetrics->SetLocatorCounters(&mLocatorCounters);
    mMetrics->SetSaveAsCounters(&mSaveCounters);
    mHealth.reset(new BundleHealthReporter(*mLoader));
    Dia::Observation::Health::HealthRegistry::Instance().Register(mHealth.get());
    mApi.reset(new HexWorldAssetBundleApi(*mLoader, mWiring.Registry(), ls.kinds));

    PackManagerSeams ps;
    ps.files = &mFiles;
    ps.registry = &mWiring.Registry();
    ps.kinds = ls.kinds;
    ps.log = &LogLine;
    mPacks.reset(new PackManager(ps));

    StartStateSeams ss;
    ss.files = &mFiles;
    ss.registry = &mWiring.Registry();
    ss.kinds = ls.kinds;
    ss.terrain = &mTerrainState;
    ss.log = &LogLine;
    mStartState.reset(new StartStateManager(ss));

    mHint.reset(new SessionHint(mSessionFiles, &NowSeconds, [](bool warning, const std::string& m) {
        LogLine(warning ? BundleLogLevel::Warning : BundleLogLevel::Info, m);
    }));

    // The `source` alias root (empty when missing): every save is refused without it.
    const std::string source = aliases.sourcePresent ? aliases.source : std::string();
    mPackSaver.reset(new PackSaver(*mPacks, ps, source));
    mTerrainSaver.reset(new TerrainSaver(mBaker, mTerrainState, source));
    mStartStateSaver.reset(new StartStateSaver(*mStartState, ss, mTerrainState, source));
    mBundleSaver.reset(new BundleSaver(*mLoader, *mPacks, *mStartState, ss, mTerrainState, source));
    mDefaultSetter.reset(new DefaultWorldSetter(mFiles, source));
    mPackSaver->SetCounters(&mSaveCounters);
    mTerrainSaver->SetCounters(&mSaveCounters);
    mStartStateSaver->SetCounters(&mSaveCounters);
    mBundleSaver->SetCounters(&mSaveCounters);
    mDefaultSetter->SetCounters(&mSaveCounters);
    mPreview.reset(new SavePreview(*mPackSaver, *mTerrainSaver, *mStartStateSaver, *mBundleSaver, source));
    mLoadSync.reset(new LoadBaselineSync(*mLoader, *mPacks, *mStartState, mTerrainState, mFiles, &LogLine));

    WorldBundleCommandSeams cs;
    cs.sourceRoot = source;
    cs.packSaver = mPackSaver.get();
    cs.terrainSaver = mTerrainSaver.get();
    cs.startStateSaver = mStartStateSaver.get();
    cs.bundleSaver = mBundleSaver.get();
    cs.defaultSetter = mDefaultSetter.get();
    cs.preview = mPreview.get();
    cs.saveEvents = mEvents.get();
    cs.loader = mLoader.get();
    cs.packs = mPacks.get();
    cs.startState = mStartState.get();
    cs.hint = mHint.get();
    cs.files = &mFiles;
    cs.registry = &mWiring.Registry();
    cs.kinds = ls.kinds;
    cs.stageName = [this]() -> std::string {
        Dia::ApplicationFlow::IApplicationControl* app = GetApplication();
        return app != nullptr ? std::string(app->GetCurrentStage().AsChar()) : std::string();
    };
    cs.log = &LogLine;
    mCommands.reset(new WorldBundleCommands(cs));
    if (!mCommands->Register())
        DIA_LOG_WARNING("WAS", "WAS: cow.world commands could not be registered");

    // Test-world bake (authoring, so only with the `source` alias like every save command). Registered on the first
    // update that finds a SimQueryHostModule.
    mTestWorldAttempted = false;
    if (!source.empty())
    {
        mTestWorldBaker.reset(new TestWorldBaker(mBaker, source));
        mTestWorldBaker->SetCounters(&mSaveCounters);
        mTestWorldCommands.reset(new TestWorldCommands(*mTestWorldBaker,
            [this](AcceptedWorld& out, std::string& why) { return FillAcceptedWorld(out, why); }));
    }
    return Dia::ApplicationFlow::StartResult::kReady;
}

bool HexWorldAssetBundleModule::FillAcceptedWorld(AcceptedWorld& out, std::string& why) const
{
    if (mWorldGen == nullptr)
    {
        why = "World Generation is not active in this stage";
        return false;
    }
    const Draoi::HexWorld::WorldGenSession& session = mWorldGen->GetSession();
    if (session.IsGenerating() || session.IsDirty())
    {
        why = "World Generation is still generating; wait until cow.worldgen.status reports the run finished";
        return false;
    }
    const Draoi::HexWorld::WorldStructure* world = mWorldGen->GetCurrentWorld();
    if (world == nullptr)
    {
        why = "World Generation has no accepted world yet";
        return false;
    }
    out.world = world;
    // An imported world or a modified preset carries no recipe provenance.
    out.presetId = (session.PresetModified() || session.IsImported()) ? std::string() : session.PresetId();
    out.seed = session.Seed();
    out.size = 99;
    for (uint32_t s = 0; s < 3; ++s)
    {
        const Draoi::HexWorld::GridDimensions d = Draoi::HexWorld::WorldSizeDimensions(static_cast<Draoi::HexWorld::WorldSize>(s));
        if (d.width == session.Dimensions().width && d.height == session.Dimensions().height) { out.size = s; break; }
    }
    return true;
}

void HexWorldAssetBundleModule::TryRegisterTestWorldCommands()
{
    if (mTestWorldAttempted || !mTestWorldCommands) return;
    Cluiche::AppFlow::SimQueryHostModule* host = mSimQueryRef.Get();
    if (host == nullptr) return;   // not resolvable yet (or not in this app): retried next update
    mTestWorldAttempted = true;
    mTestWorldHost.reset(new SimQueryModuleHost(*host));
    if (!mTestWorldCommands->Register(*mTestWorldHost))
        DIA_LOG_ERROR("WAS", "WAS: cow.world.testworld.* registration failed and was rolled back");
}

void HexWorldAssetBundleModule::DoUpdate(const Dia::SimTime::SimTimeContext& ctx)
{
    DIA_TRACE_ZONE("HexWorldAssetBundleModule::DoUpdate", Dia::Observation::Trace::Category::kNone);
    SyncParticipants();
    TryRegisterTestWorldCommands();
    if (mLoader) mLoader->Update();
    if (mLoadSync) mLoadSync->Update();
    if (mMetrics) mMetrics->Publish();
}

Dia::ApplicationFlow::StopResult HexWorldAssetBundleModule::DoStop()
{
    if (mLoader) mLoader->SettleJobs();   // a bundle check on the job pool still reads the file source and locator torn down below
    mTestWorldCommands.reset();   // unregisters through the host adapter, which goes next
    mTestWorldHost.reset();
    mTestWorldBaker.reset();
    mCommands.reset();
    mLoadSync.reset();
    mPreview.reset();
    mDefaultSetter.reset();
    mBundleSaver.reset();
    mStartStateSaver.reset();
    mTerrainSaver.reset();
    mBaker.target = nullptr;
    mWorldGenBaker.reset();
    mWorldGen = nullptr;
    mWiring.Clear();
    mPackSaver.reset();
    mApi.reset();
    if (mHealth) Dia::Observation::Health::HealthRegistry::Instance().Unregister(mHealth.get());
    mHealth.reset();
    mMetrics.reset();
    mFiles.SetLocator(nullptr);
    mLocator.reset();
    mHint.reset();
    mStartState.reset();
    mPacks.reset();
    mLoader.reset();
    mEvents.reset();
    mWorldGenSignal = nullptr;
    mTerrainSignal.reset();
    return Dia::ApplicationFlow::StopResult::kDone;
}

Dia::ApplicationFlow::Module* HexWorldAssetBundleModule::FindActiveModule(const Dia::Core::StringCRC& id) const
{
    Dia::ApplicationFlow::ProcessingUnit* pu = GetProcessingUnit();
    Dia::ApplicationFlow::Module* found = pu != nullptr ? pu->FindModule(id) : nullptr;
    return (found != nullptr && found->GetState() == Dia::ApplicationFlow::ModuleState::kActive) ? found : nullptr;
}

void HexWorldAssetBundleModule::SyncParticipants()
{
    DIA_PROFILE_SCOPE("HexWorldAssetBundleModule::SyncParticipants", ::Dia::Observation::Profile::Category::kNone);
    const ParticipantWiring::Resolver resolver = [this](const std::string& moduleName) -> IWorldAssetParticipantProvider* {
        return ParticipantProviderOf(FindActiveModule(Dia::Core::StringCRC(moduleName.c_str())));
    };
    WorldGenerationModule* wg = AsWorldGeneration(FindActiveModule(WorldGenerationModule::kTypeId));   // no RTTI in CoW.exe
    const bool wiringCurrent = mWiringLogged && mWiring.IsCurrent(mConfig, resolver);
    if (wiringCurrent && wg == mWorldGen) return;

    // A load past Prepare holds the old participants in its plan: it cannot finish against a different set.
    if (mLoader && mLoader->IsLoading() && mLoader->State() != BundleLoadState::Prepare)
        mLoader->Cancel("world participants changed during the load (stage change)");

    if (!wiringCurrent)
    {
        mWiring.Register(mConfig, resolver);
        std::string present, absent;
        for (const std::string& k : mWiring.PresentKinds()) present += (present.empty() ? "" : ", ") + k;
        for (const std::string& k : mWiring.AbsentKinds()) absent += (absent.empty() ? "" : ", ") + k;
        DIA_LOG_INFO("WAS", "WAS: participants: [%s], absent: [%s]", present.c_str(), absent.c_str());
        mWiringLogged = true;
    }

    if (wg != mWorldGen)
    {
        mWorldGen = wg;
        mBaker.target = nullptr;
        mWorldGenBaker.reset();
        if (wg != nullptr)
        {
            mWorldGenBaker.reset(new WorldGenTerrainBaker(*wg));
            SetTerrainBaker(mWorldGenBaker.get());
        }
        if (mWorldGenSignal != nullptr) mWorldGenSignal->SetModule(wg);
        DIA_LOG_INFO("WAS", "WAS: World Generation %s; terrain.bake %s", wg != nullptr ? "active" : "not active",
                     wg != nullptr ? "available" : "unavailable");
    }
}

bool HexWorldAssetBundleModule::SetWorldValidated(const std::string& relPath, bool ok, std::string* error)
{
    const std::string source = (mLocator && mLocator->HasSource()) ? mLocator->SourceRoot() : std::string();
    const WorldValidatedResult r = CoW::SetWorldValidated(source, relPath, ok, RealCatalogueFileSystem(), &mSaveCounters);
    if (!r.ok)
    {
        if (error) *error = r.error;
        return false;
    }
    return true;
}

} // namespace CoW

namespace { using HexWorldAssetBundleModule_ = CoW::HexWorldAssetBundleModule; }
DIA_MODULE(HexWorldAssetBundleModule_);
DIA_DESCRIBE(HexWorldAssetBundleModule_::kTypeId, "HexWorldAssetBundle module");
