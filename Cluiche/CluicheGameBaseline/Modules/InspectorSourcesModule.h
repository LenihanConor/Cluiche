#pragma once
////////////////////////////////////////////////////////////////////////////////
// InspectorSourcesModule.h
//
// App wiring for the MainPU inspector data sources (IDC-003). Creates the
// baseline sources and registers them with DebugServerHostModule, which has no
// domain code of its own. A game that wants different sources omits this module
// or registers its own alongside it.
//
// Sources: app.modules, app.streams, app.timings, app.event, app.state,
// blackboard. The host keeps ownership and deactivates them on stop.
////////////////////////////////////////////////////////////////////////////////
#include <DiaApplicationFlow/MainModule.h>
#include <DiaApplicationFlow/ModuleRefV2.h>
#include <DiaApplicationFlow/PUAffinity.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/SimTime/SimTimeContext.h>
#include <Modules/DebugServerHostModule.h>

namespace Cluiche { namespace AppFlow {

class InspectorSourcesModule : public Dia::ApplicationFlow::MainModule
{
public:
    static const Dia::Core::StringCRC kTypeId;
    static constexpr Dia::ApplicationFlow::PUAffinity kAllowedPUs = Dia::ApplicationFlow::PUAffinity::kMain;
    static constexpr const char* kDescription = "Registers the baseline MainPU inspector data sources with the debug server host";

    explicit InspectorSourcesModule(const Dia::Core::StringCRC& instanceId);
    ~InspectorSourcesModule() override;

    // Seam for tests: register against this host instead of resolving the "DebugServerHostModule" ModuleRef.
    void SetHost(DebugServerHostModule* host) { mHostOverride = host; }

protected:
    Dia::ApplicationFlow::StartResult DoStart() override;
    void DoUpdate(const Dia::SimTime::MainTimeContext& ctx) override;
    Dia::ApplicationFlow::StopResult DoStop() override;

private:
    Dia::ApplicationFlow::ModuleRef<DebugServerHostModule> mHost{this, Dia::Core::StringCRC("DebugServerHostModule")};
    DebugServerHostModule* mHostOverride = nullptr;
};

}} // namespace Cluiche::AppFlow
