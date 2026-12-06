#include "WeatherTestbedModule.h"
#include <DiaApplicationFlow/Application.h>
#include <DiaApplicationFlow/RegistrationMacrosV2.h>
#include <DiaObservation/Log/DiaLog.h>

namespace CoW {

const Dia::Core::StringCRC WeatherTestbedModule::kTypeId("WeatherTestbedModule");

namespace { constexpr const char* kLog = "WeatherTestbed"; }

//-----------------------------------------------------------------------------
WeatherTestbedModule::WeatherTestbedModule(const Dia::Core::StringCRC& instanceId)
    : SimModule(instanceId)
{
}

//-----------------------------------------------------------------------------
Dia::ApplicationFlow::StartResult WeatherTestbedModule::DoStart()
{
    DIA_LOG_INFO(kLog, "WeatherTestbedModule: started (shell)");
    return Dia::ApplicationFlow::StartResult::kReady;
}

//-----------------------------------------------------------------------------
void WeatherTestbedModule::DoUpdate(const Dia::SimTime::SimTimeContext&)
{
}

//-----------------------------------------------------------------------------
Dia::ApplicationFlow::StopResult WeatherTestbedModule::DoStop()
{
    DIA_LOG_INFO(kLog, "WeatherTestbedModule: stopped");
    return Dia::ApplicationFlow::StopResult::kDone;
}

} // namespace CoW

namespace { using WeatherTestbedModule_ = CoW::WeatherTestbedModule; }
DIA_MODULE(WeatherTestbedModule_);
DIA_DESCRIBE(WeatherTestbedModule_::kTypeId, "WeatherTestbed stage state owner (shell).");
