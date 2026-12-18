// The hydrology world-step stage: WorldStepStageBase instantiated over the Draoi hydrology simulation (Task 11 skeleton).
// Mirrors WeatherStage. Parameters (Task 13) are here; ingest (Task 17), spin-up (Tasks 18-19), the module (Task 16) come later.
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-module.md
#pragma once

#include <DiaCore/Json/external/json/json.h>
#include <DiaDeferredStep/IStepLauncher.h>
#include <DiaCore/Strings/String256.h>
#include <DraoiHexWorld/BiomeRegistry.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <DraoiHexWorldHydrology/HydrologySnapshot.h>
#include <World/Hydrology/HydrologyCause.h>
#include <World/Hydrology/HydrologyEntry.h>
#include <World/Hydrology/HydrologyInputResolver.h>
#include <World/Hydrology/HydrologyParameterStore.h>
#include <World/Hydrology/HydrologyStepLatch.h>
#include <World/Hydrology/SinkTable.h>
#include <World/Weather/HydrologySpinUpHost.h>
#include <World/WorldStep/WorldStepStageBase.h>

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace CoW {
namespace Hydrology {

typedef WorldStep::WorldStepStageBase<Draoi::HexWorld::Hydrology::HydrologySimulation, HydrologyEntry, HydrologyStepLatch>
    HydrologyStageBase;

// Where the stage reads the world from. The module adapts WorldGenerationModule (Task 17); tests hand-build terrain.
// SimPU only. Fills `view` (width, height, present; revision is pre-set by the caller) and `terrain`; false = no world,
// with `err` naming the reason when the world was rejected.
class IHydrologyWorldSource
{
public:
    virtual ~IHydrologyWorldSource() {}
    virtual bool GetWorld(WorldStep::WorldView& view, Draoi::HexWorld::Hydrology::HydrologyTerrain& terrain,
                          Dia::Core::Containers::String256& err) = 0;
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

// What the spin-up job reads: an immutable copy taken on SimPU when the world was announced.
struct HydrologySpinUpInput
{
    Draoi::HexWorld::Hydrology::HydrologyTerrain terrain;
    Draoi::HexWorld::Hydrology::HydrologyParameters params;
    // Spin-up request, copied on SimPU at announce. The driver is the job's OWN copy (ForWeek writes mutable caches, so the
    // job must never share the live driver with SimPU); null = coupled spin-up would be needed, which is not available
    // (D6), so the start is seed-only.
    std::shared_ptr<const Draoi::HexWorld::Hydrology::FixedWaterInput> driver;
    uint32_t spinupWeeks = 0;
    float startColdness = 0.0f;   // uniform coldness of the start phase for the phase seed, 0..1
};

class HydrologyHooks : public HydrologyStageBase::Hooks
{
public:
    typedef Draoi::HexWorld::Hydrology::HydrologySimulation Sim;

    // Initialise + phase seed + (alone) spin-up on the fixed driver. Job thread.
    bool InitialiseSim(Sim& sim, const WorldStep::WorldView& world, HydrologyStageBase::CauseCode& cause) override
    {
        return InitialiseImpl(sim, world, cause, true);
    }
    // Restore: the saved record replaces the state, so no seed and no spin-up.
    bool InitialiseSimForRestore(Sim& sim, const WorldStep::WorldView& world, HydrologyStageBase::CauseCode& cause) override
    {
        return InitialiseImpl(sim, world, cause, false);
    }
    bool InitialiseImpl(Sim& sim, const WorldStep::WorldView& world, HydrologyStageBase::CauseCode& cause, bool spinUp);
    // The revision whose spin-up was requested but failed or was cut short (0 = none). Job writes, SimPU reads.
    uint32_t IncompleteRevision() const { return mIncompleteRevision.load(std::memory_order_acquire); }
    // TEST HOOK: called on the job thread with the weeks done before each spin-up week; true cuts the spin-up short
    // without superseding the revision.
    std::function<bool(uint32_t)> spinUpCancelProbe;
    bool ExtraReady() const override { return HasWaterInput(); }
    // Restore step 3: `basin_count` must be an integer within the world's own basin table (and the record cap). The exact
    // working-basin count is checked by sim.RestoreCommitted's array-length validation (a mismatch discards the restore).
    // Also compares the saved world_hash with the world's content hash, only when BOTH are non-zero (absent skips the check).
    // false = discard; ExtraCountMismatchReason names both values for the one discard Warning.
    bool ExtraCountMatches(const Json::Value& record, const WorldStep::WorldView& world) const override;
    const char* ExtraCountMismatchReason() const override { return mMismatchReason; }
    // Restore step 4: DecodeRecord against saveSpec/registry, then sim.RestoreCommitted (committed fields, basins, biome, week).
    bool RestoreCommitted(Sim& sim, const Json::Value& record) override;
    // Pending blob: the working set (the in-flight step's result) after the kit header; the committed set is not touched.
    void WritePendingFields(Json::Value& blob, const Sim& sim) override;
    // Pending blob: decode (arrays against the active sim's counts, finite totals), then sim.RestoreCompleted fills the working
    // set. The base re-arms the captured day, step validity and revision from step_day. false = the stage is not ready.
    bool RestorePending(Sim& sim, const Json::Value& blob, const Json::Value& committed) override;
    const WorldStep::RecordSpec* saveSpec = nullptr;   // borrowed from the save participant
    bool LatchInputs(HydrologyStepLatch& latch, Dia::DeferredStep::StepKey key) override;
    void ApplyEntry(Sim& working, HydrologyStepLatch& latch, const HydrologyEntry& entry) override;
    void RunStep(Sim& working, const HydrologyStepLatch& latch, Dia::ParallelExecutor::IParallelExecutor& executor) override;
    void PublishCommit(const Sim& committed, uint32_t stepDay) override;
    void CaptureSim(Sim& working, HydrologyStepLatch& latch) override;
    void CommitSim(Sim& sim, uint32_t stepDay) override;

    bool HasWaterInput() const { return weatherView != nullptr || fixedInput != nullptr; }

    // The step's parameters: a ParamBinding snapshot of the loaded sidecar. TEST HOOK: when no sidecar was loaded (the stage
    // suites that hand the stage a parameter struct through SetParametersForTest) a copy of `params`. A production stage that
    // failed its load never steps, so the fallback is never reached there.
    void SnapshotParameters(Draoi::HexWorld::Hydrology::HydrologyParameters& out) const
    {
        if (store.IsLoaded()) { store.Snapshot(out); } else { out = params; }
    }

    // SimPU: the spin-up input for a revision becomes current (an older one is dropped).
    void Publish(uint32_t revision, std::shared_ptr<const HydrologySpinUpInput> input);
    void Invalidate();
    // A restore was applied to the revision whose input is current (SimPU, from RestoreCommitted); Publish/Invalidate clear it.
    void NoteRestored()
    {
        std::lock_guard<std::mutex> guard(mLock);
        mRestoredRevision = mInputRevision;
    }
    bool IsRestoredRevision(uint32_t revision) const
    {
        std::lock_guard<std::mutex> guard(mLock);
        return revision != 0 && mRestoredRevision == revision;
    }
    // The spin-up input published for `revision`, or null (none, or a different revision). Any thread (coupled spin-up).
    std::shared_ptr<const HydrologySpinUpInput> FindInput(uint32_t revision) const
    {
        std::lock_guard<std::mutex> guard(mLock);
        return mInputRevision == revision ? mInput : nullptr;
    }
    // What the latest InitialiseSim handed the sim (job thread writes, any thread reads; tests and debug).
    Draoi::HexWorld::Hydrology::HydrologyParameters LastInitialiseParameters() const
    {
        std::lock_guard<std::mutex> guard(mLock);
        return mLastInitParams;
    }

    // Hydrology-debug task 24: the water input of the latest APPLIED (committed) week, for `cow.hydro.state` and a headless
    // `cow.hydro.balance weeks=N`. Latched at LatchInputs (mean over the cells), promoted at CommitSim; SimPU only.
    struct AppliedInput
    {
        bool  valid = false;          // a step has been applied for the current world
        bool  fromWeather = false;    // the weather view fed it (else the fixed driver)
        float meanWater = 0.0f;       // mean waterToGround per cell
        float meanTemperature = 0.5f; // mean temperature per cell, 0..1
    };
    AppliedInput lastAppliedInput;

    HydrologyParameterStore store;
    Draoi::HexWorld::Hydrology::HydrologyParameters params;                // test hook value, see SnapshotParameters
    Draoi::HexWorld::Hydrology::HydrologyParameters lastLatchedParams;     // what the latest Capture latched (SimPU; tests, debug)
    bool hasLatchedParams = false;                                         // a Capture has latched lastLatchedParams
    // The ParameterFile::Hash() of the snapshot the latest Capture latched, and of the one the committed state was computed
    // under (set at Commit). The save writes the committed one, so a reload applied for a step still in flight, or queued and
    // not applied, never reaches a record whose state predates it. Cleared with the world; the live hash stands in until a step commits.
    uint64_t latchedParamsHash = 0;
    uint64_t committedParamsHash = 0;
    bool hasCommittedParamsHash = false;
    // Biome edits applied at Capture and dropped only when the step commits, so a retried Capture re-applies them
    // and a discarded step does not lose them. Cleared with the world (a new world's cells are not the old ones).
    Dia::Core::Containers::DynamicArray<Draoi::HexWorld::Hydrology::BiomeEdit> pendingEdits;
    // Called after a drained entry changed the parameter values: (reloadOrPack). The stage refreshes the params hash and,
    // for a reload or pack, tells the base the saved-hash warning no longer applies.
    std::function<void(bool)> paramsChanged;
    // True once a sim exists for the target world (the stage wires ReadableSim() != nullptr). Before that an init-only value
    // simply feeds the first Initialise, so nothing is deferred.
    std::function<bool()> hasSim;
    // After a pack or reload: one Warning listing the init-only keys it changed (store.LastDeferredKeys()), when a sim is running.
    void WarnDeferred(const char* source);
    // Side store for pack payloads (HydrologyEntry::slot): a ring larger than the queue, so a slot still referenced by a
    // queued entry is never recycled (the base drops entries without telling the hooks, so release-on-drain would leak).
    static constexpr uint32_t kSlotCount = 256;
    uint32_t AcquireSlot() { const uint32_t s = mNextSlot; mNextSlot = (mNextSlot + 1) % kSlotCount; return s; }
    void RollbackSlot() { mNextSlot = (mNextSlot + kSlotCount - 1) % kSlotCount; }   // the last Acquire was never queued
    Json::Value& Slot(uint32_t slot) { return mSlots[slot % kSlotCount]; }
    void OnStopExtra() override;
    const Draoi::HexWorld::BiomeRegistry* registry = nullptr;
    const IWeatherWorkingView* weatherView = nullptr;                          // borrowed
    const Draoi::HexWorld::Hydrology::FixedWaterInput* fixedInput = nullptr;   // borrowed
    SinkTable sinks;
    const WorldStep::WorldView* worldView = nullptr;                           // the base's current world (set by the stage)
    uint32_t ingestedRevision = 0;                                             // last revision OnWorldComplete handled (0 = none); ingest is idempotent per revision

    // Health seams the stage wires.
    std::function<void(const char*)> reportDegraded;
    std::function<void()> clearDegraded;
    // Called once per APPLIED step after sim.Commit and SetCommittedWeek (never for a discarded step): the committed week.
    std::function<void(uint64_t)> publishHydrology;
    // Hydrology-debug task 26: called once per APPLIED step (same moment as publishHydrology) with the committed sim and its week.
    std::function<void(const Draoi::HexWorld::Hydrology::HydrologySimulation&, uint64_t)> onCommitted;
    // Counts committed-state replacements by a load (RestoreCommitted); the history events reset when it changes.
    std::atomic<uint32_t> stateReplaceCount{0};

private:
    mutable std::mutex mLock;
    std::atomic<uint32_t> mLatestRevision{0};      // the revision a running spin-up must still serve; 0 = none
    std::atomic<uint32_t> mIncompleteRevision{0};
    Draoi::HexWorld::Hydrology::HydrologyParameters mLastInitParams;
    uint32_t mInputRevision = 0;
    uint32_t mRestoredRevision = 0;   // guarded by mLock: the revision a restore was applied to (0 = none)
    AppliedInput mLatchedInput;         // the input of the step between Capture and Commit
    std::shared_ptr<const HydrologySpinUpInput> mInput;
    bool mDegradedByHooks = false;      // a Degraded cause set here and not yet cleared
    bool mViewOverDriverLogged = false;
    uint32_t mNextSlot = 0;
    Json::Value mSlots[kSlotCount];
    mutable char mMismatchReason[160] = "saved counts do not match the world";   // SimPU (Restore), set by ExtraCountMatches
};

namespace Detail {
struct HooksHolder
{
    HydrologyHooks hooks;
};
} // namespace Detail

class HydrologyStage : private Detail::HooksHolder, public HydrologyStageBase
{
public:
    // kThread is the base's worker thread; kSynchronous runs the spin-up job inside OnWorldComplete (tests).
    // kCappedLauncher runs it as a deferred step on the shared launcher (the same strict worker cap as the weekly step) with
    // the launcher's capped executor for RunFixed; with no launcher it runs inline with one Warning (a job is never dropped).
    enum class LaunchMode : uint8_t { kThread, kSynchronous, kCappedLauncher };

    HydrologyStage();
    ~HydrologyStage() override;

    // Polls the spin-up slot (base), releases finished launcher tokens, then re-evaluates the water-input fault. SimPU only.
    void Update();

    // The base replaces or deletes its sims inside Capture (promotion) and Commit (a world dropped mid-step), and the module
    // keeps a raw pointer to the committed sim for the hydro.* cell fields. The seam runs at the end of Capture, Commit and
    // OnWorldFailed (SimPU) so the owner can re-point that reader before anything reads again.
    void SetSimReplacedSeam(std::function<void()> fn) { mSimReplaced = std::move(fn); }
    void Capture(Dia::DeferredStep::StepKey key) override
    {
        HydrologyStageBase::Capture(key);
        NotifySimReplaced();
    }
    void Commit() override
    {
        HydrologyStageBase::Commit();
        NotifySimReplaced();
    }
    // A restore replaces (or, on a discard, drops) the active sim, and a pending blob that fails to apply drops it too. The base
    // methods are not virtual, so callers must go through HydrologyStage (the save participant does).
    WorldStep::RestoreResult Restore(const Json::Value& record)
    {
        const WorldStep::RestoreResult result = HydrologyStageBase::Restore(record);
        NotifySimReplaced();
        return result;
    }
    void DeserializePending(Dia::SaveGame::LoadContext& ctx) override
    {
        HydrologyStageBase::DeserializePending(ctx);
        NotifySimReplaced();
    }
    // ---- coupled spin-up (HexWorldHydrology coupled spin-up spec; Weather spins this stage up in the same job) ----
    // How Weather's coupling for a revision went (mirrors CoW::Weather::CoupledDecision; the module maps it and applies the
    // safety fallbacks: Weather faulted, or Weather has no spin-up for the revision, reads as kNull).
    enum class CoupledSpinUpState : uint8_t { kPending, kTaken, kNull, kCancelled };
    typedef std::function<CoupledSpinUpState(uint32_t revision)> CoupledSpinUpSource;
    // With a source set (Weather present) the alone spin-up job is NOT launched at announce: it waits at Update until the
    // revision's state is kNull or kCancelled. kTaken never launches alone (the result arrives through the host's
    // CompleteSpinUp); kPending keeps waiting. No source = launch at announce, exactly as before. SimPU.
    void SetCoupledSpinUpSource(CoupledSpinUpSource source) { mCoupledSource = std::move(source); }
    // The host Weather's spin-up job drives (owned by the stage; valid for its lifetime).
    CoW::Weather::IHydrologySpinUpHost* GetSpinUpHost();
    // false = the host refuses new coupled spin-ups (BeginSpinUp returns null) and, once this returns, no BeginSpinUp is still
    // reading the stage's registry. The module detaches on stop (a Weather job may still hold the host); true re-enables it.
    void SetSpinUpHostAttached(bool attached);
    // Test seams: alone-job launches so far, a launch still waiting on the coupling decision, coupled tickets not yet resolved.
    uint32_t AloneLaunchCount() const { return mLaunchCount; }
    bool HasDeferredLaunch() const { return mDeferred.active; }
    uint32_t LiveCoupledTickets() const;

    // Test seam: capped spin-up launches not yet released.
    uint32_t LiveLauncherTokens() const;
    void SetLauncherSource(ILauncherSource* source) { mLauncherSource = source; }

    void SetLaunchMode(LaunchMode mode) { mMode = mode; }
    // Spin-up length in weeks (clamped to 0..520; config validation is the module's job) and the start phase's uniform
    // coldness for the phase seed (clamped to 0..1, NaN = 0). Read at the next announced world.
    void SetSpinUpWeeks(uint32_t weeks) { mSpinUpWeeks = weeks > 520u ? 520u : weeks; }
    void SetStartColdness(float coldness) { mStartColdness = (coldness >= 0.0f && coldness <= 1.0f) ? coldness : (coldness > 1.0f ? 1.0f : 0.0f); }
    uint32_t SpinUpWeeks() const { return mSpinUpWeeks; }
    float StartColdness() const { return mStartColdness; }
    // TEST HOOK: see HydrologyHooks::spinUpCancelProbe.
    void SetSpinUpCancelProbeForTest(std::function<bool(uint32_t)> probe) { hooks.spinUpCancelProbe = std::move(probe); }
    void SetWorldSource(IHydrologyWorldSource* source) { mSource = source; }
    void SetRegistry(const Draoi::HexWorld::BiomeRegistry* registry) { hooks.registry = registry; }
    // The record spec the save participant resolved: the hooks decode against it and the base validates pending blobs with it.
    void SetSaveSpec(const WorldStep::RecordSpec* spec) { hooks.saveSpec = spec; SetRecordSpec(spec); }
    const Draoi::HexWorld::BiomeRegistry* GetRegistry() const { return hooks.registry; }
    // TEST HOOK: the parameters every step latches while no sidecar is loaded (SnapshotParameters). Ignored once LoadParameters
    // succeeded: the sidecar is then the only source.
    void SetParametersForTest(const Draoi::HexWorld::Hydrology::HydrologyParameters& params) { hooks.params = params; }

    // ---- parameters (Task 13). SimPU. Strict: no compiled defaults, no fallback ----
    // The sidecar source (borrowed, must outlive the stage's use: a queued reload reads it again) and the packs applied
    // after every load and reload (copied).
    void SetSidecarSource(IHydrologySidecarSource* source) { mSidecar = source; }
    void SetActivePacks(const std::vector<Json::Value>& packs) { hooks.store.SetActivePacks(packs); }
    // Loads the sidecar against the registry's biome ids (needs SetRegistry and SetSidecarSource first, before the first world
    // is announced). Any fault (missing file, bad default, violated constraint, unknown format, binding mismatch) puts the
    // stage in Failing (cause kParamLoadFailed, reason = the dotted key), logs one Error naming it, and the stage never
    // becomes ready: no fallback.
    bool LoadParameters(ParamError& err);
    const HydrologyParameterStore& Parameters() const { return hooks.store; }
    uint64_t ParametersHash() const { return hooks.store.Hash(); }
    // The params_hash a save writes: the hash of the parameters the committed state was computed under (D1).
    uint64_t CommittedParametersHash() const { return hooks.hasCommittedParamsHash ? hooks.committedParamsHash : hooks.store.Hash(); }
    // The live parameter file (null until loaded; replaced by a Load, so re-fetch after one).
    Dia::Attribute::ParameterFile* ParameterFile() { return hooks.store.File(); }
    // The water input of the latest applied week (valid = false before the first applied step of the current world).
    const HydrologyHooks::AppliedInput& LastAppliedInput() const { return hooks.lastAppliedInput; }
    // "weather" or "fixed": the latest applied week's source, else the configured one (a set view wins over a driver).
    const char* InputSourceName() const
    {
        const bool weather = hooks.lastAppliedInput.valid ? hooks.lastAppliedInput.fromWeather : hooks.weatherView != nullptr;
        return weather ? "weather" : "fixed";
    }
    // The parameters the latest sim Initialise received (the init-only values the running sim lives with).
    Draoi::HexWorld::Hydrology::HydrologyParameters LastInitialiseParameters() const { return hooks.LastInitialiseParameters(); }
    // What the latest Capture latched for its step.
    const Draoi::HexWorld::Hydrology::HydrologyParameters& LastLatchedParameters() const { return hooks.lastLatchedParams; }

    // The parameters Weather should see: what the latest Capture latched, or (before any step) the current values. SimPU.
    void ParametersForWeather(Draoi::HexWorld::Hydrology::HydrologyParameters& out) const
    {
        if (hooks.hasLatchedParams) { out = hooks.lastLatchedParams; } else { hooks.SnapshotParameters(out); }
    }

    // Water input. Borrowed pointers (null = none); a set view wins over a driver. Read only inside Capture on SimPU.
    void SetWeatherView(const IWeatherWorkingView* view) { hooks.weatherView = view; }
    void SetFixedInput(const Draoi::HexWorld::Hydrology::FixedWaterInput* driver) { hooks.fixedInput = driver; }

    // Sink providers (forwarded to the stage-owned table). false = refused (see SinkTable).
    bool RegisterSinkProvider(Dia::Core::StringCRC id, IWaterSinkProvider* provider) { return hooks.sinks.Register(id, provider); }
    bool UnregisterSinkProvider(Dia::Core::StringCRC id) { return hooks.sinks.Unregister(id); }
    const SinkTable& Sinks() const { return hooks.sinks; }

    // Called once per applied step with the committed week (after sim.Commit and SetCommittedWeek). The module posts
    // HydrologyUpdated{week} on the bus from here.
    void SetPublishSeam(std::function<void(uint64_t)> fn) { hooks.publishHydrology = std::move(fn); }
    // Hydrology-debug task 26: called once per applied step, after sim.Commit and SetCommittedWeek (never for a discarded
    // step), with the committed sim and its week (WeekOf(stepDay)). Same shape as WeatherStage::SetCommitObserver. SimPU.
    void SetCommitObserver(std::function<void(const Draoi::HexWorld::Hydrology::HydrologySimulation&, uint64_t)> fn)
    {
        hooks.onCommitted = std::move(fn);
    }
    // Number of saved states restored into the committed sim (a load); lets an observer reset its tracking.
    uint32_t StateReplaceCount() const { return hooks.stateReplaceCount.load(std::memory_order_relaxed); }

    // Queue API (SimPU; applied in arrival order at the next Capture, before the step latches).
    // false = refused: invalid (err names the key; nothing queued) or the 128-entry queue is full (one Warning, Degraded).
    // `dottedKey` is a scalar key (`freeze.rate`) or `hydro.biome.<column>.<BiomeId>` with the BiomeId's `Biome.` prefix
    // (`hydro.biome.soil_capacity.Biome.Grassland`). Strict: an unknown key or an out-of-range value is refused here.
    bool QueueParameterSet(const char* dottedKey, float value, ParamError& err);
    bool QueueParameterPack(const Json::Value& pack, ParamError& err);   // lenient pack, atomic when drained
    // Applies a pack to the live parameters now (SimPU, between Capture calls), lenient and atomic like the queued form, and
    // hands the pack's warnings back. Takes effect at the next Capture (the step latches its parameters there) and at the
    // next announced world's spin-up snapshot.
    bool ApplyPack(const Json::Value& pack, std::vector<std::string>* warnings, ParamError& err);
    // Reads the sidecar and names the init-only keys a reload would store but defer to the next world; changes nothing.
    // false + err when a reload would fail (unreadable or invalid sidecar). SimPU.
    bool PreviewReloadDeferredKeys(std::vector<std::string>& keys, ParamError& err) { return hooks.store.PreviewReload(keys, err); }
    bool QueueReload();   // re-reads the sidecar at the next Capture; a failure keeps the previous values (one Error)
    // false = queue full (one Warning, Degraded kQueueFull).
    bool QueueBiomeChange(uint32_t cell, Draoi::HexWorld::BiomeIndex biome);

    // A world revision was announced: copies terrain and parameters into a spin-up input and starts the spin-up. SimPU only.
    // Idempotent per revision. A source that rejects the world (non-empty `err`, or no world) makes the stage Failing
    // kInitFailed with an Error naming the reason and starts no job; an empty `err` means "superseded / nothing to ingest"
    // and is ignored with a Warning.
    void OnWorldComplete(uint32_t revision);
    void OnWorldFailed();
    // TEST HOOK: forgets the last ingested revision so the same revision can be ingested again (ingest is idempotent per revision).
    void ForgetIngestedRevisionForTest() { hooks.ingestedRevision = 0; }

    // A snapshot over the committed sim (empty: GetCellCount() == 0 before a sim exists for the target world). SimPU only; valid
    // until the next Commit, do not hold it across a Capture.
    Draoi::HexWorld::Hydrology::HydrologySnapshot GetSnapshot() const
    {
        const Draoi::HexWorld::Hydrology::HydrologySimulation* sim = CommittedSim();
        if (sim == nullptr) { return Draoi::HexWorld::Hydrology::HydrologySnapshot(); }
        Draoi::HexWorld::Hydrology::HydrologyParameters params;
        hooks.SnapshotParameters(params);
        return Draoi::HexWorld::Hydrology::HydrologySnapshot(*sim, params);
    }

    // The readable (committed) sim, or null before a sim exists for the target world. SimPU; not held across a Capture.
    const Draoi::HexWorld::Hydrology::HydrologySimulation* CommittedSim() const
    {
        const Draoi::HexWorld::Hydrology::HydrologySimulation* sim = ReadableSim();
        return (sim != nullptr && sim->IsInitialised()) ? sim : nullptr;
    }

protected:
    // The kit's blob check, plus the hydrology `totals` object (finite doubles, unsigned counters).
    bool ValidatePendingBlob(Dia::SaveGame::LoadContext& ctx) const override;
    // First step of Stop: cancels a running spin-up (it checks between weeks), then waits for the launcher tokens.
    void UnregisterStage() override
    {
        mDeferred = DeferredLaunch();
        hooks.Invalidate();
        DrainLauncherTokens();
    }
    void LaunchJob(uint32_t revision, uint32_t generation, const WorldStep::WorldView& world) override;

private:
    class SpinUpHost;   // IHydrologySpinUpHost over this stage (defined in the .cpp)
    void LaunchNow(uint32_t revision, uint32_t generation, const WorldStep::WorldView& world);
    void PollDeferredLaunch();
    // SimPU: the coupled spin-up for `revision` finished (Weather's result was accepted). Publishes the sim like an alone job's.
    void AcceptCoupledResult(std::unique_ptr<Draoi::HexWorld::Hydrology::HydrologySimulation> sim, uint32_t revision);
    struct DeferredLaunch
    {
        bool active = false;
        uint32_t revision = 0;
        uint32_t generation = 0;
        WorldStep::WorldView world;
    };
    DeferredLaunch mDeferred;
    CoupledSpinUpSource mCoupledSource;
    uint32_t mLaunchCount = 0;
    SpinUpHost* mHost = nullptr;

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

    // Failing kNoWaterInput (one Error) while no view and no driver is set; recovers once one is.
    void CheckWaterInput();
    void RejectWorld(uint32_t revision, const char* reason);

    bool Push(const HydrologyEntry& entry, bool usedSlot);   // Enqueue; hands the pack slot back when refused

    IHydrologyWorldSource* mSource = nullptr;
    IHydrologySidecarSource* mSidecar = nullptr;
    LaunchMode mMode = LaunchMode::kThread;
    uint32_t mSpinUpWeeks = 0;
    float mStartColdness = 0.0f;
    uint32_t mReportedIncomplete = 0;   // revision whose incomplete spin-up was already reported
    std::function<void()> mSimReplaced;
    void NotifySimReplaced() { if (mSimReplaced) { mSimReplaced(); } }
};

} // namespace Hydrology
} // namespace CoW
