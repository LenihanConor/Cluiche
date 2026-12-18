#pragma once
#include <DiaApplicationFlow/SimModule.h>
#include <DiaApplicationFlow/PUAffinity.h>
#include <DiaApplicationFlow/ModuleRefV2.h>
#include <DiaStreams/ServiceStreamReader.h>
#include <Modules/MessageBusHostModule.h>
#include <DiaCore/CRC/StringCRC.h>
#include <World/AssetBundle/AssetLocator.h>
#include <World/AssetBundle/AssetLocatorWiring.h>
#include <World/AssetBundle/BundleModuleConfig.h>
#include <World/AssetBundle/ParticipantWiring.h>
#include <World/AssetBundle/WorldBundleCommands.h>
#include <World/AssetBundle/LocatorBundleFileSource.h>
#include <World/AssetBundle/RealSessionFiles.h>
#include <World/AssetBundle/BundleBusEventSink.h>
#include <World/AssetBundle/BundleHealthReporter.h>
#include <World/AssetBundle/HexWorldAssetBundleApi.h>
#include <World/AssetBundle/HexWorldAssetBundleMetrics.h>
#include <World/AssetBundle/SaveCommands.h>
#include <World/AssetBundle/IWorldValidatedReceiver.h>
#include <World/AssetBundle/TestWorldBaker.h>
#include <World/AssetBundle/TestWorldCommands.h>
#include <Modules/SimQueryHostModule.h>

#include <memory>

namespace Dia { namespace Threading { class JobSystem; } }   // full definition: DiaThreading/JobSystem.h (pulls windows.h; kept out of this header)

namespace CoW {

class WorldGenTerrainBaker;   // full definition: Modules/WorldGen/WorldGenTerrainBaker.h
class WorldGenTerrainSignal;  // full definition: Modules/WorldGen/WorldGenTerrainSignal.h
class WorldGenerationModule;

class HexWorldAssetBundleModule : public Dia::ApplicationFlow::SimModule, public IWorldValidatedReceiver
{
public:
    static const Dia::Core::StringCRC kTypeId;
    static constexpr Dia::ApplicationFlow::PUAffinity kAllowedPUs = Dia::ApplicationFlow::PUAffinity::kSim;
    static constexpr const char* kDescription = "HexWorldAssetBundle module";

    explicit HexWorldAssetBundleModule(const Dia::Core::StringCRC& instanceId);
    ~HexWorldAssetBundleModule() override;

protected:
    void OnConfigure(const char* configJson) override;
    void OnConnectStreams(Dia::ApplicationFlow::Application& app) override;
    Dia::ApplicationFlow::StartResult DoStart() override;
    void DoUpdate(const Dia::SimTime::SimTimeContext& ctx) override;
    Dia::ApplicationFlow::StopResult DoStop() override;

public:
    const BundleModuleConfig& Config() const { return mConfig; }
    ParticipantWiring& Wiring() { return mWiring; }
    BundleLoader* Loader() { return mLoader.get(); }
    // In-process API for stage code on SimPU; null before the module has started.
    IHexWorldAssetBundleApi* Api() { return mApi.get(); }
    // The session-hint reader (next_bundle.json); null before the module has started.
    SessionHint* Hint() { return mHint.get(); }
    // Null when the required `world` alias is missing (an Error was logged) or before start.
    AssetLocator* Locator() { return mLocator.get(); }
    // Sets the `validated` flag on a baked world's catalogue record (World Generation's cow.worldgen.validate).
    // relPath is `WorldGen/Baked/<id>.wld.json` (a leading `Global/` is accepted). Needs the `source` alias;
    // returns false with the reason in `error` for a missing source, an unknown or hand-authored record.
    bool SetWorldValidated(const std::string& relPath, bool ok, std::string* error = nullptr) override;
    // World Generation's bake seam (F6). Until one is set, terrain.bake fails with "no accepted world".
    // Installed whenever a WorldGenerationModule is active in the current stage (checked every update); cleared otherwise.
    void SetTerrainBaker(ITerrainBaker* baker) { mBaker.target = baker; }
    // The seam the savers bake through (forwards to the installed baker, or fails with "World Generation is not available").
    ITerrainBaker& TerrainBaker() { return mBaker; }
    // The loaded terrain as the savers see it (baked:<id> / preset / edited).
    const TerrainState& Terrain() const { return mTerrainState; }
    // Call when the world is hand-edited and not baked: bundle.save_as then asks for terrain.bake first.
    // No edit signal exists yet; the terrain editor calls this.
    void NotifyTerrainEdited() { mTerrainState.MarkEdited(); }

private:
    // Re-resolves the participants and World Generation (baker + terrain signal) when the active modules changed:
    // this module runs in every stage, its participants' modules start and stop with their stages. A load past
    // Prepare is cancelled when they change under it.
    void SyncParticipants();
    Dia::ApplicationFlow::Module* FindActiveModule(const Dia::Core::StringCRC& id) const;
    // cow.world.testworld.list / .bake (authoring, sim-hosted): registered once, when the `source` alias exists and a
    // SimQueryHostModule is active; retried every update until then. Not exposed by any testbed stage's own command list.
    void TryRegisterTestWorldCommands();
    bool FillAcceptedWorld(AcceptedWorld& out, std::string& why) const;

    BundleModuleConfig mConfig;
    ParticipantWiring mWiring;

    // Owned in DoStart, released in DoStop.
    LocatorBundleFileSource mFiles;
    RealSessionFiles mSessionFiles;
    std::unique_ptr<ITerrainLoadSignal> mTerrainSignal;
    TerrainState mTerrainState;
    struct ForwardingBaker : ITerrainBaker
    {
        ITerrainBaker* target = nullptr;
        bool HasAcceptedWorld() const override { return target != nullptr && target->HasAcceptedWorld(); }
        int CellCount() const override { return target != nullptr ? target->CellCount() : -1; }
        bool Bake(const std::string& path, std::string& error) override
        {
            if (target == nullptr) { error = "World Generation is not available"; return false; }
            return target->Bake(path, error);
        }
    };
    ForwardingBaker mBaker;
    std::unique_ptr<WorldGenTerrainBaker> mWorldGenBaker;   // owned while World Generation is active
    WorldGenerationModule* mWorldGen = nullptr;              // the active one the baker and signal point at; not owned
    WorldGenTerrainSignal* mWorldGenSignal = nullptr;        // the object mTerrainSignal owns
    bool mWiringLogged = false;                              // a first wiring pass ran since DoStart
    // The bundle check (read + parse of every bundle file) runs on this pool so SimPU is never held for it; absent means inline.
    Dia::ApplicationFlow::ServiceStreamReader<Dia::Threading::JobSystem> mJobsReader{this, "JobSystemService"};
    Dia::ApplicationFlow::ModuleRef<Cluiche::AppFlow::MessageBusHostModule> mBusRef{this};   // soft: absent means events are dropped
    std::unique_ptr<BundleBusEventSink> mEvents;
    std::unique_ptr<BundleLoader> mLoader;
    RealAssetFileSystem mLocatorFs;
    AssetLocatorCounters mLocatorCounters;
    SaveAsCounters mSaveCounters;
    std::unique_ptr<AssetLocator> mLocator;
    std::unique_ptr<HexWorldAssetBundleMetrics> mMetrics;
    std::unique_ptr<BundleHealthReporter> mHealth;
    std::unique_ptr<HexWorldAssetBundleApi> mApi;
    std::unique_ptr<PackManager> mPacks;
    std::unique_ptr<StartStateManager> mStartState;
    std::unique_ptr<SessionHint> mHint;
    std::unique_ptr<PackSaver> mPackSaver;
    std::unique_ptr<TerrainSaver> mTerrainSaver;
    std::unique_ptr<StartStateSaver> mStartStateSaver;
    std::unique_ptr<BundleSaver> mBundleSaver;
    std::unique_ptr<DefaultWorldSetter> mDefaultSetter;
    std::unique_ptr<SavePreview> mPreview;
    std::unique_ptr<LoadBaselineSync> mLoadSync;
    std::unique_ptr<WorldBundleCommands> mCommands;
    Dia::ApplicationFlow::ModuleRef<Cluiche::AppFlow::SimQueryHostModule> mSimQueryRef{this};   // soft: absent means no sim-hosted commands
    std::unique_ptr<Debug::ISimCommandHost> mTestWorldHost;                                      // declared before the commands: outlives their unregister
    std::unique_ptr<TestWorldBaker> mTestWorldBaker;
    std::unique_ptr<TestWorldCommands> mTestWorldCommands;
    bool mTestWorldAttempted = false;
};

} // namespace CoW
