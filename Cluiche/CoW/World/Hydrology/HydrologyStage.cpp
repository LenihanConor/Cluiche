#include <World/Hydrology/HydrologyStage.h>

#include <DiaDeferredStep/IDeferredStep.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Profile/DiaProfile.h>
#include <DiaObservation/Trace/DiaTrace.h>
#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorldHydrology/HydrologyRunner.h>
#include <Shared/CoWCalendar.h>
#include <World/Hydrology/HydrologyParameterRules.h>
#include <World/Hydrology/HydrologySaveFields.h>
#include <World/Hydrology/WeatherCommittedView.h>

#include <cstdio>
#include <cstring>

namespace CoW {
namespace Hydrology {

using Draoi::HexWorld::Hydrology::HydrologySimulation;

namespace {
constexpr uint64_t kWeeksPerYear = kWeeksPerSeason * kSeasonsPerYear;
// The capped executor of the spin-up step running on this thread (set by SpinUpStep::Run); null = a serial executor.
thread_local Dia::ParallelExecutor::IParallelExecutor* tSpinUpExecutor = nullptr;
}

void HydrologyHooks::Publish(uint32_t revision, std::shared_ptr<const HydrologySpinUpInput> input)
{
    std::lock_guard<std::mutex> guard(mLock);
    mInputRevision = revision;
    mInput = std::move(input);
    mRestoredRevision = 0;   // a (re)ingest: only a restore applied after it marks the revision restored
    mLatestRevision.store(revision, std::memory_order_release);
    mIncompleteRevision.store(0, std::memory_order_release);
}

void HydrologyHooks::Invalidate()
{
    std::lock_guard<std::mutex> guard(mLock);
    mInputRevision = 0;
    mInput.reset();
    mRestoredRevision = 0;
    mLatestRevision.store(0, std::memory_order_release);   // cancels a running spin-up between weeks
}

void HydrologyHooks::OnStopExtra()
{
    Invalidate();   // the spin-up input of the last visit must not seed a later one
    pendingEdits.RemoveAll();
    mNextSlot = 0;
    ingestedRevision = 0;
    for (Json::Value& slot : mSlots) { slot = Json::Value(); }
}

// Runs on the spin-up job thread: reads only the revision's immutable input.
// Initialise, phase seed, then (alone) the spin-up weeks on the fixed driver. Seed-only when no spin-up is requested or no
// driver is configured (coupled spin-up is not available, D6): healthy, one Info.
bool HydrologyHooks::InitialiseImpl(HydrologySimulation& sim, const WorldStep::WorldView& world,
                                    HydrologyStageBase::CauseCode& cause, bool spinUp)
{
    DIA_TRACE_ZONE("HydrologyStage::Initialise", Dia::Observation::Trace::Category::kNone);
    cause = static_cast<uint32_t>(CauseCode::kNone);
    std::shared_ptr<const HydrologySpinUpInput> input;
    {
        std::lock_guard<std::mutex> guard(mLock);
        if (mInputRevision == world.revision) { input = mInput; }
    }
    if (input == nullptr) { return false; }   // superseded: not a failure
    {
        std::lock_guard<std::mutex> guard(mLock);
        mLastInitParams = input->params;
    }
    if (registry == nullptr)
    {
        cause = static_cast<uint32_t>(CauseCode::kInitFailed);
        return false;
    }
    Dia::Core::Containers::String256 err;
    if (!sim.Initialise(input->terrain, input->params, *registry, err))
    {
        DIA_LOG_ERROR(kLogChannel, "HYD: world %u rejected by Initialise: %s", static_cast<unsigned>(world.revision), err.AsCStr());
        cause = static_cast<uint32_t>(CauseCode::kInitFailed);
        return false;
    }
    if (!spinUp) { return true; }

    // Phase seed: uniform coldness from start_coldness, no glacier mask, lakes only.
    const uint32_t cellCount = world.width * world.height;
    {
        std::vector<float> coldness(cellCount, input->startColdness);
        sim.ApplyPhaseSeed(coldness.data(), nullptr);
    }
    if (input->spinupWeeks == 0 || input->driver == nullptr)
    {
        if (mLatestRevision.load(std::memory_order_acquire) == world.revision)
        {
            DIA_LOG_INFO(kLogChannel, "HYD: world %u: seed-only start; coupled spin-up not available",
                         static_cast<unsigned>(world.revision));
        }
        return true;
    }

    struct Progress { HydrologyHooks* hooks; uint32_t revision; bool superseded; } progress{ this, world.revision, false };
    auto cancelled = [](void* context, uint32_t weeksDone) -> bool {
        Progress& p = *static_cast<Progress*>(context);
        if (p.hooks->mLatestRevision.load(std::memory_order_acquire) != p.revision) { p.superseded = true; return true; }
        return p.hooks->spinUpCancelProbe && p.hooks->spinUpCancelProbe(weeksDone);
    };
    DIA_LOG_INFO(kLogChannel, "HYD: spin-up start for world %u, %u weeks", static_cast<unsigned>(world.revision),
                 static_cast<unsigned>(input->spinupWeeks));
    Dia::ParallelExecutor::SerialExecutor serialExecutor;
    Dia::ParallelExecutor::IParallelExecutor& executor = tSpinUpExecutor != nullptr ? *tSpinUpExecutor : serialExecutor;
    Draoi::HexWorld::Hydrology::HydrologyRunner runner(sim);
    const bool finished = runner.RunFixed(*input->driver, input->spinupWeeks, input->params, executor, cancelled, &progress);
    if (!finished)
    {
        if (progress.superseded) { return false; }   // a newer world replaced this one: not a failure, the result is dropped
        mIncompleteRevision.store(world.revision, std::memory_order_release);   // SimPU reports it from Update
        return true;                                  // the whole weeks run so far stand
    }
    DIA_LOG_INFO(kLogChannel, "HYD: spin-up finished for world %u", static_cast<unsigned>(world.revision));
    return true;
}

// Runs inside the base's Capture on SimPU after the queue has been applied. Everything Run reads is latched here.
bool HydrologyHooks::LatchInputs(HydrologyStepLatch& latch, Dia::DeferredStep::StepKey key)
{
    DIA_TRACE_ZONE("HydrologyStage::LatchInputs", Dia::Observation::Trace::Category::kNone);
    const uint32_t day = static_cast<uint32_t>(key);
    latch.weekOfYear = static_cast<uint32_t>(WeekOf(day) % kWeeksPerYear);
    SnapshotParameters(latch.simLatch.params);
    lastLatchedParams = latch.simLatch.params;
    latchedParamsHash = store.Hash();
    hasLatchedParams = true;
    // The edits drained so far and not yet committed (a retried Capture latches them again; applying them twice is a no-op).
    latch.simLatch.biomeEdits.RemoveAll();
    latch.simLatch.biomeEdits.Reserve(pendingEdits.Size());
    for (uint32_t i = 0; i < pendingEdits.Size(); ++i) { latch.simLatch.biomeEdits.Add(pendingEdits[i]); }

    const uint32_t cellCount = worldView != nullptr ? worldView->width * worldView->height : 0;
    const ResolveResult result =
        HydrologyInputResolver::Resolve(latch.weekOfYear, cellCount, weatherView, fixedInput, latch.resolved);
    if (result != ResolveResult::Ok)
    {
        DIA_LOG_ERROR(kLogChannel, "HYD: step for day %u has %s, step invalid", static_cast<unsigned>(day),
                      result == ResolveResult::InvalidView ? "an invalid weather view" : "no water input");
        mDegradedByHooks = true;
        if (reportDegraded) { reportDegraded(kCauseInvalidOrDiscardedStep); }
        return false;
    }
    if (latch.resolved.usedViewOverDriver && !mViewOverDriverLogged)
    {
        mViewOverDriverLogged = true;
        DIA_LOG_INFO(kLogChannel, "HYD: a weather view and a fixed driver are both set, using the view");
    }
    {
        // Mean input of the step, kept for the debug balance run (promoted to lastAppliedInput at Commit).
        const Draoi::HexWorld::Hydrology::WaterInput& in = latch.resolved.input;
        double water = 0.0, temp = 0.0;
        if (cellCount > 0 && in.waterToGround != nullptr && in.temperature != nullptr)
        {
            for (uint32_t i = 0; i < cellCount; ++i) { water += in.waterToGround[i]; temp += in.temperature[i]; }
            water /= cellCount;
            temp /= cellCount;
        }
        mLatchedInput.valid = cellCount > 0;
        mLatchedInput.fromWeather = weatherView != nullptr;
        mLatchedInput.meanWater = static_cast<float>(water);
        mLatchedInput.meanTemperature = static_cast<float>(temp);
    }
    sinks.Fill(day, cellCount);
    latch.resolved.input.sinks = sinks.Inputs();
    if (sinks.BadProviderOutput())
    {
        sinks.ClearBadProviderOutput();
        mDegradedByHooks = true;
        if (reportDegraded) { reportDegraded(kCauseBadProviderOutput); }
    }
    else if (mDegradedByHooks)
    {
        mDegradedByHooks = false;
        if (clearDegraded) { clearDegraded(); }
    }
    return true;
}

void HydrologyHooks::WarnDeferred(const char* source)
{
    const std::vector<std::string>& keys = store.LastDeferredKeys();
    if (keys.empty() || !hasSim || !hasSim()) { return; }
    std::string list;
    for (const std::string& k : keys) { list += list.empty() ? k : ", " + k; }
    DIA_LOG_WARNING(kLogChannel, "HYD: %s changed init-only parameters, deferred to the next world (the running sim keeps its Initialise-time values): %s",
                    source, list.c_str());
}

// Runs inside the base's Capture on SimPU, before LatchInputs: a queued set is visible to this step's snapshot.
void HydrologyHooks::ApplyEntry(HydrologySimulation&, HydrologyStepLatch&, const HydrologyEntry& entry)
{
    ParamError err;
    switch (entry.kind)
    {
    case EntryKind::kSetParam:
        if (store.Set(entry.key, Json::Value(static_cast<double>(entry.value)), err))
        {
            if (paramsChanged) { paramsChanged(false); }
        }
        else { DIA_LOG_ERROR(kLogChannel, "HYD: queued set of '%s' refused at apply: %s", err.key, err.reason); }
        break;
    case EntryKind::kApplyPack:
        if (store.ApplyPack(Slot(entry.slot), nullptr, err))
        {
            WarnDeferred("parameter pack");
            if (paramsChanged) { paramsChanged(true); }
        }
        else { DIA_LOG_ERROR(kLogChannel, "HYD: queued parameter pack rejected at '%s': %s", err.key, err.reason); }
        Slot(entry.slot) = Json::Value();
        break;
    case EntryKind::kReload:
        if (store.Reload(err))
        {
            DIA_LOG_INFO(kLogChannel, "HYD: parameter sidecar reloaded");
            WarnDeferred("parameter reload");
            if (paramsChanged) { paramsChanged(true); }
        }
        else { DIA_LOG_ERROR(kLogChannel, "HYD: parameter reload failed at '%s': %s; previous values kept", err.key, err.reason); }
        break;
    case EntryKind::kBiomeChange:
    {
        Draoi::HexWorld::Hydrology::BiomeEdit edit;
        edit.cell = entry.cell;
        edit.biome = entry.biome;
        pendingEdits.Reserve(pendingEdits.Size() + 1);
        pendingEdits.Add(edit);
        break;
    }
    default:
        break;
    }
}

void HydrologyHooks::CaptureSim(HydrologySimulation& working, HydrologyStepLatch& latch)
{
    DIA_TRACE_ZONE("HydrologyStage::Capture", Dia::Observation::Trace::Category::kNone);
    working.Capture(latch.simLatch);
}

void HydrologyHooks::RunStep(HydrologySimulation& working, const HydrologyStepLatch& latch,
                             Dia::ParallelExecutor::IParallelExecutor& executor)
{
    DIA_TRACE_ZONE("HydrologyStage::Run", Dia::Observation::Trace::Category::kNone);
    working.Run(latch.resolved.input, executor);
}

void HydrologyHooks::CommitSim(HydrologySimulation& sim, uint32_t stepDay)
{
    DIA_TRACE_ZONE("HydrologyStage::Commit", Dia::Observation::Trace::Category::kNone);
    sim.Commit();
    sim.SetCommittedWeek(WeekOf(stepDay));
    committedParamsHash = latchedParamsHash;
    hasCommittedParamsHash = true;
    lastAppliedInput = mLatchedInput;
    pendingEdits.RemoveAll();   // the sim's committed biome now holds them
}

void HydrologyHooks::PublishCommit(const HydrologySimulation& committed, uint32_t stepDay)
{
    if (publishHydrology) { publishHydrology(committed.CommittedWeek()); }
    if (onCommitted) { onCommitted(committed, WeekOf(stepDay)); }
}

bool HydrologyHooks::ExtraCountMatches(const Json::Value& record, const WorldStep::WorldView& world) const
{
    snprintf(mMismatchReason, sizeof(mMismatchReason), "saved basin_count is not a valid count");
    if (!record["basin_count"].isUInt()) { return false; }
    const uint32_t saved = record["basin_count"].asUInt();
    if (saved > kHydrologyMaxBasins)
    {
        snprintf(mMismatchReason, sizeof(mMismatchReason), "saved basin_count %u is past the cap %u",
                 static_cast<unsigned>(saved), static_cast<unsigned>(kHydrologyMaxBasins));
        return false;
    }
    {
        std::lock_guard<std::mutex> guard(mLock);
        // No terrain to compare: the sim's length check decides.
        if (mInput != nullptr && mInputRevision == world.revision && saved > mInput->terrain.basins.Size())
        {
            snprintf(mMismatchReason, sizeof(mMismatchReason), "saved basin_count %u does not match the world's %u",
                     static_cast<unsigned>(saved), static_cast<unsigned>(mInput->terrain.basins.Size()));
            return false;
        }
    }
    const uint64_t savedHash = record["world_hash"].isUInt64() ? record["world_hash"].asUInt64() : 0u;
    if (savedHash != 0 && world.contentHash != 0 && savedHash != world.contentHash)
    {
        snprintf(mMismatchReason, sizeof(mMismatchReason), "saved world_hash %016llx does not match the world's %016llx",
                 static_cast<unsigned long long>(savedHash), static_cast<unsigned long long>(world.contentHash));
        return false;
    }
    return true;
}

bool HydrologyHooks::RestoreCommitted(HydrologySimulation& sim, const Json::Value& record)
{
    DIA_TRACE_ZONE("HydrologyStage::RestoreCommitted", Dia::Observation::Trace::Category::kNone);
    DIA_PROFILE_SCOPE("HydrologyStage::RestoreCommitted", Dia::Observation::Profile::Category::kNone);
    if (saveSpec == nullptr || registry == nullptr)
    {
        DIA_LOG_ERROR(kLogChannel, "HYD: restore has no record spec or biome registry, discarding the saved hydrology");
        return false;
    }
    HydrologyRecord rec;
    Draoi::HexWorld::SaveError err;
    if (!DecodeRecord(record, *saveSpec, *registry, rec, err) || !rec.ready)
    {
        DIA_LOG_ERROR(kLogChannel, "HYD: saved hydrology could not be decoded at '%s': %s", err.field.AsCStr(), err.reason.AsCStr());
        return false;
    }
    if (!sim.RestoreCommitted(rec.week, rec.fields, rec.basins, rec.biomes))
    {
        DIA_LOG_ERROR(kLogChannel, "HYD: saved hydrology does not fit the simulation, discarding it");
        return false;
    }
    // The restored state was computed under the saved parameters: a re-save before any step writes them, not the current ones.
    committedParamsHash = rec.paramsHash;
    hasCommittedParamsHash = true;
    stateReplaceCount.fetch_add(1, std::memory_order_relaxed);
    NoteRestored();   // a coupled BeginSpinUp for this revision now answers null: no spin-up over restored state
    return true;
}

void HydrologyHooks::WritePendingFields(Json::Value& blob, const HydrologySimulation& sim)
{
    CoW::Hydrology::WritePendingFields(blob, sim);
}

bool HydrologyHooks::RestorePending(HydrologySimulation& sim, const Json::Value& blob, const Json::Value& committed)
{
    DIA_TRACE_ZONE("HydrologyStage::RestorePending", Dia::Observation::Trace::Category::kNone);
    DIA_PROFILE_SCOPE("HydrologyStage::RestorePending", Dia::Observation::Profile::Category::kNone);
    if (saveSpec == nullptr)
    {
        DIA_LOG_ERROR(kLogChannel, "HYD: pending restore has no record spec, discarding the in-flight step");
        return false;
    }
    HydrologyPending pending;
    Draoi::HexWorld::SaveError err;
    if (!DecodePending(blob, &committed, *saveSpec, pending, err) || !pending.valid)
    {
        DIA_LOG_ERROR(kLogChannel, "HYD: pending blob could not be decoded at '%s': %s, discarding the in-flight step",
                      err.field.AsCStr(), err.reason.AsCStr());
        return false;
    }
    if (!sim.RestoreCompleted(pending.fields, pending.basins, pending.totals))
    {
        DIA_LOG_ERROR(kLogChannel, "HYD: pending blob does not fit the simulation, discarding the in-flight step");
        return false;
    }
    return true;
}

bool HydrologyStage::ValidatePendingBlob(Dia::SaveGame::LoadContext& ctx) const
{
    if (!HydrologyStageBase::ValidatePendingBlob(ctx)) { return false; }
    Draoi::HexWorld::SaveError err;
    if (ValidatePendingTotals(ctx.CurrentNode(), err)) { return true; }
    DIA_LOG_WARNING(kLogChannel, "HYD: pending blob rejected at field %s: %s", err.field.AsCStr(), err.reason.AsCStr());
    return false;
}

HydrologyStage::HydrologyStage()
    : Detail::HooksHolder()
    , HydrologyStageBase(hooks, World::kHydro, kLogChannel, &CauseTextRaw)
{
    hooks.worldView = &GetWorld();
    hooks.reportDegraded = [this](const char* cause) { ReportDegradedCause(cause); };
    hooks.clearDegraded = [this]() { ClearDegradedCause(); };
    hooks.hasSim = [this]() { return ReadableSim() != nullptr; };
    hooks.paramsChanged = [this](bool reloadOrPack) {
        SetCurrentParamsHash(hooks.store.Hash());
        if (reloadOrPack) { NotifyParamsReloaded(); }
    };
}

bool HydrologyStage::LoadParameters(ParamError& err)
{
    err.Clear();
    if (hooks.registry == nullptr) { err.Set("registry", "no biome registry to load the parameter sidecar against"); }
    else if (mSidecar == nullptr) { err.Set("sidecar", "no parameter sidecar source is set"); }
    else if (hooks.store.Load(*mSidecar, *hooks.registry, err))
    {
        SetCurrentParamsHash(hooks.store.Hash());
        DIA_LOG_INFO(kLogChannel, "HYD: parameter sidecar loaded");
        return true;
    }
    FailStage(err.key, static_cast<uint32_t>(::CoW::Hydrology::CauseCode::kParamLoadFailed));
    DIA_LOG_ERROR(kLogChannel, "HYD: parameter fault at '%s': %s (%s); stage is Failing, no fallback", err.key, err.reason,
                  ::CoW::Hydrology::CauseText(::CoW::Hydrology::CauseCode::kParamLoadFailed));
    return false;
}

bool HydrologyStage::Push(const HydrologyEntry& entry, bool usedSlot)
{
    if (Enqueue(entry)) { return true; }
    if (usedSlot) { hooks.RollbackSlot(); }
    return false;
}

bool HydrologyStage::QueueParameterSet(const char* dottedKey, float value, ParamError& err)
{
    err.Clear();
    if (dottedKey == nullptr || std::strlen(dottedKey) >= kEntryKeyCapacity)
    {
        err.Set(dottedKey != nullptr ? dottedKey : "", "parameter key is missing or too long");
        return false;
    }
    if (ParameterRules::IsInitOnlyKey(dottedKey))
    {
        DIA_LOG_WARNING(kLogChannel, "HYD: '%s' is an init-only parameter and cannot be set live; it takes effect with the next world "
                        "(set it through a pack or a reload)", dottedKey);
        err.Set(dottedKey, "init-only parameter: takes effect with the next world");
        return false;
    }
    if (!hooks.store.CheckSet(dottedKey, Json::Value(static_cast<double>(value)), err)) { return false; }
    HydrologyEntry entry;
    entry.kind = EntryKind::kSetParam;
    std::snprintf(entry.key, sizeof(entry.key), "%s", dottedKey);
    entry.value = value;
    if (!Push(entry, false))
    {
        err.Set(dottedKey, "mutation queue is full");
        return false;
    }
    return true;
}

bool HydrologyStage::QueueParameterPack(const Json::Value& pack, ParamError& err)
{
    err.Clear();
    if (!pack.isObject())
    {
        err.Set("pack", "a parameter pack must be a JSON object");
        return false;
    }
    HydrologyEntry entry;
    entry.kind = EntryKind::kApplyPack;
    entry.slot = hooks.AcquireSlot();
    hooks.Slot(entry.slot) = pack;
    if (!Push(entry, true))
    {
        err.Set("pack", "mutation queue is full");
        return false;
    }
    return true;
}

bool HydrologyStage::ApplyPack(const Json::Value& pack, std::vector<std::string>* warnings, ParamError& err)
{
    err.Clear();
    if (warnings != nullptr) { warnings->clear(); }
    if (!pack.isObject())
    {
        err.Set("pack", "a parameter pack must be a JSON object");
        return false;
    }
    if (!hooks.store.ApplyPack(pack, warnings, err))
    {
        DIA_LOG_WARNING(kLogChannel, "HYD: parameter pack refused at '%s': %s", err.key, err.reason);
        return false;
    }
    hooks.WarnDeferred("parameter pack");
    if (hooks.paramsChanged) { hooks.paramsChanged(true); }
    return true;
}

bool HydrologyStage::QueueReload()
{
    HydrologyEntry entry;
    entry.kind = EntryKind::kReload;
    return Push(entry, false);
}

void HydrologyStage::Update()
{
    PollDeferredLaunch();   // before the base poll, so a synchronous alone job's result is taken in this same Update
    HydrologyStageBase::Update();
    ReapLauncherTokens();
    CheckWaterInput();
    const uint32_t incomplete = hooks.IncompleteRevision();
    if (incomplete != 0 && incomplete != mReportedIncomplete && incomplete == GetWorld().revision)
    {
        mReportedIncomplete = incomplete;
        DIA_LOG_WARNING(kLogChannel, "HYD: spin-up for world %u failed or was cut short, starting from the state reached",
                        static_cast<unsigned>(incomplete));
        ReportDegradedCause(kCauseSpinUpIncomplete);
    }
}

void HydrologyStage::CheckWaterInput()
{
    const uint32_t cause = static_cast<uint32_t>(::CoW::Hydrology::CauseCode::kNoWaterInput);
    if (hooks.HasWaterInput())
    {
        RecoverStage(cause);
    }
    else if (!IsFaulted())
    {
        DIA_LOG_ERROR(kLogChannel, "HYD: no weather view and no fixed water input, the stage cannot step");
        FailStage(::CoW::Hydrology::CauseText(::CoW::Hydrology::CauseCode::kNoWaterInput), cause);
    }
}

bool HydrologyStage::QueueBiomeChange(uint32_t cell, Draoi::HexWorld::BiomeIndex biome)
{
    HydrologyEntry entry;
    entry.kind = EntryKind::kBiomeChange;
    entry.cell = cell;
    entry.biome = biome;
    return Push(entry, false);
}

void HydrologyStage::OnWorldComplete(uint32_t revision)
{
    if (IsFaulted() && GetCauseCode() == static_cast<uint32_t>(::CoW::Hydrology::CauseCode::kParamLoadFailed))
    {
        DIA_LOG_ERROR(kLogChannel, "HYD: world %u announced but the stage has a parameter fault, not spinning up",
                      static_cast<unsigned>(revision));
        return;
    }
    if (revision != 0 && revision == hooks.ingestedRevision)
    {
        DIA_LOG_INFO(kLogChannel, "HYD: world %u already ingested, ignored", static_cast<unsigned>(revision));
        return;
    }
    if (mSource == nullptr)
    {
        DIA_LOG_ERROR(kLogChannel, "HYD: world %u announced but no world source is set", static_cast<unsigned>(revision));
        return;
    }
    WorldStep::WorldView view;
    view.revision = revision;
    std::shared_ptr<HydrologySpinUpInput> input = std::make_shared<HydrologySpinUpInput>();
    Dia::Core::Containers::String256 err;
    const bool got = mSource->GetWorld(view, input->terrain, err);
    const bool hasReason = err.AsCStr()[0] != '\0';
    if (!got && !hasReason)
    {
        DIA_LOG_WARNING(kLogChannel, "HYD: world %u announced but the world source has no world for it (superseded?), ignored",
                        static_cast<unsigned>(revision));
        return;
    }
    if (!got || !view.present)
    {
        RejectWorld(revision, hasReason ? err.AsCStr() : "the world source reported no world");
        return;
    }
    view.revision = revision;
    hooks.ingestedRevision = revision;
    DIA_LOG_INFO(kLogChannel, "HYD: world %u announced (%ux%u)", static_cast<unsigned>(revision),
                 static_cast<unsigned>(view.width), static_cast<unsigned>(view.height));
    if (input->terrain.basinsFromLakesOnly)
    {
        DIA_LOG_INFO(kLogChannel, "HYD: world %u has no basin table; basins built from lakes only (lake-only path)",
                     static_cast<unsigned>(revision));
    }
    hooks.pendingEdits.RemoveAll();   // edits of the old world mean nothing on this one
    hooks.hasCommittedParamsHash = false;
    hooks.lastAppliedInput = HydrologyHooks::AppliedInput();
    hooks.SnapshotParameters(input->params);
    mReportedIncomplete = 0;
    // The job's own copy: ForWeek writes mutable caches, so the live driver (read on SimPU) must never be shared with it.
    if (hooks.fixedInput != nullptr)
    {
        input->driver = std::make_shared<const Draoi::HexWorld::Hydrology::FixedWaterInput>(*hooks.fixedInput);
    }
    input->spinupWeeks = mSpinUpWeeks;
    input->startColdness = mStartColdness;
    hooks.Publish(revision, input);
    OnWorldGenerationComplete(view);
}

// The world cannot be ingested: not ready, no job, Failing kInitFailed. Not permanent: the next announced world recovers it.
// WorldGeneration's own failure event is never published from here.
void HydrologyStage::RejectWorld(uint32_t revision, const char* reason)
{
    DIA_LOG_ERROR(kLogChannel, "HYD: world %u rejected: %s", static_cast<unsigned>(revision), reason);
    hooks.ingestedRevision = revision;
    hooks.pendingEdits.RemoveAll();
    hooks.hasCommittedParamsHash = false;
    hooks.Invalidate();
    mDeferred = DeferredLaunch();
    FailWorld(::CoW::Hydrology::CauseText(::CoW::Hydrology::CauseCode::kInitFailed),
              static_cast<uint32_t>(::CoW::Hydrology::CauseCode::kInitFailed));
}

void HydrologyStage::OnWorldFailed()
{
    hooks.pendingEdits.RemoveAll();
    hooks.hasCommittedParamsHash = false;
    hooks.Invalidate();
    hooks.ingestedRevision = 0;
    mDeferred = DeferredLaunch();
    FailWorld("world_generation_failed", static_cast<uint32_t>(::CoW::Hydrology::CauseCode::kGenerationFailed));
    NotifySimReplaced();   // an idle stage dropped its sims at once; an in-flight step drops them at Commit (notified there)
}

// The spin-up as a deferred step: Capture/Apply/pending are no-ops (the world was copied into the HydrologySpinUpInput on SimPU
// when it was announced, and the result travels through the base's SpinUpSlot); Run executes the base's RunJob with the
// launcher's capped executor in place of the serial one.
class HydrologyStage::SpinUpStep final : public Dia::DeferredStep::IDeferredStep
{
public:
    SpinUpStep(HydrologyStage& stage, uint32_t revision, uint32_t generation, const WorldStep::WorldView& world)
        : mStage(stage), mRevision(revision), mGeneration(generation), mWorld(world) {}

    void Capture() override {}
    void Apply() override {}
    uint32_t GetPendingVersion() const override { return 0; }
    void SerializePending(Dia::SaveGame::SaveContext&) const override {}
    void DeserializePending(Dia::SaveGame::LoadContext&) override {}

    void Run(Dia::ParallelExecutor::IParallelExecutor& executor) override
    {
        Dia::ParallelExecutor::IParallelExecutor* previous = tSpinUpExecutor;
        tSpinUpExecutor = &executor;
        mStage.RunJob(mRevision, mGeneration, mWorld);
        tSpinUpExecutor = previous;
    }

private:
    HydrologyStage& mStage;
    uint32_t mRevision;
    uint32_t mGeneration;
    WorldStep::WorldView mWorld;
};

void HydrologyStage::FreeLauncherSlot(uint32_t index)
{
    delete mLive[index].step;
    mLive[index] = LiveToken();
}

uint32_t HydrologyStage::LiveLauncherTokens() const
{
    uint32_t n = 0;
    for (const LiveToken& live : mLive) { if (live.step != nullptr) { ++n; } }
    return n;
}

void HydrologyStage::LaunchViaLauncher(Dia::DeferredStep::IStepLauncher& launcher, uint32_t revision, uint32_t generation,
                                       const WorldStep::WorldView& world)
{
    ReapLauncherTokens();
    uint32_t slot = kMaxLauncherTokens;
    for (uint32_t i = 0; i < kMaxLauncherTokens; ++i)
    {
        if (mLive[i].step == nullptr) { slot = i; break; }
    }
    if (slot == kMaxLauncherTokens)
    {
        // All four are still running (stale jobs of superseded worlds): wait for the oldest, which is cancelled anyway.
        slot = 0;
        for (uint32_t i = 1; i < kMaxLauncherTokens; ++i)
        {
            if (mLive[i].sequence < mLive[slot].sequence) { slot = i; }
        }
        if (mLive[slot].launcher == &launcher)
        {
            launcher.Wait(mLive[slot].token);
            launcher.Release(mLive[slot].token);
        }
        FreeLauncherSlot(slot);
    }
    SpinUpStep* step = new SpinUpStep(*this, revision, generation, world);
    Dia::DeferredStep::LaunchInfo info;
    info.channelId = Dia::Core::StringCRC("hydro.spinup");
    info.kickKey = revision;
    mLive[slot].step = step;
    mLive[slot].launcher = &launcher;
    mLive[slot].sequence = ++mLiveSequence;
    mLive[slot].token = launcher.Launch(*step, info);   // may run the step inline (no job system); never fails
    ReapLauncherTokens();
}

// A token is only valid on the launcher that issued it. If the module swapped launchers (only while idle, so every inline
// step had finished) the old token is simply dropped.
void HydrologyStage::ReapLauncherTokens()
{
    if (LiveLauncherTokens() == 0) { return; }   // nothing to touch: the source may already be gone
    Dia::DeferredStep::IStepLauncher* current = mLauncherSource != nullptr ? mLauncherSource->Get() : nullptr;
    for (uint32_t i = 0; i < kMaxLauncherTokens; ++i)
    {
        LiveToken& live = mLive[i];
        if (live.step == nullptr) { continue; }
        if (current != live.launcher) { FreeLauncherSlot(i); continue; }
        if (current->IsComplete(live.token))
        {
            current->Release(live.token);
            FreeLauncherSlot(i);
        }
    }
}

// Stop / destruction: the jobs were cancelled by Invalidate (they check between weeks); wait until each Run has returned so no
// worker touches the stage afterwards.
void HydrologyStage::DrainLauncherTokens()
{
    if (LiveLauncherTokens() == 0) { return; }
    Dia::DeferredStep::IStepLauncher* current = mLauncherSource != nullptr ? mLauncherSource->Get() : nullptr;
    for (uint32_t i = 0; i < kMaxLauncherTokens; ++i)
    {
        LiveToken& live = mLive[i];
        if (live.step == nullptr) { continue; }
        if (current != nullptr && current == live.launcher)
        {
            current->Wait(live.token);
            current->Release(live.token);
        }
        FreeLauncherSlot(i);
    }
}

// With a coupled source (Weather present) the alone job waits for Weather's decision (PollDeferredLaunch, from Update).
void HydrologyStage::LaunchJob(uint32_t revision, uint32_t generation, const WorldStep::WorldView& world)
{
    if (mCoupledSource)
    {
        mDeferred.active = true;
        mDeferred.revision = revision;
        mDeferred.generation = generation;
        mDeferred.world = world;
        return;
    }
    LaunchNow(revision, generation, world);
}

void HydrologyStage::PollDeferredLaunch()
{
    if (!mDeferred.active) { return; }
    if (mDeferred.revision != TargetRevision() || !SpinUpRunning())
    {
        mDeferred = DeferredLaunch();   // superseded (its slot was re-begun for the newer revision), or cancelled by a restore
        return;
    }
    const CoupledSpinUpState state = mCoupledSource ? mCoupledSource(mDeferred.revision) : CoupledSpinUpState::kNull;
    if (state == CoupledSpinUpState::kPending || state == CoupledSpinUpState::kTaken) { return; }
    const DeferredLaunch launch = mDeferred;
    mDeferred = DeferredLaunch();
    DIA_LOG_INFO(kLogChannel, "HYD: world %u: coupled spin-up %s, spinning up alone", static_cast<unsigned>(launch.revision),
                 state == CoupledSpinUpState::kNull ? "not taken" : "cancelled");
    LaunchNow(launch.revision, launch.generation, launch.world);
}

void HydrologyStage::LaunchNow(uint32_t revision, uint32_t generation, const WorldStep::WorldView& world)
{
    DIA_TRACE_ZONE("HydrologyStage::LaunchJob", Dia::Observation::Trace::Category::kNone);
    ++mLaunchCount;
    switch (mMode)
    {
    case LaunchMode::kSynchronous:
        RunJob(revision, generation, world);
        break;
    case LaunchMode::kCappedLauncher:
    {
        Dia::DeferredStep::IStepLauncher* launcher = mLauncherSource != nullptr ? mLauncherSource->Get() : nullptr;
        if (launcher != nullptr) { LaunchViaLauncher(*launcher, revision, generation, world); }
        else
        {
            DIA_LOG_WARNING(kLogChannel, "HYD: spin-up job for world %u: step launcher unavailable, running inline",
                            static_cast<unsigned>(revision));
            RunJob(revision, generation, world);
        }
        break;
    }
    default:
        HydrologyStageBase::LaunchJob(revision, generation, world);
        break;
    }
}

// ---- coupled spin-up host ----------------------------------------------------------------------------------------------
// Weather's spin-up job thread calls BeginSpinUp / Step (and Destroy on an abandon); SimPU calls CompleteSpinUp / Destroy.
// A ticket owns the sim being spun up; it is in mTickets from BeginSpinUp until exactly one of Complete / Destroy takes it.
class HydrologyStage::SpinUpHost final : public Weather::IHydrologySpinUpHost
{
public:
    explicit SpinUpHost(HydrologyStage& stage) : mStage(stage) {}
    ~SpinUpHost() override
    {
        for (Ticket* ticket : mTickets) { delete ticket; }
    }

    void SetAttached(bool attached)
    {
        std::lock_guard<std::mutex> guard(mBeginLock);   // waits out a BeginSpinUp in flight
        mAttached = attached;
    }

    void* BeginSpinUp(uint32_t revision, const Weather::HydrologySpinUpStart& start) override
    {
        std::lock_guard<std::mutex> beginGuard(mBeginLock);
        if (!mAttached) { return nullptr; }   // the module stopped: Weather spins up alone
        if (mStage.hooks.IsRestoredRevision(revision)) { return nullptr; }   // restored state stands: no coupled spin-up over it
        const std::shared_ptr<const HydrologySpinUpInput> input = mStage.hooks.FindInput(revision);
        if (input == nullptr || mStage.hooks.registry == nullptr) { return nullptr; }   // no world for it (a parameter fault publishes none)
        if (input->spinupWeeks == 0) { return nullptr; }   // seed-only: the alone path does it
        std::unique_ptr<Ticket> ticket(new Ticket());
        ticket->revision = revision;
        ticket->input = input;
        ticket->sim.reset(new HydrologySimulation());
        Dia::Core::Containers::String256 err;
        if (!ticket->sim->Initialise(input->terrain, input->params, *mStage.hooks.registry, err))
        {
            DIA_LOG_ERROR(kLogChannel, "HYD: world %u rejected by Initialise: %s", static_cast<unsigned>(revision), err.AsCStr());
            return nullptr;   // the alone job fails the same way and sets the cause
        }
        ticket->cellCount = static_cast<uint32_t>(input->terrain.width) * input->terrain.height;
        if (start.cellCount != ticket->cellCount)
        {
            DIA_LOG_WARNING(kLogChannel, "HYD: world %u: coupled spin-up start has %u cells, the world has %u; spinning up alone",
                            static_cast<unsigned>(revision), static_cast<unsigned>(start.cellCount),
                            static_cast<unsigned>(ticket->cellCount));
            return nullptr;
        }
        ticket->sim->ApplyPhaseSeed(start.coldness, start.snowSurvivesSummer);
        DIA_LOG_INFO(kLogChannel, "HYD: coupled spin-up start for world %u", static_cast<unsigned>(revision));
        Ticket* raw = ticket.release();
        std::lock_guard<std::mutex> guard(mLock);
        mTickets.push_back(raw);
        return raw;
    }

    bool Step(void* ticket, const Draoi::HexWorld::Weather::WeatherSimulation& weather, uint32_t weekIndex,
              Dia::ParallelExecutor::IParallelExecutor& executor) override
    {
        Ticket* t = static_cast<Ticket*>(ticket);
        if (t == nullptr || t->sim == nullptr) { return false; }
        const WeatherCommittedView view(weather);
        ResolvedWaterInput resolved;
        const ResolveResult result = HydrologyInputResolver::Resolve(weekIndex % 52u, t->cellCount, &view, nullptr, resolved);
        if (result != ResolveResult::Ok)
        {
            DIA_LOG_WARNING(kLogChannel, "HYD: world %u: coupled spin-up week %u has no usable weather input, spinning up alone",
                            static_cast<unsigned>(t->revision), static_cast<unsigned>(weekIndex));
            return false;
        }
        Draoi::HexWorld::Hydrology::HydrologyRunner runner(*t->sim);
        return runner.StepWeek(weekIndex, t->input->params, resolved.input, executor);
    }

    void CompleteSpinUp(void* ticket, uint32_t revision) override
    {
        std::unique_ptr<Ticket> t(Take(ticket));
        if (t == nullptr) { return; }
        if (t->revision != revision)
        {
            DIA_LOG_WARNING(kLogChannel, "HYD: coupled ticket of world %u completed for world %u, dropped",
                            static_cast<unsigned>(t->revision), static_cast<unsigned>(revision));
            return;
        }
        DIA_LOG_INFO(kLogChannel, "HYD: coupled spin-up finished for world %u", static_cast<unsigned>(revision));
        mStage.AcceptCoupledResult(std::move(t->sim), revision);
    }

    void Destroy(void* ticket) override
    {
        std::unique_ptr<Ticket> t(Take(ticket));
        if (t != nullptr)
        {
            DIA_LOG_INFO(kLogChannel, "HYD: coupled spin-up for world %u dropped", static_cast<unsigned>(t->revision));
        }
    }

    uint32_t Live() const
    {
        std::lock_guard<std::mutex> guard(mLock);
        return static_cast<uint32_t>(mTickets.size());
    }

private:
    struct Ticket
    {
        uint32_t revision = 0;
        uint32_t cellCount = 0;
        std::shared_ptr<const HydrologySpinUpInput> input;
        std::unique_ptr<HydrologySimulation> sim;
    };

    // Removes the ticket from the live list and returns it; null when it is not (or no longer) live.
    Ticket* Take(void* ticket)
    {
        std::lock_guard<std::mutex> guard(mLock);
        for (size_t i = 0; i < mTickets.size(); ++i)
        {
            if (mTickets[i] == ticket)
            {
                Ticket* found = mTickets[i];
                mTickets.erase(mTickets.begin() + static_cast<std::ptrdiff_t>(i));
                return found;
            }
        }
        return nullptr;
    }

    HydrologyStage& mStage;
    std::mutex mBeginLock;   // held across BeginSpinUp so a detach cannot overlap a registry read
    bool mAttached = true;
    mutable std::mutex mLock;
    std::vector<Ticket*> mTickets;
};

HydrologyStage::~HydrologyStage()
{
    hooks.Invalidate();
    DrainLauncherTokens();
    delete mHost;
}

Weather::IHydrologySpinUpHost* HydrologyStage::GetSpinUpHost()
{
    if (mHost == nullptr) { mHost = new SpinUpHost(*this); }
    return mHost;
}

void HydrologyStage::SetSpinUpHostAttached(bool attached)
{
    if (mHost == nullptr && attached) { return; }   // never handed out: nothing to enable
    GetSpinUpHost();
    mHost->SetAttached(attached);
}

uint32_t HydrologyStage::LiveCoupledTickets() const { return mHost != nullptr ? mHost->Live() : 0; }

void HydrologyStage::AcceptCoupledResult(std::unique_ptr<HydrologySimulation> sim, uint32_t revision)
{
    if (!mDeferred.active || mDeferred.revision != revision || !SpinUpRunning())
    {
        if (mDeferred.active && mDeferred.revision == revision) { mDeferred = DeferredLaunch(); }   // cancelled by a restore
        DIA_LOG_INFO(kLogChannel, "HYD: coupled result for world %u is stale, dropped", static_cast<unsigned>(revision));
        return;   // sim is deleted here
    }
    const uint32_t generation = mDeferred.generation;
    mDeferred = DeferredLaunch();
    PublishSpinUpResult(sim.release(), revision, generation);   // the slot and Update apply the same staleness checks as an alone job
}

} // namespace Hydrology
} // namespace CoW
