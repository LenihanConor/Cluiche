#pragma once
#include <DraoiHexWorldAssetBundle/BundleHandOut.h>
#include <DraoiHexWorldAssetBundle/CheckBundle.h>
#include <DraoiHexWorldAssetBundle/ParticipantRegistry.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Json/external/json/json.h>

#include <World/AssetBundle/BakedWorlds.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace CoW {

// Where the loader reports outcomes. The module maps these onto WorldBundleLoaded / WorldBundleFailed.
class IBundleEventSink
{
public:
    virtual ~IBundleEventSink() = default;
    virtual void OnLoaded(uint32_t bundleId) = 0;
    virtual void OnFailed(uint32_t bundleId, uint32_t step, const std::string& message) = 0;
};

// What WorldGenerationComplete / WorldGenerationFailed become for the loader.
class ITerrainLoadSignal
{
public:
    enum class Result { Pending, Complete, Failed };
    virtual ~ITerrainLoadSignal() = default;
    // Called once per load, just before the terrain participant applies the bundle's terrain: the signal records
    // what "before the request" looks like, so an older world never completes the step.
    virtual void Arm() {}
    // Blocks until nothing the terrain participant started still reads loader-owned data (an off-thread import reads the
    // bundle's terrain document). Called when a load ends without the signal having finished; a no-op for a synchronous one.
    virtual void Settle() {}
    // After Poll() returned Failed: the participant's refusal text ("terrain world document import failed: ..."), or
    // empty when the failure carries none (the loader then says "terrain generation failed").
    virtual std::string FailureText() const { return std::string(); }
    virtual Result Poll() = 0;
    virtual uint32_t WorldRevision() const = 0;
};

enum class BundleLogLevel { Info, Warning, Error };
using BundleLogSink = std::function<void(BundleLogLevel, const std::string&)>;

enum class BundleLoadState { Idle, Prepare, Snapshot, ApplyParameters, Terrain, Ready, StartState, Done, Partial, Failed };

struct BundleLoaderCounters
{
    uint32_t loads = 0;
    uint32_t failures = 0;
    uint32_t partials = 0;
    uint32_t packsApplied = 0;
    double lastStepMs = 0.0;   // wall ms of the most recent Update() that ran a step (needs the clock seam)
};

struct BundleLoaderSeams
{
    Draoi::HexWorld::AssetBundle::IBundleFileSource* files = nullptr;
    Draoi::HexWorld::AssetBundle::ParticipantRegistry* registry = nullptr;
    Draoi::HexWorld::AssetBundle::PartKinds kinds;
    std::string bundleFolder;
    std::string bakedFolder = BakedWorldFolder();   // terrain-only loads find baked worlds here
    int terrainTimeoutSeconds = 120;
    int readyTimeoutSeconds = 60;
    std::function<double()> clock;
    IBundleEventSink* events = nullptr;
    BundleLogSink log;
    ITerrainLoadSignal* terrain = nullptr;
    // Runs a function on another thread (true = accepted, it runs exactly once; false = refused, it has not run).
    // When set, the Prepare step (read, parse and check every bundle file) runs there while the loader reports
    // "prepare"; null or refusing, it runs inline in that step. The file source and the participant registry are read
    // from that thread, so they must outlive the loader (the loader waits for its job before it goes away).
    std::function<bool(std::function<void()>)> submit;
};

// Bundle-load state machine. Plain class: one step per Update(); no bus, module or singleton access.
class BundleLoader
{
public:
    explicit BundleLoader(const BundleLoaderSeams& seams);
    ~BundleLoader();
    BundleLoader(const BundleLoader&) = delete;
    BundleLoader& operator=(const BundleLoader&) = delete;

    // Refused ("a bundle is loading") while a load is in flight. A load while status is partial is allowed.
    bool RequestLoad(const std::string& bundleId, std::string& error);
    // Synthetic terrain-only load of a baked world: the terrain and ready steps with the parameters as they are now
    // (no pack, no start state). On success the loaded bundle id becomes empty. Same refusal as RequestLoad.
    bool RequestTerrainOnlyLoad(const std::string& bakedId, std::string& error);
    // Ends an in-flight load as Failed (Error log, WorldBundleFailed for the current step) WITHOUT restoring the snapshot:
    // used when the participants are going away (stage change), so they must not be called again. No-op when idle.
    void Cancel(const std::string& why);
    // Blocks until every job the loader started (the bundle check, an off-thread terrain import) is done with what it
    // reads. The owner calls it before it destroys the file source, registry or participants; the destructor calls it too.
    void SettleJobs();
    void Update();

    BundleLoadState State() const { return mState; }
    bool IsLoading() const;
    const std::string& LoadedBundleId() const { return mLoadedId; }
    const std::string& LastError() const { return mLastError; }
    bool Partial() const { return mState == BundleLoadState::Partial; }
    bool Degraded() const { return mDegraded; }
    // "partial" while partial, otherwise the loaded bundle id (empty if none).
    std::string StatusText() const;
    const std::vector<std::string>& SkippedLabels() const { return mSkipped; }
    // "baked:<path>" or "preset:<id>" of the terrain the last completed terrain step applied; empty before any.
    const std::string& TerrainSource() const { return mTerrainSource; }
    // The terrain spec (baked path, or preset + seed + size) of the last completed terrain step.
    const Draoi::HexWorld::AssetBundle::TerrainSource& LoadedTerrain() const { return mTerrainSpec; }
    // WorldContentHash of the baked terrain document the last completed terrain step applied (computed with the bundle
    // check, off the sim thread when a job pool is set); empty for a preset terrain or before any load.
    const std::string& LoadedTerrainHash() const { return mTerrainHash; }
    // Part paths of the last bundle that reached Done or Partial (a part that was skipped or not applied is empty).
    struct LoadedParts { std::string weather, ecology, hydro, startState; };
    const LoadedParts& Loaded() const { return mLoadedParts; }
    bool TerrainOnly() const { return mTerrainOnly; }
    const BundleLoaderCounters& Counters() const { return mCounters; }
    uint32_t WorldRevision() const { return mRevision; }
    // Ids of the bundle files in the bundle folder, sorted (empty without a file source).
    std::vector<std::string> ListBundleIds() const;
    static const char* StateName(BundleLoadState state);

private:
    using Json_t = Json::Value;
    struct Captured { Draoi::HexWorld::AssetBundle::IWorldAssetParticipant* participant; Json_t value; };

    struct PrepareJob;
    void WaitForPrepareJob();
    void RecordLoadedParts(bool startStateApplied);
    void StepPrepare();
    void StepSnapshot();
    void StepApplyParameters();
    void StepTerrain();
    void StepReady();
    void StepStartState();

    void Log(BundleLogLevel level, const std::string& text) const;
    void Fail(uint32_t step, const std::string& message, size_t restoreCount);
    void FailPartial(uint32_t step, const std::string& message);
    void Restore(size_t count);
    bool IsParameter(const Draoi::HexWorld::AssetBundle::HandOutEntry& e) const;
    bool Apply(const Draoi::HexWorld::AssetBundle::HandOutEntry& e, std::string& error);

    BundleLoaderSeams mSeams;
    BundleLoadState mState = BundleLoadState::Idle;
    std::string mPendingId;
    std::string mLoadedId;
    std::string mLastError;
    std::vector<std::string> mSkipped;
    bool mDegraded = false;
    BundleLoaderCounters mCounters;

    Draoi::HexWorld::AssetBundle::CheckBundleResult mChecked;
    Draoi::HexWorld::AssetBundle::BundleHandOutPlan mPlan;
    std::vector<Captured> mSnapshot;
    size_t mAppliedParams = 0;
    bool mTerrainApplied = false;
    std::shared_ptr<PrepareJob> mPrepareJob;   // the off-thread check, until its result is taken (or the load is abandoned)
    bool mPrepareStarted = false;
    double mStepStart = 0.0;
    BundleLoadState mLoggedState = BundleLoadState::Idle;
    uint32_t mRevision = 0;
    bool mTerrainOnly = false;
    LoadedParts mLoadedParts;
    std::string mPendingTerrainSource;
    std::string mTerrainSource;
    std::string mPendingTerrainHash;
    std::string mTerrainHash;
    Draoi::HexWorld::AssetBundle::TerrainSource mPendingTerrainSpec;
    Draoi::HexWorld::AssetBundle::TerrainSource mTerrainSpec;
};

} // namespace CoW
