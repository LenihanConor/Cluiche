#pragma once
// WeatherTestbedModule: the WeatherTestbed stage's own state owner. Shell only for now (Feature 1, plan task 2): it
// registers with the application and logs its lifecycle. World load, step mode and the checks attach here in later tasks.
// Spec: docs/specs/applications/cow/systems/weathertestbed/stage-and-world.md (WeatherTestbedModule).
#include <DiaApplicationFlow/SimModule.h>
#include <DiaApplicationFlow/PUAffinity.h>
#include <DiaCore/CRC/StringCRC.h>

namespace CoW {

class WeatherTestbedModule : public Dia::ApplicationFlow::SimModule
{
public:
    static const Dia::Core::StringCRC kTypeId;
    static constexpr Dia::ApplicationFlow::PUAffinity kAllowedPUs = Dia::ApplicationFlow::PUAffinity::kSim;
    static constexpr const char* kDescription = "WeatherTestbed stage state owner (shell)";

    explicit WeatherTestbedModule(const Dia::Core::StringCRC& instanceId);

protected:
    Dia::ApplicationFlow::StartResult DoStart() override;
    void DoUpdate(const Dia::SimTime::SimTimeContext& ctx) override;
    Dia::ApplicationFlow::StopResult DoStop() override;
};

} // namespace CoW
