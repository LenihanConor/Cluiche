#include "Modules/WorldGen/WorldGenTerrainBaker.h"   // first: RandomStream.h must precede windows.h (min/max macros)
#include "Modules/HexWorldAssetBundle/HexWorldAssetBundleModule.h"

#include <DiaApplicationFlow/ProcessingUnit.h>
#include <DiaApplicationFlow/RegistrationMacrosV2.h>
#include <DiaApplicationFlow/IApplicationControl.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Health/HealthRegistry.h>
#include <DiaObservation/Trace/DiaTrace.h>

#include <Modules/HexWorldAssetBundle/WorldValidatedFlag.h>

#include <chrono>

namespace CoW {

const Dia::Core::StringCRC HexWorldAssetBundleModule::kTypeId("HexWorldAssetBundleModule");

namespace {

// Until the terrain participant exists nothing can finish a terrain step, so a terrain load fails fast.
class NoTerrainSignal : public ITerrainLoadSignal
{
public:
    Result Poll() override { return Result::Failed; }
    uint32_t WorldRevision() const override { return 0; }
};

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

} // namespace

HexWorldAssetBundleModule::HexWorldAssetBundleModule(const Dia::Core::StringCRC& instanceId)
    : SimModule(instanceId)
{
}

HexWorldAssetBundleModule::~HexWorldAssetBundleModule()
{
    mCommands.reset();   // unregisters before the managers it points at go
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
    // Participants are found by module name through the processing unit; a module that is not in the stage means no
    // participant for that kind, and the module still starts.
    mWiring.Register(mConfig, [this](const std::string& moduleName) -> IWorldAssetParticipantProvider* {
        Dia::ApplicationFlow::ProcessingUnit* pu = GetProcessingUnit();
        if (pu == nullptr) { return nullptr; }
        Dia::ApplicationFlow::Module* found = pu->FindModule(Dia::Core::StringCRC(moduleName.c_str()));
        if (found == nullptr || found->GetState() != Dia::ApplicationFlow::ModuleState::kActive) { return nullptr; }
        return dynamic_cast<IWorldAssetParticipantProvider*>(found);
    });
    for (const std::string& kind : mWiring.AbsentKinds())
    {
        DIA_LOG_INFO("WAS", "WAS: no participant for kind '%s'", kind.c_str());
    }

    // World Generation's bake seam: found by module name like a participant; absent means terrain.bake stays unavailable.
    mBaker.target = nullptr;
    mWorldGenBaker.reset();
    {
        Dia::ApplicationFlow::ProcessingUnit* pu = GetProcessingUnit();
        Dia::ApplicationFlow::Module* found = pu != nullptr ? pu->FindModule(WorldGenerationModule::kTypeId) : nullptr;
        WorldGenerationModule* wg = (found != nullptr && found->GetState() == Dia::ApplicationFlow::ModuleState::kActive)
            ? dynamic_cast<WorldGenerationModule*>(found) : nullptr;
        if (wg != nullptr)
        {
            mWorldGenBaker.reset(new WorldGenTerrainBaker(*wg));
            SetTerrainBaker(mWorldGenBaker.get());
        }
        else
        {
            DIA_LOG_INFO("WAS", "WAS: no active WorldGenerationModule; terrain.bake is unavailable");
        }
    }

    mTerrainSignal.reset(new NoTerrainSignal());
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
    return Dia::ApplicationFlow::StartResult::kReady;
}

void HexWorldAssetBundleModule::DoUpdate(const Dia::SimTime::SimTimeContext& ctx)
{
    DIA_TRACE_ZONE("HexWorldAssetBundleModule::DoUpdate", Dia::Observation::Trace::Category::kNone);
    if (mLoader) mLoader->Update();
    if (mLoadSync) mLoadSync->Update();
    if (mMetrics) mMetrics->Publish();
}

Dia::ApplicationFlow::StopResult HexWorldAssetBundleModule::DoStop()
{
    mCommands.reset();
    mLoadSync.reset();
    mPreview.reset();
    mDefaultSetter.reset();
    mBundleSaver.reset();
    mStartStateSaver.reset();
    mTerrainSaver.reset();
    mBaker.target = nullptr;
    mWorldGenBaker.reset();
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
    return Dia::ApplicationFlow::StopResult::kDone;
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
