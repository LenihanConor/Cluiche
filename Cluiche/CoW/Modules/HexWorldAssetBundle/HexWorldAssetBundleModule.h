#pragma once
#include <DiaApplicationFlow/SimModule.h>
#include <DiaApplicationFlow/PUAffinity.h>
#include <DiaApplicationFlow/ModuleRefV2.h>
#include <Modules/MessageBusHostModule.h>
#include <DiaCore/CRC/StringCRC.h>
#include <Modules/HexWorldAssetBundle/AssetLocator.h>
#include <Modules/HexWorldAssetBundle/AssetLocatorWiring.h>
#include <Modules/HexWorldAssetBundle/BundleModuleConfig.h>
#include <Modules/HexWorldAssetBundle/ParticipantWiring.h>
#include <Modules/HexWorldAssetBundle/WorldBundleCommands.h>
#include <Modules/HexWorldAssetBundle/LocatorBundleFileSource.h>
#include <Modules/HexWorldAssetBundle/RealSessionFiles.h>
#include <Modules/HexWorldAssetBundle/BundleBusEventSink.h>
#include <Modules/HexWorldAssetBundle/BundleHealthReporter.h>
#include <Modules/HexWorldAssetBundle/HexWorldAssetBundleApi.h>
#include <Modules/HexWorldAssetBundle/HexWorldAssetBundleMetrics.h>

#include <memory>

namespace CoW {

class HexWorldAssetBundleModule : public Dia::ApplicationFlow::SimModule
{
public:
    static const Dia::Core::StringCRC kTypeId;
    static constexpr Dia::ApplicationFlow::PUAffinity kAllowedPUs = Dia::ApplicationFlow::PUAffinity::kSim;
    static constexpr const char* kDescription = "HexWorldAssetBundle module";

    explicit HexWorldAssetBundleModule(const Dia::Core::StringCRC& instanceId);
    ~HexWorldAssetBundleModule() override;

protected:
    void OnConfigure(const char* configJson) override;
    Dia::ApplicationFlow::StartResult DoStart() override;
    void DoUpdate(const Dia::SimTime::SimTimeContext& ctx) override;
    Dia::ApplicationFlow::StopResult DoStop() override;

public:
    const BundleModuleConfig& Config() const { return mConfig; }
    ParticipantWiring& Wiring() { return mWiring; }
    BundleLoader* Loader() { return mLoader.get(); }
    // In-process API for stage code on SimPU; null before the module has started.
    IHexWorldAssetBundleApi* Api() { return mApi.get(); }
    // Null when the required `world` alias is missing (an Error was logged) or before start.
    AssetLocator* Locator() { return mLocator.get(); }
    // Sets the `validated` flag on a baked world's catalogue record (World Generation's cow.worldgen.validate).
    // relPath is `WorldGen/Baked/<id>.wld.json` (a leading `Global/` is accepted). Needs the `source` alias;
    // returns false with the reason in `error` for a missing source, an unknown or hand-authored record.
    bool SetWorldValidated(const std::string& relPath, bool ok, std::string* error = nullptr);

private:
    BundleModuleConfig mConfig;
    ParticipantWiring mWiring;

    // Owned in DoStart, released in DoStop. Terrain seams stay null-object until the terrain participant (F6) lands.
    LocatorBundleFileSource mFiles;
    RealSessionFiles mSessionFiles;
    std::unique_ptr<ITerrainLoadSignal> mTerrainSignal;
    std::unique_ptr<ITerrainInfo> mTerrainInfo;
    Dia::ApplicationFlow::ModuleRef<Cluiche::AppFlow::MessageBusHostModule> mBusRef{this};   // soft: absent means events are dropped
    std::unique_ptr<BundleBusEventSink> mEvents;
    std::unique_ptr<BundleLoader> mLoader;
    RealAssetFileSystem mLocatorFs;
    AssetLocatorCounters mLocatorCounters;
    std::unique_ptr<AssetLocator> mLocator;
    std::unique_ptr<HexWorldAssetBundleMetrics> mMetrics;
    std::unique_ptr<BundleHealthReporter> mHealth;
    std::unique_ptr<HexWorldAssetBundleApi> mApi;
    std::unique_ptr<PackManager> mPacks;
    std::unique_ptr<StartStateManager> mStartState;
    std::unique_ptr<SessionHint> mHint;
    std::unique_ptr<WorldBundleCommands> mCommands;
};

} // namespace CoW
