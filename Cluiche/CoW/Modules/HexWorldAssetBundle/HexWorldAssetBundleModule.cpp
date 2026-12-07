#include "Modules/HexWorldAssetBundle/HexWorldAssetBundleModule.h"

#include <DiaApplicationFlow/RegistrationMacrosV2.h>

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
}

Dia::ApplicationFlow::StartResult HexWorldAssetBundleModule::DoStart()
{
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
