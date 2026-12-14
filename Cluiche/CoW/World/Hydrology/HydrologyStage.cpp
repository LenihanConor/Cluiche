#include <World/Hydrology/HydrologyStage.h>

#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Trace/DiaTrace.h>
#include <Shared/CoWCalendar.h>

namespace CoW {
namespace Hydrology {

using Draoi::HexWorld::Hydrology::HydrologySimulation;

namespace {
constexpr uint64_t kWeeksPerYear = kWeeksPerSeason * kSeasonsPerYear;
}

void HydrologyHooks::Publish(uint32_t revision, std::shared_ptr<const HydrologySpinUpInput> input)
{
    std::lock_guard<std::mutex> guard(mLock);
    mInputRevision = revision;
    mInput = std::move(input);
}

void HydrologyHooks::Invalidate()
{
    std::lock_guard<std::mutex> guard(mLock);
    mInputRevision = 0;
    mInput.reset();
}

// Runs on the spin-up job thread: reads only the revision's immutable input.
// Task 17 owns the rest of ingest (reject reasons, idempotence per revision, snapshot readiness); Tasks 18-19 the spin-up weeks.
bool HydrologyHooks::InitialiseSim(HydrologySimulation& sim, const WorldStep::WorldView& world,
                                   HydrologyStageBase::CauseCode& cause)
{
    DIA_TRACE_ZONE("HydrologyStage::Initialise", Dia::Observation::Trace::Category::kNone);
    cause = static_cast<uint32_t>(CauseCode::kNone);
    std::shared_ptr<const HydrologySpinUpInput> input;
    {
        std::lock_guard<std::mutex> guard(mLock);
        if (mInputRevision == world.revision) { input = mInput; }
    }
    if (input == nullptr) { return false; }   // superseded: not a failure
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
    return true;
}

// Runs inside the base's Capture on SimPU after the queue has been applied. Everything Run reads is latched here.
bool HydrologyHooks::LatchInputs(HydrologyStepLatch& latch, Dia::DeferredStep::StepKey key)
{
    const uint32_t day = static_cast<uint32_t>(key);
    latch.weekOfYear = static_cast<uint32_t>(WeekOf(day) % kWeeksPerYear);
    SnapshotParameters(latch.simLatch.params);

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

void HydrologyHooks::ApplyEntry(HydrologySimulation&, HydrologyStepLatch& latch, const HydrologyEntry& entry)
{
    if (entry.kind != EntryKind::kBiomeChange) { return; }
    Draoi::HexWorld::Hydrology::BiomeEdit edit;
    edit.cell = entry.cell;
    edit.biome = entry.biome;
    latch.simLatch.biomeEdits.Reserve(latch.simLatch.biomeEdits.Size() + 1);
    latch.simLatch.biomeEdits.Add(edit);
}

void HydrologyHooks::CaptureSim(HydrologySimulation& working, HydrologyStepLatch& latch)
{
    DIA_TRACE_ZONE("HydrologyStage::Capture", Dia::Observation::Trace::Category::kNone);
    working.Capture(latch.simLatch);
    // The sim copied the edits. Cleared so a committed edit is not re-applied each step (it lives in the committed biome).
    // Note for Task 13: an edit captured but then discarded (a retried Capture) is lost.
    latch.simLatch.biomeEdits.RemoveAll();
}

void HydrologyHooks::RunStep(HydrologySimulation& working, const HydrologyStepLatch& latch,
                             Dia::ParallelExecutor::IParallelExecutor& executor)
{
    working.Run(latch.resolved.input, executor);
}

void HydrologyHooks::CommitSim(HydrologySimulation& sim, uint32_t stepDay)
{
    DIA_TRACE_ZONE("HydrologyStage::Commit", Dia::Observation::Trace::Category::kNone);
    sim.Commit();
    sim.SetCommittedWeek(WeekOf(stepDay));
}

void HydrologyHooks::PublishCommit(const HydrologySimulation& committed, uint32_t)
{
    if (publishHydrology) { publishHydrology(committed.CommittedWeek()); }
}

HydrologyStage::HydrologyStage()
    : Detail::HooksHolder()
    , HydrologyStageBase(hooks, World::kHydro, kLogChannel, &CauseTextRaw)
{
    hooks.worldView = &GetWorld();
    hooks.reportDegraded = [this](const char* cause) { ReportDegradedCause(cause); };
    hooks.clearDegraded = [this]() { ClearDegradedCause(); };
}

void HydrologyStage::Update()
{
    HydrologyStageBase::Update();
    CheckWaterInput();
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
    return Enqueue(entry);
}

void HydrologyStage::OnWorldComplete(uint32_t revision)
{
    if (mSource == nullptr)
    {
        DIA_LOG_ERROR(kLogChannel, "HYD: world %u announced but no world source is set", static_cast<unsigned>(revision));
        return;
    }
    WorldStep::WorldView view;
    view.revision = revision;
    std::shared_ptr<HydrologySpinUpInput> input = std::make_shared<HydrologySpinUpInput>();
    Dia::Core::Containers::String256 err;
    if (!mSource->GetWorld(view, input->terrain, err) || !view.present)
    {
        DIA_LOG_WARNING(kLogChannel, "HYD: world %u announced but the world source has no usable world (%s), ignored",
                        static_cast<unsigned>(revision), err.AsCStr());
        return;
    }
    view.revision = revision;
    DIA_LOG_INFO(kLogChannel, "HYD: world %u announced (%ux%u)", static_cast<unsigned>(revision),
                 static_cast<unsigned>(view.width), static_cast<unsigned>(view.height));
    hooks.SnapshotParameters(input->params);
    hooks.Publish(revision, input);
    OnWorldGenerationComplete(view);
}

void HydrologyStage::OnWorldFailed()
{
    hooks.Invalidate();
    OnWorldGenerationFailed();
}

void HydrologyStage::LaunchJob(uint32_t revision, uint32_t generation, const WorldStep::WorldView& world)
{
    if (mMode == LaunchMode::kSynchronous) { RunJob(revision, generation, world); }
    else { HydrologyStageBase::LaunchJob(revision, generation, world); }
}

} // namespace Hydrology
} // namespace CoW
