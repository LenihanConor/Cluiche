#pragma once
#include <DiaApplicationFlow/SimModule.h>
#include <DiaApplicationFlow/PUAffinity.h>
#include <DiaCore/CRC/StringCRC.h>
#include <Modules/HexWorldAssetBundle/BundleModuleConfig.h>
#include <Modules/HexWorldAssetBundle/ParticipantWiring.h>
#include <Modules/HexWorldAssetBundle/WorldBundleCommands.h>
#include <Modules/HexWorldAssetBundle/RealBundleFileSource.h>
#include <Modules/HexWorldAssetBundle/RealSessionFiles.h>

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

private:
    BundleModuleConfig mConfig;
    ParticipantWiring mWiring;

    // Owned in DoStart, released in DoStop. Terrain seams stay null-object until the terrain participant (F6) lands.
    RealBundleFileSource mFiles;
    RealSessionFiles mSessionFiles;
    std::unique_ptr<ITerrainLoadSignal> mTerrainSignal;
    std::unique_ptr<ITerrainInfo> mTerrainInfo;
    std::unique_ptr<BundleLoader> mLoader;
    std::unique_ptr<PackManager> mPacks;
    std::unique_ptr<StartStateManager> mStartState;
    std::unique_ptr<SessionHint> mHint;
    std::unique_ptr<WorldBundleCommands> mCommands;
};

} // namespace CoW
