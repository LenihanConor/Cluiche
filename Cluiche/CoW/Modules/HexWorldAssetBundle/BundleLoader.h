#pragma once
#include <DraoiHexWorldAssetBundle/BundleHandOut.h>
#include <DraoiHexWorldAssetBundle/CheckBundle.h>
#include <DraoiHexWorldAssetBundle/ParticipantRegistry.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Json/external/json/json.h>

#include <cstdint>
#include <functional>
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
};

struct BundleLoaderSeams
{
    Draoi::HexWorld::AssetBundle::IBundleFileSource* files = nullptr;
    Draoi::HexWorld::AssetBundle::ParticipantRegistry* registry = nullptr;
    Draoi::HexWorld::AssetBundle::PartKinds kinds;
    std::string bundleFolder;
    int terrainTimeoutSeconds = 120;
    int readyTimeoutSeconds = 60;
    std::function<double()> clock;
    IBundleEventSink* events = nullptr;
    BundleLogSink log;
    ITerrainLoadSignal* terrain = nullptr;
};

// Bundle-load state machine. Plain class: one step per Update(); no bus, module or singleton access.
class BundleLoader
{
public:
    explicit BundleLoader(const BundleLoaderSeams& seams);
    BundleLoader(const BundleLoader&) = delete;
    BundleLoader& operator=(const BundleLoader&) = delete;

    // Refused ("a bundle is loading") while a load is in flight. A load while status is partial is allowed.
    bool RequestLoad(const std::string& bundleId, std::string& error);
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
    const BundleLoaderCounters& Counters() const { return mCounters; }

private:
    using Json_t = Json::Value;
    struct Captured { Draoi::HexWorld::AssetBundle::IWorldAssetParticipant* participant; Json_t value; };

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
    double mStepStart = 0.0;
    uint32_t mRevision = 0;
};

} // namespace CoW
