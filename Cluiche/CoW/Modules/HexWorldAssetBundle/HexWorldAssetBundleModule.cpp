#include "Modules/HexWorldAssetBundle/HexWorldAssetBundleModule.h"

#include <DiaApplicationFlow/ProcessingUnit.h>
#include <DiaApplicationFlow/RegistrationMacrosV2.h>
#include <DiaObservation/Log/DiaLog.h>

namespace CoW {

const Dia::Core::StringCRC HexWorldAssetBundleModule::kTypeId("HexWorldAssetBundleModule");

HexWorldAssetBundleModule::HexWorldAssetBundleModule(const Dia::Core::StringCRC& instanceId)
    : SimModule(instanceId)
{
}

HexWorldAssetBundleModule::~HexWorldAssetBundleModule()
{
}

void HexWorldAssetBundleModule::OnConfigure(const char* configJson)
{
    mConfig = ParseBundleModuleConfig(configJson);
    for (const std::string& warning : mConfig.warnings)
    {
        DIA_LOG_WARNING("WAS", "WAS: config: %s", warning.c_str());
    }
}

Dia::ApplicationFlow::StartResult HexWorldAssetBundleModule::DoStart()
{
    // Participants are found by module name through the processing unit; a module that is not in the stage means no
    // participant for that kind, and the module still starts.
    mWiring.Register(mConfig, [this](const std::string& moduleName) -> IWorldAssetParticipantProvider* {
        Dia::ApplicationFlow::ProcessingUnit* pu = GetProcessingUnit();
        if (pu == nullptr) { return nullptr; }
        Dia::ApplicationFlow::Module* found = pu->FindModule(Dia::Core::StringCRC(moduleName.c_str()));
        if (found == nullptr || found->GetState() != Dia::ApplicationFlow::ModuleState::kActive) { return nullptr; }
        return dynamic_cast<IWorldAssetParticipantProvider*>(found);
    });
    for (const std::string& kind : mWiring.AbsentKinds())
    {
        DIA_LOG_INFO("WAS", "WAS: no participant for kind '%s'", kind.c_str());
    }
    return Dia::ApplicationFlow::StartResult::kReady;
}

void HexWorldAssetBundleModule::DoUpdate(const Dia::SimTime::SimTimeContext& ctx)
{
}

Dia::ApplicationFlow::StopResult HexWorldAssetBundleModule::DoStop()
{
    return Dia::ApplicationFlow::StopResult::kDone;
}

} // namespace CoW

namespace { using HexWorldAssetBundleModule_ = CoW::HexWorldAssetBundleModule; }
DIA_MODULE(HexWorldAssetBundleModule_);
DIA_DESCRIBE(HexWorldAssetBundleModule_::kTypeId, "HexWorldAssetBundle module");
