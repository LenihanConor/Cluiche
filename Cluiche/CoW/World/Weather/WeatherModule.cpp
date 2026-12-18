#include "World/Weather/WeatherModule.h"

#include <DiaApplicationFlow/RegistrationMacrosV2.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Trace/DiaTrace.h>
#include <World/Weather/WeatherMessages.h>
#include <Shared/CoWCalendar.h>
#include <World/Weather/WeatherTerrainBuilder.h>
#include <Shared/WorldSimNames.h>
#include <DraoiHexWorldWeather/WeatherPipeline.h>
#include <DiaCore/FilePath/PathStore.h>
#include <World/Weather/Debug/WeatherQueries.h>

#include <cstdio>
#include <fstream>
#include <sstream>

namespace CoW {

// The production seams over WorldGenerationModule: the world read (copied into a WeatherTerrain, never retained) and
// the generation hold.
// The shared step launcher, fetched fresh on every call (the module may swap it while idle).
class WeatherModule::LauncherAdapter : public Weather::ILauncherSource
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

class WeatherModule::WorldGenAdapter : public Weather::IWeatherWorldSource, public WorldStep::IGenerationHold
{
public:
    explicit WorldGenAdapter(WorldGenerationModule& worldGen) : mWorldGen(worldGen) {}

    bool GetWorld(WorldStep::WorldView& view, Draoi::HexWorld::Weather::WeatherTerrain& terrain) override
    {
        const Draoi::HexWorld::WorldStructure* world = mWorldGen.GetCurrentWorld();
        // A newer world than the announced one exists: its own event follows, so skip this one.
        if (world == nullptr || mWorldGen.GetWorldRevision() != view.revision) { return false; }
        if (!Weather::BuildWeatherTerrain(*world, terrain)) { return false; }
        view.present = true;
        view.width = terrain.width;
        view.height = terrain.height;
        view.seed = world->provenance.seed;   // the seeded climate start reads it
        view.regionOfCell.clear();             // REGIONS climate cycles read the S-1 region map
        const Draoi::HexWorld::Cell* cells = world->Cells();
        const int count = world->CellCount();
        view.regionOfCell.reserve(count > 0 ? static_cast<size_t>(count) : 0);
        for (int i = 0; i < count; ++i) { view.regionOfCell.push_back(cells[i].region); }
        return true;
    }
    void Hold() override { mWorldGen.HoldGeneration(); }
    void Release() override { mWorldGen.ReleaseGeneration(); }

private:
    WorldGenerationModule& mWorldGen;
};

namespace {

// Registration surface over the SimQueryHostModule, so every name is also announced to the Main-side DebugServer.
class SimQueryModuleAdapter : public Debug::ISimCommandHost
{
public:
    explicit SimQueryModuleAdapter(Cluiche::AppFlow::SimQueryHostModule& host) : mHost(host) {}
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

// `ref` is a catalogue alias (registered by AssetServiceModule::DoStart, after every OnConfigure) or a literal path.
// The one sanctioned PathStore read, same precedent as WorldGenerationModule's rules sidecar. Resolved at read time.
std::string ResolveRef(const std::string& ref)
{
    const Dia::Core::Path::Alias alias(ref.c_str());
    if (Dia::Core::PathStore::IsPathAliasRegistered(alias))
        return Dia::Core::PathStore::ResolvePathToCString(alias);
    return ref;
}

bool ReadRef(const std::string& ref, std::string& text, std::string& error)
{
    const std::string path = ResolveRef(ref);
    std::ifstream in(path, std::ios::binary);
    if (!in.good())
    {
        error = "cannot read " + path + " ('" + ref + "')";
        return false;
    }
    std::stringstream ss;
    ss << in.rdbuf();
    text = ss.str();
    return true;
}

class RefSidecarSource : public Weather::IWeatherSidecarSource
{
public:
    explicit RefSidecarSource(const std::string& ref) : mRef(ref) {}
    bool Read(std::string& text, std::string& error) override { return ReadRef(mRef, text, error); }
private:
    std::string mRef;
};

} // namespace

const Dia::Core::StringCRC WeatherModule::kTypeId("WeatherModule");

WeatherModule::WeatherModule(const Dia::Core::StringCRC& instanceId)
    : SimModule(instanceId)
{
    mSaveParticipant = std::make_unique<Weather::WeatherSaveParticipant>(mStage);
    mPreviewSource.Bind(&mStage.GetInfluenceBook(), 0, 0);
    mPreview.SetLog(&mPreviewLog);
    mCommands.SetRecordSpecSource([this]() { return mSaveParticipant->Spec(); });
    mCommands.SetLayersRegisteredSource([this]() { return mLayers.IsRegistered(); });
#ifdef DIA_DEBUG
    // The card's toggle reaches the overlay through the domain's command handler (SimPU, via the relay adapter).
    mDebugDomain.SetOverlayHandler([this](bool enabled) { mOverlay.SetEnabled(enabled); });
    RefreshDebugStats();
#endif
}

WeatherModule::~WeatherModule() {}

const Draoi::HexWorld::Weather::IInfluencePreviewSource& WeatherModule::GetInfluencePreviewSource()
{
    const WorldStep::WorldView& world = mStage.GetWorld();
    if (world.present) { mPreviewSource.SetGrid(world.width, world.height); }
    else { mPreviewSource.SetGrid(0, 0); }
    return mPreviewSource;
}

void WeatherModule::BindSmoothing(const Draoi::HexWorld::Weather::WeatherSimulation& sim)
{
    Draoi::HexWorld::Weather::WeatherParameters params;
    mStage.SnapshotParameters(params);   // the latched values: the sim's snow threshold and the preview fade length
    mSmoothed.BindFields(sim.GetPreviousSnapshot(), sim.Fields(), params.snowThreshold, sim.GetCommittedDay());
    if (mPreview.GetCellCount() != sim.Fields().CellCount()) { mPreview.Reset(sim.Fields().CellCount()); }
    mPreview.SetCatalogue(&mStage.GetInfluenceCatalogue());
    mPreview.SetFadeInDays(params.influencePreviewFadeDays);
    mBoundSim = &sim;
    mBoundCommit = mStage.CommitCount();
    mBoundLoad = mStage.LoadCount();
    mBoundRevision = mStage.GetWorld().revision;
    mLateWarned = false;
}

void WeatherModule::WriteWorldSummaries(const Draoi::HexWorld::Weather::WeatherSimulation& sim)
{
    if (mWorldStep == nullptr)
    {
        if (!mNoBoardLogged)
        {
            mNoBoardLogged = true;
            DIA_LOG_INFO(Weather::kLogChannel, "WTH: no world blackboard (no WorldStepModule), world summaries not written");
        }
        return;
    }
    Dia::Blackboard::Blackboard& board = mWorldStep->GetWorldBoard();
    const uint64_t day = sim.GetCommittedDay();
    const int32_t season = static_cast<int32_t>(SeasonOf(day) % kSeasonsPerYear);
    float phase = 0.0f;
    const Draoi::HexWorld::Weather::ClimateCycles& climate = mStage.GetClimate();
    for (uint32_t i = 0; i < climate.GetCycleCount(); ++i)
    {
        if (climate.GetPhaseState(i).enabled) { phase = static_cast<float>(climate.PhaseAt(i, day)); break; }
    }
    const int32_t droughtRegions = static_cast<int32_t>(mHistoryEvents.ActiveDroughtRegions());

    if (!board.Has(WeatherBoardKeys::kSeason)) { board.Register<int32_t>(WeatherBoardKeys::kSeason); }
    if (!board.Has(WeatherBoardKeys::kClimatePhase)) { board.Register<float>(WeatherBoardKeys::kClimatePhase); }
    if (!board.Has(WeatherBoardKeys::kDrought)) { board.Register<bool>(WeatherBoardKeys::kDrought); }
    if (!board.Has(WeatherBoardKeys::kDroughtRegions)) { board.Register<int32_t>(WeatherBoardKeys::kDroughtRegions); }
    board.Set<int32_t>(WeatherBoardKeys::kSeason, season);
    board.Set<float>(WeatherBoardKeys::kClimatePhase, phase);
    board.Set<bool>(WeatherBoardKeys::kDrought, droughtRegions > 0);
    board.Set<int32_t>(WeatherBoardKeys::kDroughtRegions, droughtRegions);
}

void WeatherModule::ClearWorldSummaries()
{
    if (mWorldStep == nullptr) { return; }
    Dia::Blackboard::Blackboard& board = mWorldStep->GetWorldBoard();
    const Dia::Core::StringCRC keys[4] = { WeatherBoardKeys::kSeason, WeatherBoardKeys::kClimatePhase, WeatherBoardKeys::kDrought,
                                           WeatherBoardKeys::kDroughtRegions };
    for (const Dia::Core::StringCRC& key : keys)
    {
        if (board.Has(key)) { board.Unregister(key); }
    }
}

void WeatherModule::UnbindSmoothing()
{
    mSmoothed = Draoi::HexWorld::Weather::SmoothedWeather();
    mPreview.Clear();
    mBoundSim = nullptr;
    mBoundCommit = 0;
    mBoundLoad = mStage.LoadCount();
    mBoundRevision = 0;
    mLastT = 0.0f;
    mLateWarned = false;
}

void WeatherModule::SyncSmoothing()
{
    const Draoi::HexWorld::Weather::WeatherSimulation* sim = mStage.CommittedSim();
    if (sim == nullptr)
    {
        if (mBoundSim != nullptr) { UnbindSmoothing(); }
        return;
    }
    const uint32_t load = mStage.LoadCount();
    const uint32_t revision = mStage.GetWorld().revision;
    if (sim == mBoundSim && mStage.CommitCount() == mBoundCommit && load == mBoundLoad && revision == mBoundRevision) { return; }
    if (load != mBoundLoad || (mBoundSim != nullptr && revision != mBoundRevision)) { mPreview.Clear(); }   // a load or a new world
    BindSmoothing(*sim);
}

void WeatherModule::PreviewLog::Warning(const char* message) { DIA_LOG_WARNING(Weather::kLogChannel, "WTH: %s", message); }
void WeatherModule::PreviewLog::Info(const char* message) { DIA_LOG_INFO(Weather::kLogChannel, "WTH: %s", message); }

void WeatherModule::UpdatePreview(uint64_t day, float dayFraction)
{
    if (!mSmoothed.IsBound()) { return; }
    const float t = mSmoothed.WeekFraction(day, dayFraction);
    mLastT = t;
    // A late commit: the day is more than a day past the end of the blend week, so t was clamped to 1. Once per commit.
    const double frac = dayFraction < 0.0f ? 0.0 : (dayFraction > 1.0f ? 1.0 : static_cast<double>(dayFraction));
    const double overrun = (static_cast<double>(day) - static_cast<double>(mSmoothed.GetCommitDay()) + frac) - Draoi::HexWorld::Weather::kSmoothWeekDays;
    if (overrun > 1.0 && !mLateWarned)
    {
        mLateWarned = true;
        DIA_LOG_WARNING(Weather::kLogChannel, "WTH: smoothing t clamped by %.1f days (late commit, commit day %u, day %u)",
                        overrun, static_cast<unsigned>(mSmoothed.GetCommitDay()), static_cast<unsigned>(day));
    }
    mPreview.Update(GetInfluencePreviewSource(), day, dayFraction, t);
}

WeatherModule::SmoothingStats WeatherModule::GetSmoothingStats() const
{
    SmoothingStats stats;
    if (!mSmoothed.IsBound()) { return stats; }
    stats.commitDay = mSmoothed.GetCommitDay();
    stats.t = mLastT;
    stats.previewCount = mPreview.GetActiveCount();
    return stats;
}

Dia::Core::StringCRC WeatherModule::StageId() const
{
    return Dia::Core::StringCRC(World::StageId(World::kWeather).c_str());
}

void WeatherModule::OnConfigure(const char* configJson)
{
    mConfigOk = true;
    mConfigErrorKey.clear();
    mConfigErrorReason.clear();
    mConfigPacks.clear();
    mClimateConfig = Draoi::HexWorld::Weather::ClimateConfig();
    mStage.SetClimateConfig(mClimateConfig);
    mSidecarGiven = false;
    mDevReloadGiven = false;
    mSidecarRef = "json.weather_parameters_schema";
    mSpinupWeeks = Weather::kDefaultSpinupWeeks;
    mOverlayConfig = Weather::WindOverlayConfig();
    mOverlayConfigValid = true;

    auto fail = [this](const char* key, const char* reason) {
        mConfigOk = false;
        mConfigErrorKey = key;
        mConfigErrorReason = reason;
        DIA_LOG_ERROR(Weather::kLogChannel, "WTH: WeatherModule config error at '%s': %s; the module will not start", key, reason);
    };

    if (configJson == nullptr || configJson[0] == '\0') { mStage.SetSpinupWeeks(mSpinupWeeks); return; }
    Json::Value root;
    Json::Reader reader;
    if (!reader.parse(configJson, root) || !root.isObject()) { fail("config", "not a JSON object"); return; }

    if (root.isMember("wind_overlay"))
    {
        // An invalid overlay block never stops the module: Warning naming the key, defaults used.
        Weather::WindOverlayConfig parsed;
        Weather::ConfigError err;
        if (Weather::ValidateWindOverlayConfig(root["wind_overlay"], parsed, err))
        {
            mOverlayConfig = parsed;
        }
        else
        {
            mOverlayConfigValid = false;
            DIA_LOG_WARNING(Weather::kLogChannel, "WTH: wind_overlay config invalid at '%s': %s; using the defaults",
                            err.key.AsCStr(), err.message.AsCStr());
        }
    }
    if (root.isMember("spinup_weeks"))
    {
        const Json::Value& v = root["spinup_weeks"];
        const bool numeric = v.isNumeric();
        const double d = numeric ? v.asDouble() : 0.0;
        if (!numeric || d < 0.0 || d > 520.0 || d != static_cast<double>(static_cast<long long>(d)))
        {
            fail("spinup_weeks", "must be an integer in [0, 520]");
            return;
        }
        mSpinupWeeks = static_cast<uint32_t>(d);
    }
    if (root.isMember("sidecar"))
    {
        if (!root["sidecar"].isString() || root["sidecar"].asString().empty())
        {
            fail("sidecar", "must be a non-empty string (catalogue alias or path)");
            return;
        }
        mSidecarRef = root["sidecar"].asString();
        mSidecarGiven = true;
    }
    if (root.isMember("dev_reload"))
    {
        if (!root["dev_reload"].isBool()) { fail("dev_reload", "must be a boolean"); return; }
        mDevReload = root["dev_reload"].asBool();
        mDevReloadGiven = true;
    }
    if (root.isMember("packs"))
    {
        const Json::Value& packs = root["packs"];
        if (!packs.isArray()) { fail("packs", "must be an array"); return; }
        for (Json::ArrayIndex i = 0; i < packs.size(); ++i)
        {
            if (!packs[i].isObject() && !(packs[i].isString() && !packs[i].asString().empty()))
            {
                fail("packs", "each pack must be an object or a non-empty alias/path string");
                return;
            }
            mConfigPacks.push_back(packs[i]);
        }
    }
    if (root.isMember("climate"))
    {
        // {"file": "...", "start": "warm" | "seeded" | {"<id>": <fraction>}}: an invalid block fails the config naming the key.
        Draoi::HexWorld::Weather::ClimateConfig parsed;
        Draoi::HexWorld::Weather::ClimateCycleError cerr;
        if (!Draoi::HexWorld::Weather::ParseClimateConfig(root["climate"], parsed, cerr))
        {
            const std::string key = cerr.path.AsCStr()[0] != '\0' ? cerr.path.AsCStr() : "climate";
            const std::string reason = cerr.reason.AsCStr();
            fail(key.c_str(), reason.c_str());
            return;
        }
        mClimateConfig = parsed;
        mStage.SetClimateConfig(mClimateConfig);
    }
    mStage.SetSpinupWeeks(mSpinupWeeks);
}

bool WeatherModule::BuildActivePacks()
{
    mActivePacks = mPacks;
    for (const Json::Value& pack : mConfigPacks)
    {
        if (pack.isObject()) { mActivePacks.push_back(pack); continue; }
        std::string text, error;
        Json::Value parsed;
        Json::Reader reader;
        if (!ReadRef(pack.asString(), text, error))
        {
            // error already set
        }
        else if (!reader.parse(text, parsed) || !parsed.isObject())
        {
            error = "pack '" + pack.asString() + "' is not a JSON object";
        }
        if (!error.empty())
        {
            DIA_LOG_ERROR(Weather::kLogChannel, "WTH: WeatherModule parameter pack failed: %s; stage is Failing", error.c_str());
            mStage.FailStage("packs", static_cast<uint32_t>(Weather::CauseCode::kParameterFault));
            return false;
        }
        mActivePacks.push_back(parsed);
    }
    return true;
}

Draoi::HexWorld::AssetBundle::IWorldAssetParticipant* WeatherModule::GetParticipant(Dia::Core::StringCRC kind)
{
    return kind == mPackParticipant.Kind() ? &mPackParticipant : nullptr;
}

Dia::ApplicationFlow::StartResult WeatherModule::DoStart()
{
    using Dia::ApplicationFlow::StartResult;
    DIA_TRACE_ZONE("WeatherModule::DoStart", Dia::Observation::Trace::Category::kNone);

    if (!mConfigOk)
    {
        DIA_LOG_ERROR(Weather::kLogChannel, "WTH: WeatherModule not starting, config error at '%s': %s",
                      mConfigErrorKey.c_str(), mConfigErrorReason.c_str());
        return StartResult::kFailed;
    }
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
        mAdapter = std::make_unique<WorldGenAdapter>(*worldGen);
        mStage.SetWorldSource(mAdapter.get());
        mStage.SetGenerationHold(mAdapter.get());
    }
    if (worldStep == nullptr)
        return StartResult::kLoading;

    // The production sidecar source, created from config unless a source was injected. A test-hosts run without an
    // explicit `sidecar` keeps the parameters the stage was handed.
    if (mSidecarSource == nullptr && (!mUseTestHosts || mSidecarGiven))
    {
        mOwnedSource = std::make_unique<RefSidecarSource>(mSidecarRef);
        mSidecarSource = mOwnedSource.get();
    }
    if (mSidecarSource != nullptr)
    {
        DIA_LOG_INFO(Weather::kLogChannel, "WTH: WeatherModule parameter source '%s', %u config pack(s), spin-up %u weeks",
                     mOwnedSource ? mSidecarRef.c_str() : "<injected>", static_cast<unsigned>(mConfigPacks.size()),
                     static_cast<unsigned>(mSpinupWeeks));
    }
    mStage.Start();   // takes the generation hold
    if (!mUseTestHosts)
    {
        // Spin-up runs through the DeferredStep launcher (the same strict worker cap as the weekly step) when
        // DeferredStepModule resolves; otherwise on the JobSystemService pool (tag: the 'world' channel); with no pool
        // either, or a refusing one, the stage runs it inline with one Warning.
        if (mDeferredRef.Get() != nullptr)
        {
            mLauncherAdapter = std::make_unique<LauncherAdapter>(mDeferredRef);
            mStage.SetLauncherSource(mLauncherAdapter.get());
            mStage.SetLaunchMode(Weather::WeatherStage::LaunchMode::kCappedLauncher);
        }
        else
        {
            mStage.SetLaunchMode(Weather::WeatherStage::LaunchMode::kJobSystem);
        }
        mStage.SetJobSubmitter([this](std::function<void()> fn) {
            if (!mJobsReader.IsConnected() || !mJobsReader.IsAvailable()) { return false; }
            Dia::Threading::JobTag tag;
            tag.owner = WorldStepModule::kChannelId.Value();
            tag.tag = Dia::Core::StringCRC("weather").Value();
            return mJobsReader.Get().TrySubmit(std::move(fn), tag).IsValid();
        });
    }
    StartSidecarWatch();
    if (!mUseTestHosts && mWorldGen != nullptr && mWorldGen->AreBiomesLoaded())
        mStage.SetRegistry(&mWorldGen->GetBiomeRegistry());
    TryLoadInfluenceKinds();
    TryLoadClimateCycles();
    TryLoadParameters();
    if (!worldStep->RegisterStage(StageId(), mStage))
    {
        DIA_LOG_ERROR(Weather::kLogChannel, "WeatherModule: WorldStepModule refused stage id '%s'",
                      World::StageId(World::kWeather).c_str());
        mStage.Stop();
        return StartResult::kFailed;
    }
    mWorldStep = worldStep;
#ifdef DIA_DEBUG
    if (!mSlackProvider)
    {
        mSlackProvider = [worldStep]() { return worldStep->LastSlackDays(); };   // read from the coordinator, never recomputed
        mSlackFromWorldStep = true;
    }
#endif
    mRegistered = true;
    RegisterSaveParticipant(mUseTestHosts ? mTestHosts.saveLoad : mSaveLoadRef.Get());
    TryConfigureSaveSchema();

    if (bus != nullptr)
    {
        bus->RegisterType<WorldGenerationComplete, 4>();
        bus->RegisterType<WorldGenerationFailed, 4>();
        bus->RegisterType<WeatherUpdated, 4>();
        mStage.SetPublishSeam([bus](uint64_t week, Draoi::HexWorld::Weather::Season season) {
            WeatherUpdated msg;
            msg.week = week;
            msg.season = season;
            bus->Broadcast(msg);
        });
        mSubscriptions[0] = bus->Subscribe<WorldGenerationComplete>(
            GetInstanceId(), [this](const WorldGenerationComplete& msg) { OnWorldComplete(msg); });
        mSubscriptions[1] = bus->Subscribe<WorldGenerationFailed>(
            GetInstanceId(), [this](const WorldGenerationFailed&) { OnWorldFailed(); });
        if (!mSubscriptions[0].IsValid() || !mSubscriptions[1].IsValid())
        {
            DIA_LOG_ERROR(Weather::kLogChannel, "WeatherModule: a bus subscription failed (handler pool full?)");
        }
    }
    mStage.SetCommitObserver([this](const Draoi::HexWorld::Weather::WeatherSimulation& sim, uint64_t week) {
        BindSmoothing(sim);   // the smoothing views follow the commit rotation (Feature 9)
        mHistoryEvents.OnCommit(WeatherDebug::WeatherCommitView::FromSim(sim, week, mStage.StateReplaceCount()));
        mMetrics.Record(sim.GetGridTotals(), mHistoryEvents.LastTracksDropped());
        WriteWorldSummaries(sim);   // committed-week values (A4 amendment 5), after the drought evaluation
        mMetrics.RecordPreview(mPreview.GetActiveCount());   // once per applied step
        mMetrics.RecordInfluences(
            mStage.InfluenceCount(), mStage.InfluencesRejectedCount(),
            static_cast<double>(sim.GetLastProfile().wallMicros[Draoi::HexWorld::Weather::kProfileIndex(Draoi::HexWorld::Weather::PassId::Influence)]) / 1000.0);
#ifdef DIA_DEBUG
        RefreshDebugStats();   // once per applied commit: the card renders from this copy only
#endif
    });
    mStage.NotifySubscribed();   // generation may now announce worlds: we are listening
    if (mWorldGen != nullptr && mWorldGen->GetWorldRevision() > 0)
    {
        // A world already exists (imported before we started): ingest it now.
        if (mWorldGen->AreBiomesLoaded()) { mStage.SetRegistry(&mWorldGen->GetBiomeRegistry()); }
        TryLoadParameters();
        RebuildCellFields();
        RefreshRegionIds();
        mHistoryEvents.ResetWorld();
        mStage.OnWorldComplete(mWorldGen->GetWorldRevision());
        mLayersPending = true;
        mCommandsPending = true;
        TryRegisterLayers();
        TryRegisterCommands();
    }
    DIA_LOG_INFO(Weather::kLogChannel, "WeatherModule: stage '%s' registered", World::StageId(World::kWeather).c_str());
#ifdef DIA_DEBUG
    RefreshDebugStats();
#endif
    return StartResult::kReady;
}

// Dev builds (not COW_SHIPPING_BUILD, the ParamCommandHelper precedent), or config `dev_reload`: watch the configured
// sidecar file; a change queues a Reload, which still applies at Capture. Test-host runs watch only when asked.
void WeatherModule::StartSidecarWatch()
{
    bool enable = mDevReloadGiven ? mDevReload : false;
#ifndef COW_SHIPPING_BUILD
    if (!mDevReloadGiven && !mUseTestHosts) { enable = true; }
#endif
    mWatcher.Stop();
    if (!enable) { return; }

    // The kinds files: explicit paths (SetInfluenceKindPaths), else the catalogue aliases outside test-hosts runs. No
    // resolvable path means no watch.
    std::string kindsPaths[2] = { mKindsDataPath, mKindsSidecarPath };
    if (!mUseTestHosts)
    {
        const char* aliases[2] = { "json.influence_kinds", "json.influence_kinds_schema" };
        for (int i = 0; i < 2; ++i)
        {
            if (kindsPaths[i].empty() && Dia::Core::PathStore::IsPathAliasRegistered(Dia::Core::Path::Alias(aliases[i])))
                kindsPaths[i] = ResolveRef(aliases[i]);
        }
    }
    // The climate cycle files: same rules (explicit paths, else the aliases outside test-hosts runs when the config has the block).
    std::string climatePaths[2] = { mClimateDataPath, mClimateSidecarPath };
    if (!mUseTestHosts && mClimateConfig.present)
    {
        const std::string dataRef = mClimateConfig.file.AsCStr()[0] != '\0' ? std::string(mClimateConfig.file.AsCStr()) : std::string("json.climate_cycles");
        const std::string refs[2] = { dataRef, "json.climate_cycles_schema" };
        for (int i = 0; i < 2; ++i)
        {
            if (climatePaths[i].empty()) { climatePaths[i] = ResolveRef(refs[i]); }
        }
    }
    if (!mOwnedSource && kindsPaths[0].empty() && kindsPaths[1].empty() && climatePaths[0].empty() && climatePaths[1].empty()) { return; }
    mWatcher.Start();
    if (mOwnedSource)
    {
        const std::string path = ResolveRef(mSidecarRef);
        mWatcher.Watch(path.c_str(), [this](const char* changed, Dia::Core::FileWatchEvent) {
            DIA_LOG_INFO(Weather::kLogChannel, "WTH: sidecar '%s' changed, reload queued", changed);
            mStage.QueueReload();
        });
    }
    for (const std::string& kindsPath : kindsPaths)
    {
        if (kindsPath.empty()) { continue; }
        mWatcher.Watch(kindsPath.c_str(), [this](const char* changed, Dia::Core::FileWatchEvent) {
            DIA_LOG_INFO(Weather::kLogChannel, "WTH: influence kinds file '%s' changed, reload queued", changed);
            mStage.QueueReloadInfluenceKinds();
        });
    }
    for (const std::string& climatePath : climatePaths)
    {
        if (climatePath.empty()) { continue; }
        mWatcher.Watch(climatePath.c_str(), [this](const char* changed, Dia::Core::FileWatchEvent) {
            DIA_LOG_INFO(Weather::kLogChannel, "WTH: climate cycles file '%s' changed, reload queued", changed);
            mStage.QueueReloadClimateCycles();
        });
    }
}

// Registers cow.weather with SaveLoadModule (soft: no SaveLoadModule means no registration and the module still runs).
// Registered after GameSpeed and RandomStreams (their DoStart runs first) and before DeferredStep's participant, which
// attaches on its first DoUpdate. S-1 has no participant, so there is nothing to order against.
void WeatherModule::RegisterSaveParticipant(SaveLoadModule* saveLoad)
{
    if (saveLoad == nullptr || mSaveLoad != nullptr) { return; }
    if (saveLoad->RegisterParticipant(Dia::Core::StringCRC(World::SaveId(World::kWeather).c_str()), mSaveParticipant.get()))
    {
        mSaveLoad = saveLoad;
        DIA_LOG_INFO(Weather::kLogChannel, "WTH: save participant '%s' registered", World::SaveId(World::kWeather).c_str());
    }
    else
    {
        DIA_LOG_ERROR(Weather::kLogChannel, "WTH: save participant '%s' could not be registered", World::SaveId(World::kWeather).c_str());
    }
}

void WeatherModule::UnregisterSaveParticipant()
{
    if (mSaveLoad != nullptr)
        mSaveLoad->UnregisterParticipant(Dia::Core::StringCRC(World::SaveId(World::kWeather).c_str()));
    mSaveLoad = nullptr;
}

// Hands the sidecar schema (ValueSchemaService stream, or the injected registry) to the save participant. Until it
// succeeds the participant's Validate accepts only a ready:false record and logs the rejection. One attempt per start
// once a source exists; a failure is logged once.
void WeatherModule::TryConfigureSaveSchema()
{
    if (mSchemaAttempted || mSaveParticipant->IsConfigured()) { return; }
    Draoi::HexWorld::SaveError err;
    bool ok = false;
    if (mUseTestHosts)
    {
        if (mTestHosts.schema == nullptr) { return; }
        mSchemaAttempted = true;
        ok = mSaveParticipant->ConfigureSchema(*mTestHosts.schema, err);
    }
    else
    {
        if (!mSchemaReader.IsConnected() || !mSchemaReader.IsAvailable()) { return; }
        mSchemaAttempted = true;
        ok = mSaveParticipant->ConfigureSchema(mSchemaReader.Get(), err);
    }
    if (!ok)
    {
        DIA_LOG_WARNING(Weather::kLogChannel, "WTH: weather save schema not configured (field '%s'); only a ready:false record will load",
                        err.field.AsCStr());
    }
}

void WeatherModule::DoUpdate(const Dia::SimTime::SimTimeContext&)
{
    TryConfigureSaveSchema();
    mWatcher.Update();
    mStage.Update();
    SyncSmoothing();
    TryRegisterLayers();
    TryRegisterCommands();
#ifdef DIA_DEBUG
    // The schema service stream publishes after start: hand it to the overlay when it appears (ramp resolves at next draw).
    if (!mUseTestHosts && mOverlay.IsRegistered() && mSchemaReader.IsConnected() && mSchemaReader.IsAvailable())
        mOverlay.SetSchema(&mSchemaReader.Get());
#endif
}

void WeatherModule::OnWorldComplete(const WorldGenerationComplete& msg)
{
    if (mWorldGen != nullptr && mWorldGen->AreBiomesLoaded()) { mStage.SetRegistry(&mWorldGen->GetBiomeRegistry()); }
    TryLoadParameters();
    RebuildCellFields();
    RefreshRegionIds();
    mHistoryEvents.ResetWorld();
    UnbindSmoothing();   // the new world's sim binds when it exists
    ClearWorldSummaries();   // the old world's summaries are stale; the first applied step of the new world rewrites them
    mStage.OnWorldComplete(msg.worldRevision);   // may reset health, so register (and report Degraded) after it
    mLayersPending = true;
    mCommandsPending = true;
    TryRegisterLayers();
    TryRegisterCommands();
#ifdef DIA_DEBUG
    RefreshDebugStats();   // the world changed: the sim, parameter source and health may have too
#endif
}

// Per-cell region ids of the current world (one byte per cell, in cell order), for `find droughts`. Only when the
// module reads the world itself; a test-hosts run keeps whatever the test wired.
void WeatherModule::RefreshRegionIds()
{
    if (mWorldGen == nullptr) { return; }
    mRegionIds.clear();
    const Draoi::HexWorld::WorldStructure* world = mWorldGen->GetCurrentWorld();
    if (world != nullptr && world->CellCount() > 0)
    {
        const Draoi::HexWorld::Cell* cells = world->Cells();
        const int count = world->CellCount();
        mRegionIds.reserve(static_cast<size_t>(count));
        for (int i = 0; i < count; ++i) { mRegionIds.push_back(cells[i].region); }
    }
    mCommands.SetRegionIds(mRegionIds.empty() ? nullptr : mRegionIds.data());
    mHistoryEvents.SetRegionIds(mRegionIds.empty() ? nullptr : mRegionIds.data());
}

// Registers the seven cow.weather names once a world was announced and a SimQueryHost exists (DoUpdate retries until it
// does). All-or-nothing: a refusal leaves no name registered, logs one Error (the SimCommandSet's) and sets the stage
// Degraded naming the entry. Registered names are not re-registered per world (the handlers read the live stage), so a
// new world only retries a registration that failed.
void WeatherModule::TryRegisterCommands()
{
    if (!mCommandsPending) { return; }
    Debug::ISimCommandHost* host = nullptr;
    if (mUseTestHosts)
    {
        host = mTestHosts.commandHost;
    }
    else
    {
        Cluiche::AppFlow::SimQueryHostModule* queryHost = mSimQueryRef.Get();
        if (queryHost == nullptr) { return; }
        if (!mCommandHostAdapter) { mCommandHostAdapter = std::make_unique<SimQueryModuleAdapter>(*queryHost); }
        host = mCommandHostAdapter.get();
    }
    if (host == nullptr) { return; }
    mCommandsPending = false;
    if (!mCommands.IsRegistered())
    {
        if (mOwnedSource)
        {
            // save_defaults: the production sidecar read and write (the file the source reads).
            mCommands.SetSidecarIO(
                [this](std::string& text, std::string& path) {
                    path = ResolveRef(mSidecarRef);
                    std::string error;
                    return ReadRef(mSidecarRef, text, error);
                },
                [this](const std::string& text) {
                    std::ofstream out(ResolveRef(mSidecarRef), std::ios::binary | std::ios::trunc);
                    out << text;
                    return out.good();
                });
        }
        if (!mCommands.Register(*host))
        {
            mCommandsDegraded = true;
            mStage.ReportDegradedCause(mCommands.FailedEntry());
            return;
        }
    }
    if (mCommandsDegraded)
    {
        mCommandsDegraded = false;
        if (!mLayersDegraded) { mStage.ClearDegradedCause(); }
    }
#ifdef DIA_DEBUG
    RefreshDebugStats();
#endif
}

// The readers are stateless over the stage (they read committed arrays by cell index), so a rebuild is Clear + Register;
// until the stage has a sim they read 0. Reads are forbidden while the step runs (Debug assert).
void WeatherModule::RebuildCellFields()
{
    mCellFields.Clear();
    mCellFieldBinder.Register(mCellFields);
    mCellFields.SetReadsForbiddenFlag(mStage.StepRunningFlag());
}

// Registers the ten layers on the shared hex grid once a world was announced and the registry and grid exist (the
// registry stream publishes a few frames after start; DoUpdate retries). A non-Ok result logs an Error (in the
// registration) and sets the stage Degraded naming the layer.
void WeatherModule::TryRegisterLayers()
{
    if (!mLayersPending) { return; }
    if (mViewHosted) { mLayersPending = false; return; }   // the shared view registers them
    Dia::CellLayers::CellLayerRegistry* registry = nullptr;
    const Dia::Graphics::CellGridDesc* grid = nullptr;
    if (mUseTestHosts)
    {
        registry = mTestHosts.layerRegistry;
        grid = mTestHosts.layerGrid;
    }
    else
    {
        registry = mLayerRegistryReader.IsConnected() ? Dia::CellLayers::FindCellLayerRegistry(mLayerRegistryReader) : nullptr;
#ifdef DIA_DEBUG
        // The shared hex grid is a Debug-only S-1 facility (WorldGenerationModule::GetHexGrid); Release has no grid.
        const Draoi::HexWorld::WorldHexGrid* hex = mWorldGen != nullptr ? mWorldGen->GetHexGrid() : nullptr;
        grid = hex != nullptr ? &hex->Desc() : nullptr;
#endif
    }
    if (registry == nullptr || grid == nullptr) { return; }
    mLayersPending = false;
    const char* failed = nullptr;
    char overlayId[64];
    if (!mLayers.Register(*registry, grid, mLayerSource))
    {
        failed = mLayers.FailedLayerId();
    }
    else if (!mDetails.Register(*registry, grid))
    {
        failed = WeatherDebug::WeatherCellDetails::kProviderName;   // the registration logged the Error
    }
#ifdef DIA_DEBUG
    else
    {
        if (!mUseTestHosts && mSchemaReader.IsConnected() && mSchemaReader.IsAvailable())
            mOverlay.SetSchema(&mSchemaReader.Get());
        if (!mOverlay.Register(*registry, grid, mOverlayConfig))
        {
            std::snprintf(overlayId, sizeof(overlayId), "%s", World::LayerId(World::kWeather, "wind").c_str());
            failed = overlayId;
        }
    }
#endif
    (void)overlayId;
    if (failed == nullptr)
    {
        if (mLayersDegraded && !mCommandsDegraded) { mStage.ClearDegradedCause(); }
        mLayersDegraded = false;
    }
    else
    {
        mLayersDegraded = true;
        mStage.ReportDegradedCause(failed);
    }
#ifdef DIA_DEBUG
    RefreshDebugStats();
#endif
}

#ifdef DIA_DEBUG
// Rebuilds the debug card's stats copy (SimPU). The only reader of the stage/sim for the card: the domain renders from
// the copy alone. GatherMemoryInfo gives week, season, cell count, parameter source and baseline provider; the sim gives
// the grid totals and the last step's CPU time; the slack comes from the coordinator through the provider.
void WeatherModule::RefreshDebugStats()
{
    WeatherDebug::WeatherDebugStats s;
    const Weather::WeatherMemoryInfo info = Weather::GatherMemoryInfo(mStage, mLayers.IsRegistered());
    s.week = info.week;
    s.season = info.season;
    s.cellCount = info.cellCount;
    s.parameterSource = info.parameterSource;
    s.baselineProvider = info.baselineProvider;
    s.layersRegistered = info.layersRegistered;
    s.layerCount = (mViewHosted || mLayers.IsRegistered()) ? WeatherDebug::WeatherLayerRegistration::kLayerCount : 0u;
    s.commandCount = mCommands.IsRegistered() ? WeatherDebug::WeatherCommands::kCommandCount : 0u;
    s.worldBundle = mDebugWorldName;

    Draoi::HexWorld::Weather::WeatherParameters params;
    mStage.SnapshotParameters(params);
    s.stepBudgetMs = params.debugStepBudgetMs;

    if (const Draoi::HexWorld::Weather::WeatherSimulation* sim = mStage.CommittedSim())
    {
        const Draoi::HexWorld::Weather::WeatherGridTotals& totals = sim->GetGridTotals();
        s.committed = true;
        s.meanMoisture = totals.meanMoisture;
        s.totalSnowPack = totals.totalSnowPack;
        s.rainingCells = totals.rainingCellCount;
        s.lastStepMs = static_cast<double>(sim->GetLastProfile().totalCpuMicros) / 1000.0;

        // A new committed week: last week's totals become the previous ones and the step cost joins the history.
        if (info.week != mDebugLastWeek)
        {
            mDebugHasPrevious = mDebugHasLast;
            mDebugPrevMoisture = mDebugLastMoisture;
            mDebugPrevSnow = mDebugLastSnow;
            mDebugPrevRaining = mDebugLastRaining;
            mDebugHasLast = true;
            mDebugLastWeek = info.week;
            mDebugLastMoisture = s.meanMoisture;
            mDebugLastSnow = s.totalSnowPack;
            mDebugLastRaining = s.rainingCells;
            mDebugStepHistory.push_back(s.lastStepMs);
            if (mDebugStepHistory.size() > WeatherDebug::WeatherDebugStats::kStepHistory)
            {
                mDebugStepHistory.erase(mDebugStepHistory.begin());
            }
        }

        const Draoi::HexWorld::Weather::WeatherFields& fields = sim->Fields();
        for (uint32_t c = 0; c < fields.pressureAnomaly.Size(); ++c)
        {
            if (!s.lowKnown || fields.pressureAnomaly[c] < s.lowAnomaly)
            {
                s.lowKnown = true;
                s.lowAnomaly = fields.pressureAnomaly[c];
                s.lowCell = c;
            }
        }
        s.gridWidth = sim->Terrain().width;
        if (s.lowKnown)
        {
            const float depth = params.stormRainThreshold - s.lowAnomaly;
            s.lowRainBoost = 1.0f + (depth > 0.0f ? depth : 0.0f) * params.stormRainGain;
        }
    }
    s.hasPrevious = mDebugHasPrevious;
    s.prevMeanMoisture = mDebugPrevMoisture;
    s.prevTotalSnowPack = mDebugPrevSnow;
    s.prevRainingCells = mDebugPrevRaining;
    s.stepHistoryMs = mDebugStepHistory;

    Dia::Core::Containers::DynamicArray<Draoi::HexWorld::Weather::InfluenceInfo> influences;
    mStage.ListInfluences(influences);
    for (uint32_t i = 0; i < influences.Size(); ++i)
    {
        const Draoi::HexWorld::Weather::InfluenceInfo& in = influences[i];
        WeatherDebug::WeatherDebugInfluence row;
        row.id = in.id;
        row.kind = in.desc.kind.AsChar();
        row.source = in.desc.source.system.AsChar();
        row.strength = in.desc.strength;
        row.weeksApplied = in.weeksApplied;
        row.weeksRemaining = in.weeksRemaining;
        s.influences.push_back(row);
    }
    if (mSlackProvider)
    {
        s.slackKnown = true;
        s.slackDays = mSlackProvider();
    }
    s.overlayEnabled = mOverlay.IsEnabled();
    s.commandsRegistered = mCommands.IsRegistered();
    const Dia::Observation::Health::Health health = mStage.GetHealth();
    if (health.status != Dia::Observation::Health::HealthStatus::kOK)
    {
        const char* reason = health.reason.AsChar();
        s.degradedReason = (reason != nullptr && reason[0] != '\0') ? reason : "unhealthy";
        s.failing = health.status == Dia::Observation::Health::HealthStatus::kFailing;
    }
    mDebugDomain.SetStats(s);
}
#endif

// Loads the influence kinds file once per start: the injected sources, else (outside test-hosts runs) the catalogue aliases.
// A fault fails the stage (Failing, no fallback); the module itself still starts.
void WeatherModule::TryLoadInfluenceKinds()
{
    Weather::IWeatherSidecarSource* data = mKindsData;
    Weather::IWeatherSidecarSource* sidecar = mKindsSidecar;
    if (data == nullptr || sidecar == nullptr)
    {
        if (mUseTestHosts) { return; }
        // The stage keeps these pointers for later reloads, so they must outlive this call: module-owned, not stack locals.
        mKindsOwnedData = std::make_unique<RefSidecarSource>("json.influence_kinds");
        mKindsOwnedSidecar = std::make_unique<RefSidecarSource>("json.influence_kinds_schema");
        data = mKindsOwnedData.get();
        sidecar = mKindsOwnedSidecar.get();
    }
    mStage.LoadInfluenceKinds(*data, *sidecar, "influence_kinds.json");
}

// Loads the climate cycle file once per start: the injected sources, else (outside test-hosts runs, and only when the config has
// a `climate` block) the config file (or the alias json.climate_cycles) and json.climate_cycles_schema. A bad file fails the
// stage (Failing, no cycles); a missing one means no cycles. The module itself still starts.
void WeatherModule::TryLoadClimateCycles()
{
    Weather::IWeatherSidecarSource* data = mClimateData;
    Weather::IWeatherSidecarSource* sidecar = mClimateSidecar;
    std::string fileName = "climate_cycles.json";
    if (data == nullptr || sidecar == nullptr)
    {
        if (mUseTestHosts || !mClimateConfig.present) { return; }
        const std::string ref = mClimateConfig.file.AsCStr()[0] != '\0' ? std::string(mClimateConfig.file.AsCStr()) : std::string("json.climate_cycles");
        mClimateOwnedData = std::make_unique<RefSidecarSource>(ref);
        mClimateOwnedSidecar = std::make_unique<RefSidecarSource>("json.climate_cycles_schema");
        data = mClimateOwnedData.get();
        sidecar = mClimateOwnedSidecar.get();
        fileName = ref;
    }
    mStage.LoadClimateCycles(*data, *sidecar, fileName.c_str());
}

// Loads the sidecar once per start. Without a configured source the stage keeps the parameters it was handed (tests).
// A fault fails the stage (Failing naming the dotted key, never ready); the module itself still starts.
void WeatherModule::TryLoadParameters()
{
    if (mParamsAttempted || mSidecarSource == nullptr || !mStage.HasRegistry()) { return; }
    mParamsAttempted = true;
    if (!BuildActivePacks()) { return; }
    Weather::ParamError err;
    mStage.LoadParameters(*mSidecarSource, mActivePacks, err);
}

void WeatherModule::OnWorldFailed()
{
    UnbindSmoothing();
    ClearWorldSummaries();
    mStage.OnWorldFailed();
}

void WeatherModule::Unsubscribe()
{
    for (auto& handle : mSubscriptions)
        handle = Dia::MessageBus::BusSubscriptionHandle();
}

Dia::ApplicationFlow::StopResult WeatherModule::DoStop()
{
    DIA_TRACE_ZONE("WeatherModule::DoStop", Dia::Observation::Trace::Category::kNone);
#ifdef DIA_DEBUG
    mDebugLastWeek = static_cast<uint64_t>(-1);   // the card's week-over-week history belongs to one run
    mDebugHasLast = false;
    mDebugHasPrevious = false;
    mDebugStepHistory.clear();
#endif
    if (mRegistered && mWorldStep != nullptr)
        mWorldStep->UnregisterStage(StageId());
    mWatcher.Stop();
    ClearWorldSummaries();   // before mWorldStep is dropped
    mNoBoardLogged = false;
    UnregisterSaveParticipant();
#ifdef DIA_DEBUG
    mOverlay.Unregister();
    mOverlay.SetSchema(nullptr);
#endif
    mDetails.Unregister();
    mLayers.Unregister();
    mCommands.Unregister();   // before the adapter and the host go
    mCommandHostAdapter.reset();
    if (mWorldGen != nullptr) { mCommands.SetRegionIds(nullptr); mHistoryEvents.SetRegionIds(nullptr); mRegionIds.clear(); }
    mCellFields.Clear();
#ifdef DIA_DEBUG
    if (mSlackFromWorldStep) { mSlackProvider = nullptr; mSlackFromWorldStep = false; }   // the coordinator may go first
#endif
    mLayersPending = false;
    mLayersDegraded = false;
    mCommandsPending = false;
    mCommandsDegraded = false;
    mRegistered = false;
    mParamsAttempted = false;
    mSchemaAttempted = false;
    mWorldStep = nullptr;
    Unsubscribe();
    mStage.SetPublishSeam(nullptr);
    mStage.SetCommitObserver(nullptr);
    UnbindSmoothing();
    mStage.Stop();   // joins any capped spin-up before the launcher adapter goes
    mClimateOwnedData.reset();     // the stage is stopped: nothing reloads through these any more
    mClimateOwnedSidecar.reset();
    mStage.SetLauncherSource(nullptr);
    mLauncherAdapter.reset();
    mStage.SetWorldSource(nullptr);
    mStage.SetGenerationHold(nullptr);
    mWorldGen = nullptr;
    mAdapter.reset();
    if (mOwnedSource) { mSidecarSource = nullptr; mOwnedSource.reset(); }
    mActivePacks.clear();
#ifdef DIA_DEBUG
    RefreshDebugStats();   // everything unregistered: the card shows the stopped state
#endif
    return Dia::ApplicationFlow::StopResult::kDone;
}

} // namespace CoW

namespace { using WeatherModule_ = CoW::WeatherModule; }
DIA_MODULE(WeatherModule_);
DIA_DESCRIBE(WeatherModule_::kTypeId, "A4 weather: the world-step weather stage host.");
