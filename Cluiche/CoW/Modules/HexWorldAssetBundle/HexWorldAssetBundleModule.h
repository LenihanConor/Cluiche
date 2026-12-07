#pragma once
#include <DiaApplicationFlow/SimModule.h>
#include <DiaApplicationFlow/PUAffinity.h>
#include <DiaCore/CRC/StringCRC.h>
#include <Modules/HexWorldAssetBundle/BundleModuleConfig.h>
#include <Modules/HexWorldAssetBundle/ParticipantWiring.h>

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

private:
    BundleModuleConfig mConfig;
    ParticipantWiring mWiring;
};

} // namespace CoW
