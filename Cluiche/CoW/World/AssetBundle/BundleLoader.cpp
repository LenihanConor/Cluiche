#include "BundleLoader.h"
#include "BakedWorlds.h"
#include "WorldBundleCommands.h"

#include <DraoiHexWorldAssetBundle/WorldContentHash.h>

#include <DiaObservation/Profile/DiaProfile.h>
#include <DiaObservation/Trace/DiaTrace.h>

#include <algorithm>
#include <thread>

using namespace Draoi::HexWorld::AssetBundle;

namespace CoW {

namespace {
    uint32_t IdValue(const std::string& id) { return Dia::Core::StringCRC(id.c_str()).Value(); }

    // The hash the terrain baseline records for a baked terrain (what hashing the file's document gives); empty otherwise.
    std::string TerrainHashOf(const CheckBundleResult& checked)
    {
        if (!checked.ok || checked.spec.terrain.isPreset || !checked.terrainJson.isObject()) return std::string();
        return WorldContentHash(checked.terrainJson);
    }
}

// The check of one bundle on a worker. Everything it reads is copied or outlives the loader; the result is read only
// after `done` is seen (release / acquire), so an abandoned job can finish into a result nobody looks at.
struct BundleLoader::PrepareJob
{
    std::atomic<bool> done{ false };
    CheckBundleResult result;
    std::string terrainHash;
};

BundleLoader::BundleLoader(const BundleLoaderSeams& seams) : mSeams(seams) {}

BundleLoader::~BundleLoader()
{
    SettleJobs();
}

void BundleLoader::SettleJobs()
{
    WaitForPrepareJob();
    if (IsLoading() && mTerrainApplied && mSeams.terrain) mSeams.terrain->Settle();
}

void BundleLoader::WaitForPrepareJob()
{
    if (!mPrepareJob) return;
    while (!mPrepareJob->done.load(std::memory_order_acquire)) std::this_thread::yield();
    mPrepareJob.reset();
}

const char* BundleLoader::StateName(BundleLoadState state)
{
    switch (state)
    {
    case BundleLoadState::Idle:            return "idle";
    case BundleLoadState::Prepare:         return "prepare";
    case BundleLoadState::Snapshot:        return "snapshot";
    case BundleLoadState::ApplyParameters: return "apply_parameters";
    case BundleLoadState::Terrain:         return "terrain";
    case BundleLoadState::Ready:           return "ready";
    case BundleLoadState::StartState:      return "start_state";
    case BundleLoadState::Done:            return "done";
    case BundleLoadState::Partial:         return "partial";
    case BundleLoadState::Failed:          return "failed";
    }
    return "unknown";
}

bool BundleLoader::IsLoading() const
{
    return mState >= BundleLoadState::Prepare && mState <= BundleLoadState::StartState;
}

std::string BundleLoader::StatusText() const
{
    return Partial() ? std::string("partial") : mLoadedId;
}

void BundleLoader::Log(BundleLogLevel level, const std::string& text) const
{
    if (mSeams.log) mSeams.log(level, text);
}

std::vector<std::string> BundleLoader::ListBundleIds() const
{
    std::vector<std::string> ids;
    if (mSeams.files == nullptr) { return ids; }
    const std::string ext = BundleKind().match;
    for (const std::string& path : mSeams.files->List(mSeams.bundleFolder))
    {
        const size_t slash = path.find_last_of("/\\");
        const std::string file = slash == std::string::npos ? path : path.substr(slash + 1);
        if (file.size() > ext.size() && file.compare(file.size() - ext.size(), ext.size(), ext) == 0)
        {
            ids.push_back(file.substr(0, file.size() - ext.size()));
        }
    }
    std::sort(ids.begin(), ids.end());
    return ids;
}

bool BundleLoader::RequestLoad(const std::string& bundleId, std::string& error)
{
    if (IsLoading())
    {
        error = "a bundle is loading";
        return false;
    }
    WaitForPrepareJob();   // a cancelled load's worker may still be reading the files
    mPendingId = bundleId;
    mLoggedState = BundleLoadState::Idle;
    mTerrainOnly = false;
    mPrepareStarted = false;
    mState = BundleLoadState::Prepare;
    return true;
}

bool BundleLoader::RequestTerrainOnlyLoad(const std::string& bakedId, std::string& error)
{
    if (IsLoading())
    {
        error = "a bundle is loading";
        return false;
    }
    BakedWorldInfo info;
    Json::Value doc;
    if (!mSeams.files || !ReadBakedWorld(*mSeams.files, mSeams.bakedFolder, bakedId, info, doc, error))
    {
        if (error.empty()) error = "no file source";
        Log(BundleLogLevel::Error, "terrain-only load refused: " + error);
        return false;
    }
    // Synthetic check result: a baked terrain and nothing else, so the ordinary plan hands it to the terrain participant.
    WaitForPrepareJob();
    mChecked = CheckBundleResult();
    mChecked.ok = true;
    mChecked.spec.terrain.baked = info.path;
    mChecked.terrainJson = doc;
    mPendingId = bakedId;
    mLoggedState = BundleLoadState::Idle;
    mTerrainOnly = true;
    mPrepareStarted = false;
    mState = BundleLoadState::Prepare;
    return true;
}

void BundleLoader::Cancel(const std::string& why)
{
    if (!IsLoading()) return;
    uint32_t step = 1;
    switch (mState)
    {
    case BundleLoadState::Prepare:         step = 1; break;
    case BundleLoadState::Snapshot:        step = 2; break;
    case BundleLoadState::ApplyParameters: step = 3; break;
    case BundleLoadState::Terrain:         step = 4; break;
    case BundleLoadState::Ready:           step = 5; break;
    case BundleLoadState::StartState:      step = 6; break;
    default: break;
    }
    Fail(step, why, 0);   // restore count 0: the participants are not called again
}

bool BundleLoader::IsParameter(const HandOutEntry& e) const
{
    return e.kind == mSeams.kinds.weather || e.kind == mSeams.kinds.ecology || e.kind == mSeams.kinds.hydro;
}

bool BundleLoader::Apply(const HandOutEntry& e, std::string& error)
{
    ApplyReport report;
    const bool ok = ApplyEntry(e, report);
    for (const std::string& w : report.mWarnings)
        Log(BundleLogLevel::Warning, e.label + ": " + w);
    if (!ok || !report.mError.empty())
    {
        error = e.label + " refused: " + (report.mError.empty() ? std::string("apply failed") : report.mError);
        return false;
    }
    return true;
}

void BundleLoader::Restore(size_t count)
{
    for (size_t i = 0; i < count && i < mSnapshot.size(); ++i)
    {
        if (mSnapshot[i].value.isNull()) continue;   // nothing was captured: nothing to restore
        ApplyReport report;
        if (!SafeApply(*mSnapshot[i].participant, mSnapshot[i].value, report))
        {
            const std::string msg = report.mError.empty() ? std::string("restore failed") : report.mError;
            Log(BundleLogLevel::Warning, "restore step " + std::to_string(i) + ": " + msg);
        }
    }
}

void BundleLoader::Fail(uint32_t step, const std::string& message, size_t restoreCount)
{
    // An off-thread terrain import still reads the bundle's terrain document, which the next load replaces.
    if (mTerrainApplied && mSeams.terrain) mSeams.terrain->Settle();
    Restore(restoreCount);
    mLastError = message;
    mState = BundleLoadState::Failed;
    ++mCounters.failures;
    Log(BundleLogLevel::Error, message);
    if (mSeams.events) mSeams.events->OnFailed(IdValue(mPendingId), step, message);
}

void BundleLoader::RecordLoadedParts(bool startStateApplied)
{
    mLoadedParts.weather = mChecked.hasWeather ? mChecked.spec.weather : std::string();
    mLoadedParts.ecology = mChecked.hasEcology ? mChecked.spec.ecology : std::string();
    mLoadedParts.hydro = mChecked.hasHydro ? mChecked.spec.hydro : std::string();
    mLoadedParts.startState = startStateApplied ? mChecked.spec.startState : std::string();
}

void BundleLoader::FailPartial(uint32_t step, const std::string& message)
{
    mLastError = message;
    mLoadedId = mTerrainOnly ? std::string() : mPendingId;
    if (!mTerrainOnly) RecordLoadedParts(false);
    mState = BundleLoadState::Partial;
    mDegraded = true;
    ++mCounters.partials;
    Log(BundleLogLevel::Error, message);
    if (mSeams.events) mSeams.events->OnFailed(IdValue(mPendingId), step, message);
}

void BundleLoader::Update()
{
    const BundleLoadState state = mState;
    if (!IsLoading()) return;
    if (state != mLoggedState)
    {
        mLoggedState = state;
        Log(BundleLogLevel::Info, std::string("step ") + StateName(state));
    }
    const double started = mSeams.clock ? mSeams.clock() : 0.0;
    switch (state)
    {
    case BundleLoadState::Prepare:         StepPrepare(); break;
    case BundleLoadState::Snapshot:        StepSnapshot(); break;
    case BundleLoadState::ApplyParameters: StepApplyParameters(); break;
    case BundleLoadState::Terrain:         StepTerrain(); break;
    case BundleLoadState::Ready:           StepReady(); break;
    case BundleLoadState::StartState:      StepStartState(); break;
    default: break;
    }
    if (mSeams.clock) mCounters.lastStepMs = (mSeams.clock() - started) * 1000.0;
}

void BundleLoader::StepPrepare()
{
    DIA_TRACE_ZONE("BundleLoader::StepPrepare", Dia::Observation::Trace::Category::kNone);
    DIA_PROFILE_SCOPE("BundleLoader::StepPrepare", ::Dia::Observation::Profile::Category::kNone);
    if (!mPrepareStarted)
    {
        mPrepareStarted = true;
        mSnapshot.clear();
        mSkipped.clear();
        mAppliedParams = 0;
        mTerrainApplied = false;
        mPendingTerrainHash.clear();
        if (!mTerrainOnly)
        {
            if (mSeams.submit)
            {
                std::shared_ptr<PrepareJob> job = std::make_shared<PrepareJob>();
                Draoi::HexWorld::AssetBundle::IBundleFileSource* files = mSeams.files;
                Draoi::HexWorld::AssetBundle::ParticipantRegistry* registry = mSeams.registry;
                const Draoi::HexWorld::AssetBundle::PartKinds kinds = mSeams.kinds;
                const std::string id = mPendingId;
                const std::string folder = mSeams.bundleFolder;
                if (mSeams.submit([job, files, registry, kinds, id, folder]()
                    {
                        DIA_PROFILE_SCOPE("BundleLoader::PrepareJob", ::Dia::Observation::Profile::Category::kNone);
                        job->result = CheckBundle(*files, id, *registry, kinds, folder);
                        job->terrainHash = TerrainHashOf(job->result);
                        job->done.store(true, std::memory_order_release);
                    }))
                {
                    mPrepareJob = job;
                    return;   // the check is running: Update() calls this step again until it has finished
                }
                Log(BundleLogLevel::Warning, "job pool refused the bundle check: running it inline");
            }
            mChecked = CheckBundle(*mSeams.files, mPendingId, *mSeams.registry, mSeams.kinds, mSeams.bundleFolder);
        }
        mPendingTerrainHash = TerrainHashOf(mChecked);
    }
    else if (mPrepareJob)
    {
        if (!mPrepareJob->done.load(std::memory_order_acquire)) return;
        mChecked = std::move(mPrepareJob->result);
        mPendingTerrainHash = std::move(mPrepareJob->terrainHash);
        mPrepareJob.reset();
    }
    for (const std::string& w : mChecked.warnings) Log(BundleLogLevel::Warning, w);
    if (!mChecked.ok)
    {
        std::string msg = mChecked.errors.empty() ? std::string("bundle check failed") : mChecked.errors[0];
        mLastError = msg;
        mState = BundleLoadState::Failed;
        ++mCounters.failures;
        Log(BundleLogLevel::Error, msg);
        if (mSeams.events) mSeams.events->OnFailed(IdValue(mPendingId), 1, msg);
        return;
    }
    mPlan = BuildHandOutPlan(mChecked, *mSeams.registry, mSeams.kinds);
    for (const std::string& w : mPlan.skippedWarnings) Log(BundleLogLevel::Warning, w);
    if (!mPlan.ok)
    {
        std::string msg = mPlan.errors.empty() ? std::string("hand-out plan failed") : mPlan.errors[0];
        mLastError = msg;
        mState = BundleLoadState::Failed;
        ++mCounters.failures;
        Log(BundleLogLevel::Error, msg);
        if (mSeams.events) mSeams.events->OnFailed(IdValue(mPendingId), 1, msg);
        return;
    }
    mSkipped = mPlan.skippedLabels;
    mPendingTerrainSpec = mChecked.spec.terrain;
    mPendingTerrainSource = mChecked.spec.terrain.isPreset ? "preset:" + mChecked.spec.terrain.preset : mChecked.spec.terrain.baked;
    // CheckBundle already warned (and dropped the pack) when the participant was missing at check time.
    auto addDropped = [&](const std::string& path, bool has, const char* label)
    {
        if (!path.empty() && !has) mSkipped.push_back(label);
    };
    if (mTerrainOnly) { mState = BundleLoadState::Snapshot; return; }
    addDropped(mChecked.spec.weather, mChecked.hasWeather, "weather");
    addDropped(mChecked.spec.ecology, mChecked.hasEcology, "ecology");
    addDropped(mChecked.spec.hydro, mChecked.hasHydro, "hydro");
    mState = BundleLoadState::Snapshot;
}

void BundleLoader::StepSnapshot()
{
    DIA_TRACE_ZONE("BundleLoader::StepSnapshot", Dia::Observation::Trace::Category::kNone);
    mSnapshot.clear();
    for (const HandOutEntry& e : mPlan.entries)
        if (IsParameter(e))
            mSnapshot.push_back({ e.participant, SafeCapture(*e.participant) });
    mState = BundleLoadState::ApplyParameters;
}

void BundleLoader::StepApplyParameters()
{
    DIA_TRACE_ZONE("BundleLoader::StepApplyParameters", Dia::Observation::Trace::Category::kNone);
    size_t applied = 0;
    for (const HandOutEntry& e : mPlan.entries)
    {
        if (!IsParameter(e)) continue;
        std::string error;
        if (!Apply(e, error))
        {
            Fail(3, error, applied);
            return;
        }
        ++applied;
        ++mCounters.packsApplied;
    }
    mAppliedParams = applied;
    mState = BundleLoadState::Terrain;
}

void BundleLoader::StepTerrain()
{
    DIA_TRACE_ZONE("BundleLoader::StepTerrain", Dia::Observation::Trace::Category::kNone);
    if (!mTerrainApplied)
    {
        if (mSeams.terrain) mSeams.terrain->Arm();
        for (const HandOutEntry& e : mPlan.entries)
        {
            if (e.kind != mSeams.kinds.terrain) continue;
            std::string error;
            if (!Apply(e, error))
            {
                Fail(4, error, mAppliedParams);
                return;
            }
        }
        mTerrainApplied = true;
        mStepStart = mSeams.clock ? mSeams.clock() : 0.0;
        return;
    }

    const ITerrainLoadSignal::Result r = mSeams.terrain->Poll();
    if (r == ITerrainLoadSignal::Result::Complete)
    {
        mRevision = mSeams.terrain->WorldRevision();
        mTerrainSource = mPendingTerrainSource;
        mTerrainSpec = mPendingTerrainSpec;
        mTerrainHash = mPendingTerrainHash;
        mStepStart = mSeams.clock ? mSeams.clock() : 0.0;
        mState = BundleLoadState::Ready;
    }
    else if (r == ITerrainLoadSignal::Result::Failed)
    {
        // A participant that refused after Apply returned (an off-thread import) says why; the refusal reads as the
        // synchronous one does.
        const std::string why = mSeams.terrain->FailureText();
        std::string label = "terrain";
        for (const HandOutEntry& e : mPlan.entries)
            if (e.kind == mSeams.kinds.terrain) { label = e.label; break; }
        Fail(4, why.empty() ? std::string("terrain generation failed") : label + " refused: " + why, mAppliedParams);
    }
    else if (mSeams.clock && mSeams.clock() - mStepStart > static_cast<double>(mSeams.terrainTimeoutSeconds))
    {
        Fail(4, "terrain generation timed out", mAppliedParams);
    }
}

void BundleLoader::StepReady()
{
    DIA_TRACE_ZONE("BundleLoader::StepReady", Dia::Observation::Trace::Category::kNone);
    bool allReady = true;
    for (const HandOutEntry& e : mPlan.entries)
        if (IsParameter(e) && !e.participant->IsReady(mRevision))
            allReady = false;
    if (mTerrainOnly)
    {
        // No parameter entries in the plan: the participants as they stand must catch up with the new terrain.
        for (const Dia::Core::StringCRC& kind : { mSeams.kinds.weather, mSeams.kinds.ecology, mSeams.kinds.hydro })
        {
            IWorldAssetParticipant* p = mSeams.registry ? mSeams.registry->Find(kind) : nullptr;
            if (p && !p->IsReady(mRevision)) allReady = false;
        }
    }

    if (allReady)
    {
        mState = BundleLoadState::StartState;
    }
    else if (mSeams.clock && mSeams.clock() - mStepStart > static_cast<double>(mSeams.readyTimeoutSeconds))
    {
        FailPartial(5, "participants not ready before timeout: start state skipped");
    }
}

void BundleLoader::StepStartState()
{
    DIA_TRACE_ZONE("BundleLoader::StepStartState", Dia::Observation::Trace::Category::kNone);
    if (mTerrainOnly)
    {
        mLoadedId.clear();
        mDegraded = false;
        mLastError.clear();
        mState = BundleLoadState::Done;
        Log(BundleLogLevel::Info, "terrain loaded: " + mPendingId);
        return;
    }
    for (const HandOutEntry& e : mPlan.entries)
    {
        if (e.kind != mSeams.kinds.startState) continue;
        std::string error;
        if (!Apply(e, error))
        {
            FailPartial(6, error);
            return;
        }
        ++mCounters.packsApplied;
    }
    mLoadedId = mPendingId;
    RecordLoadedParts(mChecked.hasStartState && !mChecked.startStateDropped);
    mDegraded = false;
    mLastError.clear();
    mState = BundleLoadState::Done;
    ++mCounters.loads;
    Log(BundleLogLevel::Info, "bundle loaded: " + mLoadedId);
    if (mSeams.events) mSeams.events->OnLoaded(IdValue(mLoadedId));
}

} // namespace CoW
