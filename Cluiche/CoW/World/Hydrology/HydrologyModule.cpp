#include "World/Hydrology/HydrologyModule.h"

#include <DiaApplicationFlow/RegistrationMacrosV2.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Trace/DiaTrace.h>
#include <DiaCore/FilePath/PathStore.h>
#include <DraoiHexWorldWeather/WeatherInfluence.h>
#include <Shared/CoWCalendar.h>
#include <Shared/WorldSimNames.h>
#include <World/Hydrology/HydrologySaveFields.h>
#include <World/Hydrology/HydrologySidecarSource.h>
#include <World/Hydrology/HydrologyTerrainBuilder.h>

#include <cmath>
#include <fstream>
#include <sstream>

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
        view.contentHash = Hydrology::ParseWorldContentHash(mWorldGen.GetWorldContentHash());   // 0 = absent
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

// The stage's sidecar source. Every read (the initial load and each reload, at Capture) first lets the module re-read the pack
// files a watcher flagged, so a pack file edit is read at the same moment as a sidecar edit, never at the file event.
class HydrologyModule::PackRefreshSource : public Hydrology::IHydrologySidecarSource
{
public:
    PackRefreshSource(HydrologyModule& module, Hydrology::IHydrologySidecarSource* inner) : mModule(module), mInner(inner) {}
    bool Read(std::string& text, std::string& error) override
    {
        mModule.RefreshPacksIfDirty();
        return mInner->Read(text, error);
    }

private:
    HydrologyModule& mModule;
    Hydrology::IHydrologySidecarSource* mInner;
};

// Wraps the real world source. Once a world is read, the cell count is known: the config fixed driver is built for it and handed
// to the module (the stage copies it for the spin-up job right after GetWorld returns).
class HydrologyModule::ConfigDriverSource : public Hydrology::IHydrologyWorldSource
{
public:
    ConfigDriverSource(HydrologyModule& module, Hydrology::IHydrologyWorldSource* inner) : mModule(module), mInner(inner) {}

    bool GetWorld(WorldStep::WorldView& view, Draoi::HexWorld::Hydrology::HydrologyTerrain& terrain,
                  Dia::Core::Containers::String256& err) override
    {
        if (mInner == nullptr) { return false; }
        if (!mInner->GetWorld(view, terrain, err)) { return false; }
        const ConfigFixed& cfg = mModule.mConfigFixed;
        const uint32_t cells = static_cast<uint32_t>(terrain.width) * static_cast<uint32_t>(terrain.height);
        if (cfg.present && cells > 0)
        {
            Draoi::HexWorld::Hydrology::FixedWaterInput driver(cells);
            bool ok;
            if (cfg.script)
            {
                Dia::Core::Containers::DynamicArray<float> water, temp;
                water.Reserve(static_cast<unsigned int>(cfg.waterScript.size()));
                temp.Reserve(static_cast<unsigned int>(cfg.temperatureScript.size()));
                for (float v : cfg.waterScript) { water.Add(v); }
                for (float v : cfg.temperatureScript) { temp.Add(v); }
                ok = driver.SetScript(water, temp);
            }
            else
            {
                ok = driver.SetConstant(cfg.water, cfg.temperature);
            }
            if (ok) { mModule.SetFixedInput(driver); }
            else { DIA_LOG_ERROR(Hydrology::kLogChannel, "HYD: config fixed_input rejected by the driver at world build"); }
        }
        return true;
    }

private:
    HydrologyModule& mModule;
    Hydrology::IHydrologyWorldSource* mInner;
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

// `ref` is a catalogue alias (registered by AssetServiceModule::DoStart) or a literal path. Resolved when the module starts.
std::string ResolveRef(const std::string& ref)
{
    const Dia::Core::Path::Alias alias(ref.c_str());
    if (Dia::Core::PathStore::IsPathAliasRegistered(alias))
        return Dia::Core::PathStore::ResolvePathToCString(alias);
    return ref;
}

constexpr const char* kSidecarAlias = "json.hydro_params_schema";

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

} // namespace

const Dia::Core::StringCRC HydrologyModule::kTypeId("HydrologyModule");

HydrologyModule::HydrologyModule(const Dia::Core::StringCRC& instanceId)
    : SimModule(instanceId)
{
}

HydrologyModule::~HydrologyModule() {}

void HydrologyModule::OnConfigure(const char* configJson)
{
    mConfigOk = true;
    mConfigErrorKey.clear();
    mConfigErrorReason.clear();
    mConfigPacks.clear();
    mConfigFixed = ConfigFixed();
    mDevReload = false;
    mDevReloadGiven = false;
    mSidecarGiven = false;
    mSidecarRef = kSidecarAlias;
    mSpinUpWeeks = 52;
    mStartColdness = 0.0f;

    auto fail = [this](const char* key, const char* reason) {
        mConfigOk = false;
        mConfigErrorKey = key;
        mConfigErrorReason = reason;
        DIA_LOG_ERROR(Hydrology::kLogChannel, "HYD: HydrologyModule config error at '%s': %s; the module will not start", key, reason);
    };
    auto apply = [this]() {
        mStage.SetSpinUpWeeks(mSpinUpWeeks);
        mStage.SetStartColdness(mStartColdness);
        ApplyEventConfig();
    };
    mEventConfig = Hydrology::HydroEventConfig();

    if (configJson == nullptr || configJson[0] == '\0') { apply(); return; }
    Json::Value root;
    Json::Reader reader;
    if (!reader.parse(configJson, root) || !root.isObject()) { fail("config", "not a JSON object"); return; }

    if (root.isMember("parameters"))
    {
        if (!root["parameters"].isString() || root["parameters"].asString().empty())
        {
            fail("parameters", "must be a non-empty string (catalogue alias or path)");
            return;
        }
        mSidecarRef = root["parameters"].asString();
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
    if (root.isMember("hydro_events"))
    {
        Hydrology::HydroEventConfig parsed;
        Hydrology::HydroConfigError cfgErr;
        if (!Hydrology::ValidateHydroEventConfig(root["hydro_events"], parsed, cfgErr))
        {
            const std::string key = cfgErr.key.AsCStr()[0] == '\0' || std::string(cfgErr.key.AsCStr()) == "hydro_events"
                                        ? std::string("hydro_events") : std::string("hydro_events.") + cfgErr.key.AsCStr();
            fail(key.c_str(), cfgErr.message.AsCStr());
            return;
        }
        mEventConfig = parsed;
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
        mSpinUpWeeks = static_cast<uint32_t>(d);
    }
    if (root.isMember("start_coldness"))
    {
        const Json::Value& v = root["start_coldness"];
        const double d = v.isNumeric() ? v.asDouble() : -1.0;
        if (!v.isNumeric() || !std::isfinite(d) || d < 0.0 || d > 1.0)
        {
            fail("start_coldness", "must be a number in [0, 1]");
            return;
        }
        mStartColdness = static_cast<float>(d);
    }
    if (root.isMember("fixed_input"))
    {
        const Json::Value& fi = root["fixed_input"];
        if (!fi.isObject()) { fail("fixed_input", "must be an object"); return; }
        if (!fi.isMember("mode") || !fi["mode"].isString())
        {
            fail("fixed_input.mode", "required string: \"constant\" or \"script\"");
            return;
        }
        const std::string mode = fi["mode"].asString();
        // Validate against the driver's own ranges (water >= 0 and finite, temperature in [0, 1]) with a one-cell dry run.
        Draoi::HexWorld::Hydrology::FixedWaterInput probe(1);
        ConfigFixed parsed;
        if (mode == "constant")
        {
            if (!fi.isMember("water_to_ground") || !fi["water_to_ground"].isNumeric())
            {
                fail("fixed_input.water_to_ground", "required number >= 0");
                return;
            }
            if (!fi.isMember("temperature") || !fi["temperature"].isNumeric())
            {
                fail("fixed_input.temperature", "required number in [0, 1]");
                return;
            }
            parsed.water = static_cast<float>(fi["water_to_ground"].asDouble());
            parsed.temperature = static_cast<float>(fi["temperature"].asDouble());
            if (!probe.SetConstant(parsed.water, parsed.temperature))
            {
                fail(fi["temperature"].asDouble() >= 0.0 && fi["temperature"].asDouble() <= 1.0 ? "fixed_input.water_to_ground" : "fixed_input.temperature",
                     "out of range (water_to_ground >= 0 and finite, temperature in [0, 1])");
                return;
            }
        }
        else if (mode == "script")
        {
            const Json::Value& w = fi["water_to_ground"];
            const Json::Value& t = fi["temperature"];
            if (!w.isArray() || w.empty()) { fail("fixed_input.water_to_ground", "required non-empty array of numbers"); return; }
            if (!t.isArray() || t.empty()) { fail("fixed_input.temperature", "required non-empty array of numbers"); return; }
            if (w.size() != t.size()) { fail("fixed_input", "water_to_ground and temperature scripts must have equal length"); return; }
            Dia::Core::Containers::DynamicArray<float> wa, ta;
            wa.Reserve(w.size()); ta.Reserve(w.size());
            for (Json::ArrayIndex i = 0; i < w.size(); ++i)
            {
                if (!w[i].isNumeric()) { fail("fixed_input.water_to_ground", "entries must be numbers"); return; }
                if (!t[i].isNumeric()) { fail("fixed_input.temperature", "entries must be numbers"); return; }
                parsed.waterScript.push_back(static_cast<float>(w[i].asDouble()));
                parsed.temperatureScript.push_back(static_cast<float>(t[i].asDouble()));
                wa.Add(parsed.waterScript.back());
                ta.Add(parsed.temperatureScript.back());
            }
            if (!probe.SetScript(wa, ta))
            {
                fail("fixed_input", "script entry out of range (water_to_ground >= 0 and finite, temperature in [0, 1])");
                return;
            }
            parsed.script = true;
        }
        else
        {
            fail("fixed_input.mode", "unknown mode (expected \"constant\" or \"script\")");
            return;
        }
        parsed.present = true;
        mConfigFixed = parsed;
    }
    apply();
}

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
    // Coupled spin-up: Weather's job drives this stage through the host; this stage defers its alone launch to Weather's answer.
    // kPending is held while Weather can still answer (the two WorldGenerationComplete handlers run in either order). It falls
    // back to kNull only when Weather can never answer: the module is gone, its stage is stopped or faulted.
    mStage.SetSpinUpHostAttached(true);
    weather->GetStage().SetHydrologySpinUpHost(mStage.GetSpinUpHost());
    mCoupledHostSet = true;
    mStage.SetCoupledSpinUpSource([this](uint32_t revision) -> Hydrology::HydrologyStage::CoupledSpinUpState {
        typedef Hydrology::HydrologyStage::CoupledSpinUpState State;
        WeatherModule* w = ResolveWeather();
        if (w == nullptr || !w->GetStage().IsStarted() || w->GetStage().IsFaulted()) { return State::kNull; }
        switch (w->GetStage().CoupledSpinUpDecision(revision))
        {
        case Weather::CoupledDecision::kTaken: return State::kTaken;
        case Weather::CoupledDecision::kNull: return State::kNull;
        case Weather::CoupledDecision::kCancelled: return State::kCancelled;
        default: return State::kPending;
        }
    });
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
    // Detach the coupled spin-up. A Weather job may still hold the host: it stays alive (stage lifetime) and refuses new
    // tickets once detached; a ticket it already holds is resolved by Weather (Complete is dropped as stale, Destroy frees it).
    if (mCoupledHostSet)
    {
        if (WeatherModule* weather = ResolveWeather()) { weather->GetStage().SetHydrologySpinUpHost(nullptr); }
        mCoupledHostSet = false;
    }
    mStage.SetCoupledSpinUpSource(Hydrology::HydrologyStage::CoupledSpinUpSource());
    mStage.SetSpinUpHostAttached(false);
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

void HydrologyModule::ApplyEventConfig()
{
    mHistoryEvents.SetConfig(mEventConfig);
    mCommands.SetEventConfig(mEventConfig);
    mObservation.SetBalanceTolerance(mEventConfig.balanceTolerance);
}

// The stage's one commit observer, once per APPLIED step on SimPU (never for a discarded one).
void HydrologyModule::OnStageCommit(const Draoi::HexWorld::Hydrology::HydrologySimulation& sim, uint64_t week)
{
    mHistoryEvents.OnStageCommit(mStage, sim, week);
    mCommands.SetRecordTracker(mHistoryEvents.RecordTracker());   // the history may have rebuilt its detectors
    const Draoi::HexWorld::Hydrology::WaterTotals& totals = sim.LastTotals();
    mObservation.OnCommit(totals, week);
    mMetrics.RecordBalance(totals.error);
    mMetrics.RecordEventsDropped(mHistoryEvents.EventsDropped());
    PublishDebugStatsFor(&sim, week);   // last: health and the event counts are final for this week
}

// Builds the stats value on SimPU and hands the copy to the sink; nothing is built without one. The committed sim is only
// attached for a publish at a commit (a world announce or stop has no committed week to show).
void HydrologyModule::PublishDebugStats()
{
    PublishDebugStatsFor(nullptr, 0);
}

void HydrologyModule::PublishDebugStatsFor(const Draoi::HexWorld::Hydrology::HydrologySimulation* sim, uint64_t week)
{
    if (!mStatsSink) { return; }
    mStatsSink(Hydrology::BuildHydrologyDebugStats(mStage, sim, week, mHistoryEvents.EventCounts(), mCommands.IsRegistered()));
}

// Registers the six cow.hydro names once a command host exists (DoUpdate retries until it does; a new world retries a failed
// registration). All-or-nothing: a refusal leaves no name registered and the stage Degraded naming the refused entry.
void HydrologyModule::TryRegisterCommands()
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
        if (!mCommands.Register(*host))
        {
            DIA_LOG_ERROR(Hydrology::kLogChannel, "HYD: cow.hydro command registration refused at '%s'; none registered, stage Degraded",
                          mCommands.FailedEntryName());
            mObservation.ReportCommandRegistrationFailure(mCommands.FailedEntryName());
            PublishDebugStats();
            return;
        }
        DIA_LOG_INFO(Hydrology::kLogChannel, "HYD: %u cow.hydro commands registered", static_cast<unsigned>(Hydrology::HydrologyCommands::kCommandCount));
    }
    if (mObservation.CommandRegistrationFailed()) { mObservation.ClearCommandRegistrationFailure(); }
    PublishDebugStats();   // the registration state changed
}

// Clear first (the readers point into mFieldSource), then register again: no duplicates, no stale readers.
void HydrologyModule::RebuildCellFields()
{
    mCellFields.Clear();
    Draoi::HexWorld::Hydrology::RegisterHydrologyFields(mCellFields, mFieldSource);
    mCellFields.SetReadsForbiddenFlag(&mCellReadsForbidden);
}

Draoi::HexWorld::AssetBundle::IWorldAssetParticipant* HydrologyModule::GetParticipant(Dia::Core::StringCRC kind)
{
    return kind == mPackParticipant.Kind() ? &mPackParticipant : nullptr;
}

// Registers cow.hydro with SaveLoadModule (soft: no SaveLoadModule means no registration and the module still runs).
// Registered after GameSpeed and RandomStreams (their DoStart runs first) and before DeferredStep's participant, which attaches on
// its first DoUpdate. There is no world ISaveable (TerrainParticipant is an asset-bundle participant), so nothing else to order against.
void HydrologyModule::RegisterSaveParticipant(SaveLoadModule* saveLoad)
{
    if (saveLoad == nullptr || mSaveLoad != nullptr) { return; }
    const Dia::Core::StringCRC id(World::SaveId(World::kHydro).c_str());
    if (saveLoad->RegisterParticipant(id, &mSaveParticipant))
    {
        mSaveLoad = saveLoad;
        DIA_LOG_INFO(Hydrology::kLogChannel, "HYD: save participant '%s' registered", World::SaveId(World::kHydro).c_str());
    }
    else
    {
        DIA_LOG_ERROR(Hydrology::kLogChannel, "HYD: save participant '%s' could not be registered", World::SaveId(World::kHydro).c_str());
    }
}

void HydrologyModule::UnregisterSaveParticipant()
{
    if (mSaveLoad != nullptr)
        mSaveLoad->UnregisterParticipant(Dia::Core::StringCRC(World::SaveId(World::kHydro).c_str()));
    mSaveLoad = nullptr;
}

// Hands the state sidecar schema (ValueSchemaService stream, or the injected registry) to the save participant. Until it
// succeeds Validate accepts only a ready:false record. One attempt per start once a source exists; a failure is logged once.
void HydrologyModule::TryConfigureSaveSchema()
{
    if (mSchemaAttempted || mSaveParticipant.IsConfigured()) { return; }
    Draoi::HexWorld::SaveError err;
    bool ok = false;
    if (mUseTestHosts)
    {
        if (mTestHosts.schema == nullptr) { return; }
        mSchemaAttempted = true;
        ok = mSaveParticipant.ConfigureSchema(*mTestHosts.schema, err);
    }
    else
    {
        if (!mSchemaReader.IsConnected() || !mSchemaReader.IsAvailable()) { return; }
        mSchemaAttempted = true;
        ok = mSaveParticipant.ConfigureSchema(mSchemaReader.Get(), err);
    }
    if (!ok)
    {
        DIA_LOG_WARNING(Hydrology::kLogChannel, "HYD: hydrology save schema not configured (field '%s'); only a ready:false record will load",
                        err.field.AsCStr());
    }
}

Dia::ApplicationFlow::StartResult HydrologyModule::DoStart()
{
    using Dia::ApplicationFlow::StartResult;
    DIA_TRACE_ZONE("HydrologyModule::DoStart", Dia::Observation::Trace::Category::kNone);

    if (!mConfigOk)
    {
        DIA_LOG_ERROR(Hydrology::kLogChannel, "HYD: HydrologyModule not starting, config error at '%s': %s",
                      mConfigErrorKey.c_str(), mConfigErrorReason.c_str());
        return StartResult::kFailed;
    }
    mStage.SetSpinUpWeeks(mSpinUpWeeks);
    mStage.SetStartColdness(mStartColdness);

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

    // A config fixed_input is built once the world size is known (and rebuilt each visit): the source is wrapped for that.
    if (mConfigFixed.present)
    {
        mInnerSource = mUseTestHosts ? mTestHosts.worldSource : mSource.get();
        mDriverSource = std::make_unique<ConfigDriverSource>(*this, mInnerSource);
        mStage.SetWorldSource(mDriverSource.get());
    }

    // The production sidecar source unless one was injected; a test-hosts run without one keeps the parameters it was handed.
    // (A test-hosts run that names `parameters` in its config gets the file source too.)
    if (mSidecarSource == nullptr && (!mUseTestHosts || mSidecarGiven))
    {
        mOwnedSource = std::make_unique<Hydrology::HydrologyFileSidecarSource>(ResolveRef(mSidecarRef));
        mSidecarSource = mOwnedSource.get();
    }
    if (mOwnedSource)
    {
        // params save_defaults: the production sidecar read and write (the file the source reads).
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
    // The day the next weekly Capture runs (strictly after the latest key, weeks sit on multiples of 7) and the defer lag.
    mCommands.SetDayProvider([this]() {
        Debug::ParamDayInfo d;
        if (mWorldStep != nullptr)
        {
            const uint64_t latest = static_cast<uint64_t>(mWorldStep->GetCurrentKey());
            d.effectiveDay = static_cast<uint32_t>((latest / kDaysPerWeek + 1u) * kDaysPerWeek);
            d.deferLag = mWorldStep->IsDeferred() ? mWorldStep->GetConfig().applyAfterSteps : 0u;
        }
        return d;
    });
    ApplyEventConfig();
    if (mSidecarSource != nullptr)
    {
        std::vector<Json::Value> active;
        std::string error;
        const bool packsOk = BuildActivePacks(active, error);
        if (!packsOk)
        {
            DIA_LOG_ERROR(Hydrology::kLogChannel, "HYD: HydrologyModule parameter pack failed: %s; stage is Failing", error.c_str());
            mStage.FailStage("packs", static_cast<uint32_t>(Hydrology::CauseCode::kParamLoadFailed));
            active.clear();
        }
        mPackFilesDirty = false;
        mReloadSource = std::make_unique<PackRefreshSource>(*this, mSidecarSource);
        mStage.SetSidecarSource(mReloadSource.get());
        mStage.SetActivePacks(active);
        if (!packsOk) { mParamsAttempted = true; }   // the stage is already Failing: never load over it
        DIA_LOG_INFO(Hydrology::kLogChannel, "HYD: HydrologyModule parameter source %s, %u pack(s)",
                     mOwnedSource ? mSidecarRef.c_str() : "<injected>", static_cast<unsigned>(active.size()));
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
    // The stage replaces or drops sims inside Capture and Commit: re-point the cell-field reader the moment it does, so a read
    // before the next DoUpdate never reaches a deleted sim.
    mStage.SetSimReplacedSeam([this]() { RefreshFieldSource(); });
    mStage.Start();   // takes the generation hold
    if (mWorldGen != nullptr && mWorldGen->AreBiomesLoaded()) { mRegistry = &mWorldGen->GetBiomeRegistry(); }
    if (mRegistry != nullptr) { mStage.SetRegistry(mRegistry); }
    TryLoadParameters();   // strict: a fault leaves the stage Failing (logged), never a fallback
    StartDataWatch();

    if (!worldStep->RegisterStage(StageId(), mStage))
    {
        DIA_LOG_ERROR(Hydrology::kLogChannel, "HYD: WorldStepModule refused stage id '%s'", World::StageId(World::kHydro).c_str());
        mStage.Stop();
        return StartResult::kFailed;
    }
    mWorldStep = worldStep;
    mRegistered = true;
    WireWeather(ResolveWeather());
    RegisterSaveParticipant(mUseTestHosts ? mTestHosts.saveLoad : mSaveLoadRef.Get());
    TryConfigureSaveSchema();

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
    mStage.SetCommitObserver([this](const Draoi::HexWorld::Hydrology::HydrologySimulation& sim, uint64_t week) {
        OnStageCommit(sim, week);
    });
    mCommandsPending = true;
    TryRegisterCommands();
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

bool HydrologyModule::BuildActivePacks(std::vector<Json::Value>& out, std::string& error) const
{
    out = mPacks;
    for (const Json::Value& pack : mConfigPacks)
    {
        if (pack.isObject()) { out.push_back(pack); continue; }
        std::string text;
        Json::Value parsed;
        Json::Reader reader;
        error.clear();
        if (!ReadRef(pack.asString(), text, error)) { return false; }
        if (!reader.parse(text, parsed) || !parsed.isObject())
        {
            error = "pack '" + pack.asString() + "' is not a JSON object";
            return false;
        }
        out.push_back(parsed);
    }
    return true;
}

// Runs inside the reload's sidecar read (Capture on SimPU). A bad pack file keeps the previous packs, so the reload goes on
// with the values it had.
void HydrologyModule::RefreshPacksIfDirty()
{
    if (!mPackFilesDirty) { return; }
    mPackFilesDirty = false;
    std::vector<Json::Value> active;
    std::string error;
    if (!BuildActivePacks(active, error))
    {
        DIA_LOG_ERROR(Hydrology::kLogChannel, "HYD: parameter pack file reload failed: %s; previous packs kept", error.c_str());
        return;
    }
    mStage.SetActivePacks(active);
}

// Dev builds (not COW_SHIPPING_BUILD), or config `dev_reload`: watch the sidecar and each file pack. Test-hosts runs watch only
// when asked. A change only sets flags; DoUpdate queues one reload, which still applies (and reads) at Capture.
void HydrologyModule::StartDataWatch()
{
    bool enable = mDevReloadGiven ? mDevReload : false;
#ifndef COW_SHIPPING_BUILD
    if (!mDevReloadGiven && !mUseTestHosts) { enable = true; }
#endif
    mWatcher.Stop();
    mReloadWanted = false;
    if (!enable) { return; }

    std::vector<std::string> packPaths;
    for (const Json::Value& pack : mConfigPacks)
    {
        if (pack.isString()) { packPaths.push_back(ResolveRef(pack.asString())); }
    }
    const bool watchSidecar = mOwnedSource != nullptr || mSidecarGiven;
    if (!watchSidecar && packPaths.empty()) { return; }
    mWatcher.Start();
    if (watchSidecar)
    {
        const std::string path = ResolveRef(mSidecarRef);
        mWatcher.Watch(path.c_str(), [this](const char* changed, Dia::Core::FileWatchEvent) {
            DIA_LOG_INFO(Hydrology::kLogChannel, "HYD: sidecar '%s' changed, reload queued", changed);
            mReloadWanted = true;
        });
    }
    for (const std::string& packPath : packPaths)
    {
        mWatcher.Watch(packPath.c_str(), [this](const char* changed, Dia::Core::FileWatchEvent) {
            DIA_LOG_INFO(Hydrology::kLogChannel, "HYD: pack file '%s' changed, reload queued", changed);
            mPackFilesDirty = true;
            mReloadWanted = true;
        });
    }
}

void HydrologyModule::DoUpdate(const Dia::SimTime::SimTimeContext&)
{
    TryConfigureSaveSchema();
    mWatcher.Update();
    if (mReloadWanted)
    {
        mReloadWanted = false;
        mStage.QueueReload();   // one per update however many files changed; applied (and read) at the next Capture
    }
    mStage.Update();   // spin-up slot poll and the no-water-input fault check
    TryRegisterCommands();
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
    mHistoryEvents.ResetWorld();
    mObservation.ResetWorld();
    mStage.OnWorldComplete(msg.worldRevision);   // may reset health, so a failed registration is re-attempted (and re-reported) after it
    mCommandsPending = true;
    TryRegisterCommands();
    PublishDebugStats();   // a new world: nothing is committed for it yet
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
    UnregisterSaveParticipant();
    mCommands.Unregister();   // before the adapter and the host go
    mCommandHostAdapter.reset();
    mCommands.SetRecordTracker(nullptr);
    mCommands.SetDayProvider(nullptr);
    mCommands.SetSidecarIO(nullptr, nullptr);
    mCommandsPending = false;
    mObservation.ClearCommandRegistrationFailure();
    mObservation.ResetWorld();
    mHistoryEvents.ResetWorld();
    mStage.SetCommitObserver(nullptr);
    mSchemaAttempted = false;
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
    mStage.SetSimReplacedSeam(nullptr);
    mStage.SetLauncherSource(nullptr);
    mLauncherAdapter.reset();
    mStage.SetWorldSource(nullptr);
    mDriverSource.reset();
    mInnerSource = nullptr;
    mStage.SetGenerationHold(nullptr);
    mWatcher.Stop();
    mReloadWanted = false;
    mPackFilesDirty = false;
    mStage.SetSidecarSource(nullptr);
    mReloadSource.reset();
    mStage.SetRegistry(nullptr);
    mWorldGen = nullptr;
    mSource.reset();
    mHold.reset();
    if (mOwnedSource) { mSidecarSource = nullptr; mOwnedSource.reset(); }
    mRegistry = nullptr;
    mParamsAttempted = false;
    PublishDebugStats();   // the stopped module: nothing committed, no commands
    return Dia::ApplicationFlow::StopResult::kDone;
}

} // namespace CoW

namespace { using HydrologyModule_ = CoW::HydrologyModule; }
DIA_MODULE(HydrologyModule_);
DIA_DESCRIBE(HydrologyModule_::kTypeId, "A5 hydrology: the world-step hydrology stage host.");
