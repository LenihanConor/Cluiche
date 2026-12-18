// The weather world-step stage: WorldStepStageBase instantiated over the Draoi weather simulation. Task 2 fills in world
// ingest and spin-up (InitialiseSim); Tasks 3-4 fill in the per-step hooks.
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/weather-module.md
#pragma once

#include <DiaDeferredStep/IStepLauncher.h>
#include <DiaObservation/Metric/Gauge.h>
#include <DraoiHexWorldWeather/ClimateCycleFile.h>
#include <DraoiHexWorldWeather/InfluenceKindCatalogue.h>
#include <DraoiHexWorldWeather/WeatherInfluence.h>
#include <DraoiHexWorldWeather/WeatherInfluenceCodec.h>
#include <DraoiHexWorldWeather/WeatherSimulation.h>
#include <Shared/Debug/RecordsCommandHelper.h>
#include <World/Weather/BiomeSeasonalBaseline.h>
#include <World/Weather/HydrologyInputsProvider.h>
#include <World/Weather/HydrologySpinUpHost.h>
#include <World/Weather/WeatherCause.h>
#include <World/Weather/WeatherEntry.h>
#include <World/Weather/WeatherLatch.h>
#include <World/Weather/WeatherParameterStore.h>
#include <World/Weather/WeatherPreset.h>
#include <World/Weather/WeatherSideStore.h>
#include <World/Weather/WeatherStateRecord.h>
#include <World/WorldStep/WorldStepStageBase.h>

#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

namespace CoW {
namespace Weather {

typedef WorldStep::WorldStepStageBase<Draoi::HexWorld::Weather::WeatherSimulation, WeatherEntry, WeatherLatch>
    WeatherStageBase;

constexpr const char* kLogChannel = "WTH";
constexpr uint32_t kDefaultSpinupWeeks = 52;
constexpr uint32_t kMaxRegionCells = 65536;   // bound on one region forcing's cell list

// A runtime change to one climate cycle, queued through WeatherStage::QueueCycleChange and applied at the next Capture.
// Start sets the cycle's phase_days to `value` (reduced modulo its period); Pin pins it at `value` phase days (reduced the same way).
struct CycleChange
{
    typedef CycleChangeKind Kind;
    Kind kind = Kind::Enable;
    Dia::Core::StringCRC id;
    uint32_t value = 0;
};

// Where the stage reads the world from. The module adapts WorldGenerationModule; tests hand-build terrain.
// SimPU only. Fills `view` (width, height, present; revision is pre-set by the caller) and `terrain`; false = no world.
class IWeatherWorldSource
{
public:
    virtual ~IWeatherWorldSource() {}
    virtual bool GetWorld(WorldStep::WorldView& view, Draoi::HexWorld::Weather::WeatherTerrain& terrain) = 0;
};

// Where the stage gets the shared step launcher for a capped spin-up (kCappedLauncher). The module adapts
// DeferredStepModule::GetLauncher. SimPU only. The launcher can be swapped while idle, so the stage calls Get() at each
// launch and each reap and never keeps the pointer across frames (except to detect a swap). Null = no launcher.
class ILauncherSource
{
public:
    virtual ~ILauncherSource() {}
    virtual Dia::DeferredStep::IStepLauncher* Get() = 0;
};

// What the spin-up job reads: an immutable copy taken on SimPU when the world was announced, so the job never touches
// a module or a world pointer.
struct SpinUpInput
{
    Draoi::HexWorld::Weather::WeatherTerrain terrain;
    Draoi::HexWorld::Weather::WeatherParameters params;
    const Draoi::HexWorld::BiomeRegistry* registry = nullptr;
    uint32_t spinupWeeks = 0;
    // The climate cycles for this world's spin-up (F8 AC 37-38): initialised on SimPU at announce from the loaded set, the
    // world's seed and region map and the chosen start spec, then never touched again; the job reads it const. hasClimate false
    // = no cycles loaded (or init failed: the live BindClimate reports that), spin-up runs with none.
    Draoi::HexWorld::Weather::ClimateCycles climate;
    bool hasClimate = false;
    uint64_t climateFreezeDay = 0;   // the day the spin-up's cycle offsets are frozen at (the calendar start; 0 when unknown)
    // The coupled spin-up host as it was when this world was announced (null = Weather spins up alone). Snapshotted on SimPU so
    // the job thread never reads the stage's mutable pointer.
    IHydrologySpinUpHost* hydrologyHost = nullptr;
};

enum class CoupledDecision : uint8_t { kPending, kTaken, kNull, kCancelled };

// A read-only view over the committed fields. cellCount 0 (fields null) before the stage has a sim for the target world.
struct WeatherSnapshot
{
    uint32_t cellCount = 0;
    uint64_t week = 0;
    const Draoi::HexWorld::Weather::WeatherFields* fields = nullptr;
};

// The hook implementation. Constructed before the base (see HooksHolder) so the base can bind to it.
class WeatherHooks : public WeatherStageBase::Hooks
{
public:
    bool InitialiseSim(Draoi::HexWorld::Weather::WeatherSimulation& sim, const WorldStep::WorldView& world,
                       WeatherStageBase::CauseCode& cause) override;
    // A restore overwrites the sim with the saved record, so it skips the spin-up weeks (no wasted warm-up).
    bool InitialiseSimForRestore(Draoi::HexWorld::Weather::WeatherSimulation& sim, const WorldStep::WorldView& world,
                                 WeatherStageBase::CauseCode& cause) override
    {
        return InitialiseImpl(sim, world, cause, false);
    }
    bool LatchInputs(WeatherLatch& latch, Dia::DeferredStep::StepKey key) override;
    void ApplyEntry(Draoi::HexWorld::Weather::WeatherSimulation& working, WeatherLatch& latch,
                    const WeatherEntry& entry) override;
    // kReloadKinds: runs the stage's strict kinds reload at Capture, even when the stage is Failing or has no sim.
    bool ApplyEntryAlways(const WeatherEntry& entry) override
    {
        if (entry.kind == EntryKind::kReloadKinds)
        {
            if (reloadKinds) { reloadKinds(); }
            return true;
        }
        if (entry.kind == EntryKind::kReloadClimate)
        {
            if (reloadClimate) { reloadClimate(); }
            return true;
        }
        return false;
    }
    void RunStep(Draoi::HexWorld::Weather::WeatherSimulation& working, const WeatherLatch& latch,
                 Dia::ParallelExecutor::IParallelExecutor& executor) override;
    void PublishCommit(const Draoi::HexWorld::Weather::WeatherSimulation& committed, uint32_t stepDay) override;
    void CaptureSim(Draoi::HexWorld::Weather::WeatherSimulation& working, WeatherLatch& latch) override;
    void CommitSim(Draoi::HexWorld::Weather::WeatherSimulation& sim, uint32_t stepDay) override;

    // Living Weather (row 6): at Capture, before the working sim captures, the sim starts its own storms through the book (source
    // `weather`, stamped with the capture day) and, when any started, re-latches the book. Not run for the spin-up job, so a
    // loaded world starts calm. A step re-captured for the same day (after a discard, or after a reload) adds nothing twice.
    void AddGenesisStorms(const Draoi::HexWorld::Weather::WeatherSimulation& working, WeatherLatch& latch);

    void OnStopExtra() override { side.Reset(); }

    ~WeatherHooks() override;

    // ----- coupled spin-up (the IHydrologySpinUpHost seam) -----------------------------------------------------------------
    // One record per announced revision, under mLock. The ticket is held from BeginSpinUp until exactly one of
    // CompleteSpinUp / Destroy takes it (erasing it from the record), so a second resolve is a no-op.
    // The host pointer SetHydrologySpinUpHost sets; read on SimPU only (OnWorldComplete copies it into the SpinUpInput).
    IHydrologySpinUpHost* hydrologySpinUpHost = nullptr;
    // SimPU, at announce: the revision's decision is Pending with a host, Null without one.
    void RegisterCoupling(uint32_t revision, IHydrologySpinUpHost* host);
    // SimPU: this revision will not spin up (rejected, ignored, dropped before it ran). Records Null for a waiting Hydrology,
    // unless a ticket is already held (a job of that revision is running; it keeps its coupling).
    void NoteUncoupled(uint32_t revision);
    // Job thread: asks the host for a ticket and records the answer. Returns the ticket (null = Weather alone).
    void* BeginCoupling(uint32_t revision, IHydrologySpinUpHost& host, const HydrologySpinUpStart& start);
    // Completes (accepted) or destroys (not accepted) the revision's ticket if it still holds one. Any thread.
    void ResolveCoupling(uint32_t revision, bool accepted);
    CoupledDecision GetCoupledDecision(uint32_t revision) const;
    // Spin-up result resolution (the base calls it at the accept site and every drop site).
    void OnSpinUpResolved(uint32_t revision, bool accepted) override { ResolveCoupling(revision, accepted); }

    // Bumped (SimPU) whenever the committed fields change: a commit, a restore, an applied preset. The cell layers use it
    // as their version (task 11); a fresh sim is detected by its address, not here.
    uint64_t commitCount = 0;
    uint32_t loadCount = 0;   // bumped (SimPU) by each save load (ClearInfluencesForLoad)
    // Bumped (SimPU) each time a queued StateReplace is applied; the storm-id tracker resets when it changes.
    uint32_t stateReplaceCount = 0;
    // True while RunStep is executing (written on the step worker). Read only by WorldCellFields' Debug assert, which
    // forbids reads during Run; a single-word flag, so a torn read is impossible and a stale one only skips the assert.
    bool stepRunning = false;

    // Applies a drained preset queue entry to the working sim (SimPU, between steps); failures are logged.
    void ApplyPresetEntry(Draoi::HexWorld::Weather::WeatherSimulation& working, WeatherPreset& preset);
    // Applies a drained StateReplace: reseed (clears the working set and totals), then restore the record's committed
    // fields, week and biomes. Refuses (logged Warning, nothing changed) a record that does not fit the sim.
    void ApplyStateReplace(Draoi::HexWorld::Weather::WeatherSimulation& working, const WeatherStateRecord& record);

    // Restore step 4 (weather-save): DecodeRecord against saveSpec/registry, then sim.RestoreCommitted. false -> the base
    // discards the restore. ExtraCountMatches keeps the base default (true): weather has no extra counts.
    bool RestoreCommitted(Draoi::HexWorld::Weather::WeatherSimulation& sim, const Json::Value& record) override;
    // Pending blob: the ten working-set arrays (after the step has run), and the validated blob back into the sim.
    void WritePendingFields(Json::Value& blob, const Draoi::HexWorld::Weather::WeatherSimulation& sim) override;
    bool RestorePending(Draoi::HexWorld::Weather::WeatherSimulation& sim, const Json::Value& blob,
                        const Json::Value& committed) override;

    // The fields and caps a saved record is decoded against (not owned; set through WeatherStage::SetSaveSpec).
    const WorldStep::RecordSpec* saveSpec = nullptr;

    // The step's parameters: a ParamBinding snapshot of the loaded sidecar. When no sidecar was loaded (tests that hand
    // the stage a parameter struct through SetParameters) a copy of `params`.
    void SnapshotParameters(Draoi::HexWorld::Weather::WeatherParameters& out) const
    {
        if (store.IsLoaded()) { store.Snapshot(out); } else { out = params; }
    }

    WeatherParameterStore store;
    WeatherSideStore side;

    // Feature 7 (weather-influence): the stage-owned book and kind catalogue. SimPU only. LatchInputs latches the book
    // once per Capture; CommitSim ages it once per applied step.
    Draoi::HexWorld::Weather::InfluenceBook book;
    Draoi::HexWorld::Weather::InfluenceKindCatalogue catalogue;
    uint32_t influencesRejected = 0;  // running count of rejected AddInfluence calls (SimPU); metric cow.weather.influences_rejected
    // Per-source reject counts: fixed table, no heap; sources past kRejectSources share the 'other' bucket. Not a metric.
    static constexpr uint32_t kRejectSources = 16;
    struct RejectBySource { Dia::Core::StringCRC source; uint32_t count = 0; };
    RejectBySource rejectBySource[kRejectSources];
    uint32_t rejectSourceCount = 0;
    uint32_t rejectOther = 0;
    void CountReject(const Dia::Core::StringCRC& system)
    {
        for (uint32_t i = 0; i < rejectSourceCount; ++i)
        {
            if (rejectBySource[i].source == system) { ++rejectBySource[i].count; return; }
        }
        if (rejectSourceCount < kRejectSources)
        {
            rejectBySource[rejectSourceCount].source = system;
            rejectBySource[rejectSourceCount].count = 1;
            ++rejectSourceCount;
        }
        else { ++rejectOther; }
    }
    uint32_t lastCaptureDay = 0;      // the day of the latest Capture (addedDay of a new influence); 0 before any
    uint32_t bookRevision = 0;        // the world revision the book belongs to (0 = none yet)
    const WorldStep::WorldView* worldView = nullptr;   // the base's current world (set by the stage); restore reads its revision
    // Clears the book with one Info when it held anything; `why` names the cause in the log. SimPU.
    void ClearBook(const char* why);

    // Kind-row parameter effects (weather-influence amendment 2). Each live influence whose kind row lists `parameters`
    // holds one modifier per effect on the store's ParameterFile, added when the influence first latches (or is restored)
    // and removed on expiry, removal, a book clear or a restore. SimPU.
    //   Apply: adds the modifiers of every live influence that has none yet (a no-op without a loaded parameter file).
    //   Reap:  removes the modifiers of influences no longer in the book.
    //   Clear: removes every modifier this class added.
    void ApplyInfluenceModifiers();
    void ReapInfluenceModifiers();
    void ClearInfluenceModifiers();
    uint32_t InfluenceModifierCount() const;   // modifiers currently held (tests)
    struct AppliedModifiers
    {
        Draoi::HexWorld::Weather::InfluenceId id = 0;
        std::vector<Dia::Attribute::ModifierHandle> handles;
    };
    std::vector<AppliedModifiers> appliedModifiers;
    const Dia::Attribute::ParameterFile* modifierFile = nullptr;   // the file the handles belong to; a re-Load replaces it
    // Called after a drained entry changed the parameter values: (reloadOrPack). The stage refreshes the params hash and,
    // for a reload or pack, tells the base the saved-hash warning no longer applies.
    std::function<void(bool)> paramsChanged;
    std::function<void()> reloadKinds;   // the stage's influence kinds reload (ApplyReload through the records helper)
    std::function<void()> reloadClimate; // the stage's climate cycles reload (strict; runs at Capture)

    // Feature 8 (climate cycles). SimPU only; nothing here is read inside Run (offsets are latched at Capture, see CaptureSim).
    //   climateSet: the loaded cycle file (empty = no cycles). climate: the runtime object the working sim points at, so it
    //   must never move (the hooks live inside the stage, which is not moved). It is (re)initialised only at Capture, by
    //   BindClimate, never from the spin-up job thread and never during Run.
    Draoi::HexWorld::Weather::ClimateCycleSet climateSet;
    Draoi::HexWorld::Weather::ClimateCycles climate;
    Draoi::HexWorld::Weather::ClimateConfig climateConfig;                              // the module config's `climate` block
    const Draoi::HexWorld::Weather::ClimateStartSpec* presetClimateStart = nullptr;     // F8 row 10a: a preset/bundle start spec goes here
    // Save/load (weather-save row 16a). RestoreCommitted stashes the saved `climate` block (null = an absent block); BindClimate applies
    // it right after Initialise, because a restored sim bumps climateEpoch and Initialise would otherwise overwrite the saved phases.
    Json::Value climateRestore;
    bool climateRestorePending = false;
    void ApplyClimateRestore();   // BindClimate: after SetClimate; decodes the stash, logs the report, clears it
    uint32_t climateEpoch = 0;   // bumped whenever the set changes or a sim is replaced; a change makes BindClimate run again
    std::function<void(const char*)> failClimate;   // health Failing, cause climate_cycles_fault (reason text); set by the stage
    // Binds `working` to the climate: Initialise (start spec, world seed) once per (sim, world revision, epoch), then
    // SetClimate. No cycles loaded = SetClimate(nullptr). Called at the top of CaptureSim, so before the week's Capture.
    void BindClimate(Draoi::HexWorld::Weather::WeatherSimulation& working);
    // Row 24c: after each LatchClimate. Logs one Warning per field on the rising edge of its clamp flag (naming the field and
    // the enabled cycle ids); silent while the clamp persists, re-armed when the field clears.
    void NoteClimateClamps(const Draoi::HexWorld::Weather::ClimateOffsets& offsets);
    // A drained kCycleChange: binds first (so a change queued before the first Capture still lands on an initialised set), maps to the
    // ClimateCycles mutators, one Info on success, one Warning when the cycle is gone (a reload removed it since the call).
    void ApplyCycleChange(Draoi::HexWorld::Weather::WeatherSimulation& working, const WeatherEntry& entry);
    // One gauge per cycle, cow.weather.cycle.<id>.wave, rebuilt whenever the loaded set changes (RegisterCycleGauges) and written once
    // per Capture on SimPU (WriteCycleGauges). A removed cycle's gauge is unregistered, so none goes stale.
    void RegisterCycleGauges();
    void UnregisterCycleGauges();
    void WriteCycleGauges(uint32_t day);
    std::vector<Dia::Core::StringCRC> cycleGaugeNames;
    std::vector<Dia::Observation::Metric::Gauge*> cycleGauges;

    IBiomeSeasonalBaseline* baselineProvider = nullptr;
    IHydrologyInputsProvider* hydrologyProvider = nullptr;

    // Seams the stage wires: health cause set/clear and the WeatherUpdated publisher (week, season).
    std::function<void(const char*)> reportDegraded;
    std::function<void()> clearDegraded;
    std::function<void(uint64_t, Draoi::HexWorld::Weather::Season)> publishWeather;
    // Called once per APPLIED step, right after publishWeather (never for a discarded step): the committed sim and its
    // week. SimPU. The module hangs the history events and metrics here.
    std::function<void(const Draoi::HexWorld::Weather::WeatherSimulation&, uint64_t)> onCommitted;

    // SimPU: the input for a revision becomes current (older ones are dropped beyond a short history), or none is.
    void Publish(uint32_t revision, std::shared_ptr<const SpinUpInput> input);
    void Invalidate();

    // Settings copied into each world's SpinUpInput when it is announced (SimPU only).
    Draoi::HexWorld::Weather::WeatherParameters params;
    const Draoi::HexWorld::BiomeRegistry* registry = nullptr;
    uint32_t spinupWeeks = kDefaultSpinupWeeks;

    // Test seam: called on the job thread after each spin-up week with the 0-based week index just completed.
    std::function<void(uint32_t)> onSpinUpWeek;
    // Test seam: as onSpinUpWeek, with the spin-up sim (its committed climate offsets are that week's latched ones).
    std::function<void(uint32_t, const Draoi::HexWorld::Weather::WeatherSimulation&)> onSpinUpWeekSim;
    // Initialises `out` for a world (SimPU): the chosen start spec (preset, then config, else warm), the seed, the region map.
    // False when nothing is loaded or Initialise refuses.
    bool InitialiseClimateFor(Draoi::HexWorld::Weather::ClimateCycles& out, const Draoi::HexWorld::Weather::WeatherTerrain& terrain,
                              uint64_t seed, const std::vector<uint16_t>& regionOfCell);

private:
    bool InitialiseImpl(Draoi::HexWorld::Weather::WeatherSimulation& sim, const WorldStep::WorldView& world,
                        WeatherStageBase::CauseCode& cause, bool spinUp);
    std::shared_ptr<const SpinUpInput> Find(uint32_t revision) const;

    void BuildBaseline(const Draoi::HexWorld::Weather::WeatherSimulation& sim, WeatherLatch& latch);
    bool FillSeasonBaseline(const Draoi::HexWorld::Weather::WeatherSimulation& sim, Draoi::HexWorld::Weather::Season season,
                            Dia::Core::Containers::DynamicArray<float>& out);

    const Draoi::HexWorld::Weather::WeatherSimulation* mClimateBoundSim = nullptr;   // identity only, never dereferenced
    uint32_t mClimateBoundRevision = 0;
    uint32_t mClimateBoundEpoch = 0;
    bool mClimateBound = false;
    bool mClimateClamped[3] = { false, false, false };   // temperature, evaporation, wind shift

    std::vector<bool> mClampLogged;        // [biome * 4 + season], sized by registry Count()
    bool mFallbackLogged = false;
    bool mGenesisRejectLogged = false;
    bool mProviderLogged = false;
    bool mBaselineDegraded = false;

    struct Coupling
    {
        uint32_t revision = 0;
        IHydrologySpinUpHost* host = nullptr;
        void* ticket = nullptr;
        CoupledDecision decision = CoupledDecision::kPending;
    };
    static constexpr size_t kCouplingHistory = 8;
    Coupling* FindCoupling(uint32_t revision);   // caller holds mLock

    mutable std::mutex mLock;
    std::vector<Coupling> mCouplings;
    std::vector<std::pair<uint32_t, std::shared_ptr<const SpinUpInput>>> mInputs;
    std::atomic<uint32_t> mLatestRevision{0};   // 0 = none; a job whose revision differs has been superseded
};

namespace Detail {
struct HooksHolder
{
    WeatherHooks hooks;
};
} // namespace Detail

class WeatherStage : private Detail::HooksHolder, public WeatherStageBase
{
public:
    // How a spin-up job runs. kThread is the default (the base's worker thread); kSynchronous runs the job inside
    // OnWorldComplete; kManual queues it until RunNextJob (tests that control job timing); kJobSystem hands the job to the
    // submitter (production: JobSystemService TrySubmit, tag 'world') and runs it inline with one Warning when the
    // submitter is missing or refuses (a job is never dropped). kCappedLauncher runs the job as a deferred step on the
    // shared launcher (the same strict worker cap as the weekly step); with no launcher it falls back to the kJobSystem
    // path with one Warning.
    enum class LaunchMode : uint8_t { kThread, kSynchronous, kManual, kJobSystem, kCappedLauncher };
    // Takes ownership of the function; true = accepted (it will run exactly once on another thread), false = refused
    // (the function must not have run).
    typedef std::function<bool(std::function<void()>)> JobSubmitter;

    WeatherStage();
    ~WeatherStage() override
    {
        hooks.Invalidate();   // a running spin-up job sees it between weeks, so the base joins promptly
        WaitForPoolJobs();
        DrainLauncherTokens();
        hooks.UnregisterCycleGauges();
    }

    // Polls the spin-up slot (base) and then releases the launcher tokens of finished capped spin-ups. SimPU only.
    void Update();
    // Test seam: capped spin-up launches not yet released.
    uint32_t LiveLauncherTokens() const;
    void SetLauncherSource(ILauncherSource* source) { mLauncherSource = source; }

    void SetLaunchMode(LaunchMode mode) { mMode = mode; }
    void SetJobSubmitter(JobSubmitter submitter) { mSubmitter = std::move(submitter); }
    size_t QueuedJobCount() const { return mQueued.size(); }
    bool RunNextJob();   // kManual: runs the oldest queued job; false if none
    // Test seam: with a spin-up host attached the launch waits for the next Update (so every subscriber of the announce,
    // Hydrology included, has published its input first); true while one is waiting.
    bool HasDeferredLaunch() const { return mDeferred.active; }

    // Spin-up settings (Task 4 loads the parameters from the sidecar; until then the module leaves the defaults).
    void SetWorldSource(IWeatherWorldSource* source) { mSource = source; }
    void SetParameters(const Draoi::HexWorld::Weather::WeatherParameters& params) { hooks.params = params; }
    void SetRegistry(const Draoi::HexWorld::BiomeRegistry* registry) { hooks.registry = registry; }
    bool HasRegistry() const { return hooks.registry != nullptr; }
    const Draoi::HexWorld::BiomeRegistry* GetRegistry() const { return hooks.registry; }
    // The record spec used both for pending-blob validation (base) and for decoding a committed record in Restore.
    void SetSaveSpec(const WorldStep::RecordSpec* spec) { hooks.saveSpec = spec; SetRecordSpec(spec); }
    void SetSpinupWeeks(uint32_t weeks) { hooks.spinupWeeks = weeks; }
    // Providers are borrowed (null = none); read only inside Capture on SimPU.
    void SetBaselineProvider(IBiomeSeasonalBaseline* provider) { hooks.baselineProvider = provider; }
    void SetHydrologyProvider(IHydrologyInputsProvider* provider) { hooks.hydrologyProvider = provider; }
    IHydrologyInputsProvider* GetHydrologyProvider() const { return hooks.hydrologyProvider; }
    // The coupled spin-up host (null = Weather spins up alone). Borrowed; SimPU only. Snapshotted into each world's
    // SpinUpInput at OnWorldComplete, so the spin-up job never reads this member.
    void SetHydrologySpinUpHost(IHydrologySpinUpHost* host) { hooks.hydrologySpinUpHost = host; }
    IHydrologySpinUpHost* GetHydrologySpinUpHost() const { return hooks.hydrologySpinUpHost; }
    // SimPU-readable (thread-safe): how the coupling for a revision went. Pending until BeginSpinUp answers (or the revision
    // is unknown); Taken = a ticket is held (or was completed); Null = no host or the host declined; Cancelled = destroyed.
    CoupledDecision CoupledSpinUpDecision(uint32_t revision) const { return hooks.GetCoupledDecision(revision); }
    bool HasBaselineProvider() const { return hooks.baselineProvider != nullptr; }   // for the debug info query
    // Called after commit with the step's week and season; the module posts WeatherUpdated on the bus.
    void SetPublishSeam(std::function<void(uint64_t, Draoi::HexWorld::Weather::Season)> fn) { hooks.publishWeather = std::move(fn); }
    // Called once per applied step with the committed sim and its week (after the publish seam); null clears it.
    void SetCommitObserver(std::function<void(const Draoi::HexWorld::Weather::WeatherSimulation&, uint64_t)> fn) { hooks.onCommitted = std::move(fn); }
    void SetSpinUpWeekObserver(std::function<void(uint32_t)> observer) { hooks.onSpinUpWeek = std::move(observer); }
    void SetSpinUpWeekSimObserver(std::function<void(uint32_t, const Draoi::HexWorld::Weather::WeatherSimulation&)> observer)
    {
        hooks.onSpinUpWeekSim = std::move(observer);
    }

    // Loads the parameter sidecar (strict, against the registry's biome ids, active packs applied). Any fault puts the
    // stage in Failing naming the dotted key (cause parameter_fault), permanently: it never becomes ready, no fallback.
    // Needs SetRegistry first. SimPU, before the first world is announced.
    bool LoadParameters(IWeatherSidecarSource& source, const std::vector<Json::Value>& packs, ParamError& err);
    // Loads the influence kinds file and its sidecar (strict, no fallback). Any fault puts the stage in Failing (cause
    // influence_kinds_fault, reason = the record and field) and it never becomes ready. `fileName` names the file in the
    // error. SimPU, before the first world is announced.
    bool LoadInfluenceKinds(IWeatherSidecarSource& data, IWeatherSidecarSource& sidecar, const char* fileName);
    // cow.weather.records (the kit's records hook) over the influence kinds file. The reload is queued and applied at Capture,
    // strictly (R1): a bad file or a removal of a kind still used by a live influence keeps the old catalogue, puts the stage in
    // Failing (cause influence_kinds_fault) and a later good reload recovers it. The sources given to LoadInfluenceKinds must
    // outlive the stage. SimPU only.
    bool QueueReloadInfluenceKinds();
    Debug::RecordsCommandHelper& InfluenceKindRecords() { return mRecords; }
    // The last kinds fault in words (file, record, field, reason); empty when the last load or reload was good.
    const std::string& LastInfluenceKindsError() const { return mKindsError; }

    // ---- climate cycles (climate-cycles Feature 8). SimPU only ----
    // Loads the cycle file and its sidecar (strict, R1). Loaded: the cycles are active from the next Capture. Missing (the data
    // source cannot be read: the file is optional): no cycles, one Info, health untouched. Invalid (bad data file or sidecar):
    // no cycles, health Failing (cause climate_cycles_fault, reason = the offending path), one Error naming file, path and
    // reason. `fileName` names the file in the error. Before the first world is announced.
    Draoi::HexWorld::Weather::ClimateCycleLoadStatus LoadClimateCycles(IWeatherSidecarSource& data, IWeatherSidecarSource& sidecar,
                                                                       const char* fileName);
    // Queues a strict reload of the cycle file for the next Capture (never mid-Run). A bad file keeps the previous set, puts the
    // stage in Failing (cause climate_cycles_fault) and a later good reload recovers it. The sources given to LoadClimateCycles
    // must outlive the stage. A good reload re-initialises the cycles (start spec, weights) at that Capture.
    // The cow.weather.records command is single-target (the kinds file), so no command is registered for this; the weather-debug
    // plan adds the `reload target:cycles` params action over this queue entry.
    bool QueueReloadClimateCycles();
    // Queues one runtime change to a cycle (enable, disable, pin, unpin, start), applied at the next Capture, never mid-Run. False
    // (one Warning, nothing queued) for an unknown cycle id, no loaded cycles or a full queue. A Pin/Start value at or past the cycle's
    // period is reduced modulo the period with one Warning. A good reload resets the runtime changes to the start spec.
    bool QueueCycleChange(const CycleChange& change);
    // The module's parsed `climate` config block (start spec and file). Set before the first world; read at Capture.
    void SetClimateConfig(const Draoi::HexWorld::Weather::ClimateConfig& config) { hooks.climateConfig = config; ++hooks.climateEpoch; }
    const Draoi::HexWorld::Weather::ClimateConfig& GetClimateConfig() const { return hooks.climateConfig; }
    // The last cycle-file fault in words (file, path, reason); empty when the last load or reload was good.
    const std::string& LastClimateCyclesError() const { return mClimateError; }
    uint32_t ClimateCycleCount() const { return hooks.climateSet.cycles.Size(); }   // cycles in the loaded file
    uint64_t ClimateCyclesHash() const { return Draoi::HexWorld::Weather::HashClimateCycles(hooks.climateSet); }
    // The runtime object (read-only; tests and the debug report). Cycle count 0 until bound at a Capture.
    const Draoi::HexWorld::Weather::ClimateCycles& GetClimate() const { return hooks.climate; }
    // The day of the latest Capture (the day the committed climate offsets were latched for); 0 before any. `info what:cycles` default.
    uint32_t LastCaptureDay() const { return hooks.lastCaptureDay; }
    // True when the loaded cycle file has a cycle with this id (the check QueueCycleChange makes, for a command's error wording).
    bool HasClimateCycle(Dia::Core::StringCRC id) const
    {
        for (uint32_t i = 0; i < hooks.climateSet.cycles.Size(); ++i)
        {
            if (hooks.climateSet.cycles[i].id == id) { return true; }
        }
        return false;
    }

    // ---- influences (weather-influence Feature 7). SimPU only ----
    // NotReady (nothing added) before a spun-up world or when the stage is Failing. Rules come from the current parameters
    // snapshot and the catalogue; a step already in flight is not changed (the book is latched by copy at Capture).
    Draoi::HexWorld::Weather::InfluenceResult AddInfluence(const Draoi::HexWorld::Weather::InfluenceDesc& desc);
    bool RemoveInfluence(Draoi::HexWorld::Weather::InfluenceId id);   // one Info on success
    // For the weather metrics, read at the applied-step write on SimPU: the live book size and the running count of
    // rejected AddInfluence calls.
    uint32_t InfluenceCount() const { return hooks.book.Count(); }
    uint32_t InfluencesRejectedCount() const { return hooks.influencesRejected; }
    // Rejected AddInfluence calls per source system (16 sources, then 'other').
    uint32_t RejectedSourceCount() const { return hooks.rejectSourceCount; }
    const Dia::Core::StringCRC& RejectedSource(uint32_t i) const { return hooks.rejectBySource[i].source; }
    uint32_t RejectedBySource(uint32_t i) const { return hooks.rejectBySource[i].count; }
    uint32_t RejectedOther() const { return hooks.rejectOther; }
    // Live book pooled-cell use for `info memory`.
    uint32_t InfluencePooledCells() const { return hooks.book.PooledCells(); }
    void ListInfluences(Dia::Core::Containers::DynamicArray<Draoi::HexWorld::Weather::InfluenceInfo>& out) const { hooks.book.List(out); }
    uint32_t GetInfluenceRevision() const { return hooks.book.Revision(); }
    // Save and load (weather-influence Feature 4 participant). Validate: consistency only, mutates nothing; a record with
    // no `influences` key is valid (an older save). err.key names the failing key.
    bool ValidateInfluenceBlock(const Json::Value& record, Draoi::HexWorld::Weather::InfluenceCodecError& err) const;
    // Written into the weather record by the participant (the whole book, kind ids as text). false: nothing written.
    bool EncodeInfluenceBlock(Json::Value& out) const;
    // A loaded save replaces the live book: clears it before the restore runs (a discarded restore leaves it empty).
    void ClearInfluencesForLoad() { ++hooks.loadCount; hooks.ClearBook("save load"); }
    // Bumped (SimPU) on every save load; the module drops its influence previews when it changes (smoothing AC 29).
    uint32_t LoadCount() const { return hooks.loadCount; }
    // The latched-parameter snapshot (the loaded sidecar, else the handed-in struct). SimPU.
    void SnapshotParameters(Draoi::HexWorld::Weather::WeatherParameters& out) const { hooks.SnapshotParameters(out); }
    // Climate block (weather-save 16a, climate-cycles AC 34-35). Validate: consistency only, mutates nothing; an absent block is valid.
    bool ValidateClimateBlock(const Json::Value& record, Draoi::HexWorld::Weather::ClimateCodecError& err) const;
    // The committed cycle state (phases, enabled, pins), as it stands after the latest Capture. false: nothing written (no cycles
    // loaded or not bound yet), so no block is saved.
    bool EncodeClimateBlock(Json::Value& out) const;
    const Draoi::HexWorld::Weather::InfluenceBook& GetInfluenceBook() const { return hooks.book; }
    // For the influence command: the kind rows (validate a kind, default falloff) and the current generic caps (max_strength).
    const Draoi::HexWorld::Weather::InfluenceKindCatalogue& GetInfluenceCatalogue() const { return hooks.catalogue; }
    Draoi::HexWorld::Weather::InfluenceRules GetInfluenceRules() const;
    // Removes every influence of `system` (returns how many). Same book call the C++ API would make.
    uint32_t RemoveInfluencesBySource(Dia::Core::StringCRC system);   // one Info when anything was removed
    // Removes every influence (returns how many); one Info when the book was not empty.
    uint32_t ClearInfluences() { const uint32_t n = hooks.book.Count(); hooks.ClearBook("clear command"); return n; }

    const WeatherParameterStore& Parameters() const { return hooks.store; }
    uint64_t ParametersHash() const { return hooks.store.Hash(); }
    // The live parameter file for cow.weather.params (null until loaded; replaced by a Load, so re-fetch after one).
    Dia::Attribute::ParameterFile* ParameterFile() { return hooks.store.File(); }

    // ---- queue API (SimPU, any time; entries apply in arrival order at the next Capture, before the step latches) ----
    // false = refused: invalid (err names the key; nothing queued) or the 128-entry queue is full (one Warning, Degraded).
    bool QueueParameterSet(const char* dottedKey, float value, ParamError& err);
    bool QueueParameterOverrides(const Json::Value& pack, ParamError& err);   // lenient pack, atomic when drained
    // Applies a pack to the live parameters now (SimPU, between Capture calls), lenient and atomic like the queued form, and
    // hands the pack's warnings back. Takes effect at the next Capture (the step latches its parameters there) and at the
    // next announced world's spin-up snapshot. Used by the asset-bundle participant, which needs Capture-after-Apply.
    bool ApplyParameterPackNow(const Json::Value& pack, std::vector<std::string>* warnings, ParamError& err);
    bool QueueReload();
    bool QueueForcing(const Draoi::HexWorld::Weather::WeatherForcing& forcing);
    bool QueueRegionForcing(const Draoi::HexWorld::Weather::WeatherForcing& forcing,
                            const Dia::Core::Containers::DynamicArray<uint32_t>& cells);
    bool QueueBiomeChange(uint32_t cell, Draoi::HexWorld::BiomeIndex biome);
    bool QueuePreset(WeatherPreset&& preset);
    bool QueueStateReplace(const WeatherStateRecord& record);
    bool QueueClearWindOverrides();

    // A world revision was announced: copies the world into a SpinUpInput and starts the spin-up. SimPU only.
    void OnWorldComplete(uint32_t revision);
    // The world failed: drops every held input and the sims. SimPU only.
    void OnWorldFailed();

    WeatherSnapshot GetSnapshot() const;
    // The readable (committed) sim, or null before a sim exists for the target world. SimPU only; do not hold across a
    // Capture. For the debug explainer (needs terrain, neighbours and the latched baseline, which the snapshot omits).
    const Draoi::HexWorld::Weather::WeatherSimulation* CommittedSim() const
    {
        const Draoi::HexWorld::Weather::WeatherSimulation* sim = ReadableSim();
        return (sim != nullptr && sim->IsInitialised()) ? sim : nullptr;
    }
    // Commit counter for readers that cache derived data (see WeatherHooks::commitCount).
    uint64_t CommitCount() const { return hooks.commitCount; }
    // Number of StateReplace entries applied so far (a change means the committed state was swapped wholesale).
    uint32_t StateReplaceCount() const { return hooks.stateReplaceCount; }
    // For WorldCellFields::SetReadsForbiddenFlag: true while the step runs. Valid for the stage's lifetime.
    const bool* StepRunningFlag() const { return &hooks.stepRunning; }

protected:
    // First step of Stop: cancels a running spin-up job (it checks between weeks) before the base joins it.
    void UnregisterStage() override
    {
        ClearDeferredLaunch();
        hooks.Invalidate();
        WaitForPoolJobs();   // pool jobs are not the base's mJob: Stop must not return while one still touches the stage
        DrainLauncherTokens();   // same for capped-launcher jobs: cancelled between weeks, then waited and released
    }
    void LaunchJob(uint32_t revision, uint32_t generation, const WorldStep::WorldView& world) override;

private:
    bool ReadKinds(IWeatherSidecarSource& data, IWeatherSidecarSource& sidecar, const char* fileName,
                   Draoi::HexWorld::Weather::InfluenceKindCatalogue& into, Draoi::HexWorld::Weather::InfluenceKindError& kerr);
    Debug::RecordReloadResult ReloadInfluenceKinds();

    Debug::RecordsCommandHelper mRecords{World::kWeather};
    IWeatherSidecarSource* mKindsData = nullptr;
    IWeatherSidecarSource* mKindsSidecar = nullptr;
    std::string mKindsFile;
    std::string mKindsError;
    std::string mKindsReason;   // "record.field": the Failing health reason
    bool ReadClimateSources(IWeatherSidecarSource& data, IWeatherSidecarSource& sidecar, Json::Value& dataJson,
                            Json::Value& sidecarJson, bool& dataMissing, std::string& error);
    void ReloadClimate();   // applied at Capture (kReloadClimate)
    IWeatherSidecarSource* mClimateData = nullptr;
    IWeatherSidecarSource* mClimateSidecar = nullptr;
    std::string mClimateFile;
    std::string mClimateError;
    bool Push(const WeatherEntry& entry, bool usedSlot);   // Enqueue; hands the side-store slot back when refused

    void WaitForPoolJobs();
    void LaunchViaPool(uint32_t revision, uint32_t generation, const WorldStep::WorldView& world, bool launcherMissing);
    void LaunchViaLauncher(Dia::DeferredStep::IStepLauncher& launcher, uint32_t revision, uint32_t generation,
                           const WorldStep::WorldView& world);
    void ReapLauncherTokens();    // releases finished tokens (and drops those of a swapped-out launcher)
    void DrainLauncherTokens();   // waits for every live token, then releases it
    void FreeLauncherSlot(uint32_t index);

    class SpinUpStep;   // IDeferredStep adapter over RunJob (defined in the .cpp)
    static constexpr uint32_t kMaxLauncherTokens = 4;
    struct LiveToken
    {
        SpinUpStep* step = nullptr;   // owned; null = slot free
        Dia::DeferredStep::LaunchToken token;
        Dia::DeferredStep::IStepLauncher* launcher = nullptr;   // the launcher that issued the token
        uint64_t sequence = 0;
    };
    LiveToken mLive[kMaxLauncherTokens];
    uint64_t mLiveSequence = 0;
    ILauncherSource* mLauncherSource = nullptr;

    IWeatherWorldSource* mSource = nullptr;
    JobSubmitter mSubmitter;
    std::mutex mPoolLock;
    std::condition_variable mPoolCv;
    uint32_t mPoolActive = 0;   // pool jobs submitted and not yet finished (guarded by mPoolLock)
    LaunchMode mMode = LaunchMode::kThread;
    std::vector<std::function<void()>> mQueued;

    // The coupled launch waiting for the next Update (SimPU only). Cleared by supersede, cancel, failure and Stop.
    struct DeferredLaunch
    {
        bool active = false;
        uint32_t revision = 0;
        uint32_t generation = 0;
        WorldStep::WorldView world;
    };
    DeferredLaunch mDeferred;
    void PollDeferredLaunch();
    void NoteNotCoupled(uint32_t revision);
    void LaunchNow(uint32_t revision, uint32_t generation, const WorldStep::WorldView& world);
    // Drops a waiting launch; its revision's coupling decision becomes Null so a waiting Hydrology launches alone.
    void ClearDeferredLaunch();
};

} // namespace Weather
} // namespace CoW
