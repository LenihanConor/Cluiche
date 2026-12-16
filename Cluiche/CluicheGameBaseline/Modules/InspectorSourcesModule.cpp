#include "Modules/InspectorSourcesModule.h"

#include <DiaApplicationFlow/Application.h>
#include <DiaApplicationFlow/IApplicationControl.h>
#include <DiaApplicationFlow/IApplicationInspectable.h>
#include <DiaApplicationFlow/RegistrationMacrosV2.h>
#include <DiaObservation/Log/DiaLog.h>
#include <Modules/DebugServerHostModule.h>
#include <Modules/InspectorSources/AppStateSource.h>
#include <Modules/InspectorSources/BlackboardInspectorSource.h>
#include <Modules/InspectorSources/LifecycleEventSource.h>
#include <Modules/InspectorSources/ModuleStateSource.h>
#include <Modules/InspectorSources/StreamStateSource.h>
#include <Modules/InspectorSources/TimingAggregateSource.h>

#include <memory>

namespace Cluiche { namespace AppFlow {

const Dia::Core::StringCRC InspectorSourcesModule::kTypeId("InspectorSourcesModule");

InspectorSourcesModule::InspectorSourcesModule(const Dia::Core::StringCRC& instanceId)
    : MainModule(instanceId)
{
}

InspectorSourcesModule::~InspectorSourcesModule() = default;

Dia::ApplicationFlow::StartResult InspectorSourcesModule::DoStart()
{
    DebugServerHostModule* host = mHostOverride ? mHostOverride : mHost.Get();
    if (!host)
    {
        DIA_LOG_ERROR("DebugServer", "InspectorSourcesModule: DebugServerHostModule not found - no inspector sources registered");
        return Dia::ApplicationFlow::StartResult::kReady;
    }

    auto* app = dynamic_cast<Dia::ApplicationFlow::IApplicationInspectable*>(GetApplication());

    host->RegisterSource(std::make_unique<ModuleStateSource>(app));
    host->RegisterSource(std::make_unique<StreamStateSource>(app));
    host->RegisterSource(std::make_unique<TimingAggregateSource>(app));
    host->RegisterSource(std::make_unique<LifecycleEventSource>(app, host->GetUptimeSecsPtr(), host->GetServer()));
    host->RegisterSource(std::make_unique<BlackboardInspectorSource>(host->GetBlackboardRegistry()));
    host->RegisterSource(std::make_unique<AppStateSource>(host->GetStateProvider()));
    return Dia::ApplicationFlow::StartResult::kReady;
}

void InspectorSourcesModule::DoUpdate(const Dia::SimTime::MainTimeContext& /*ctx*/)
{
}

Dia::ApplicationFlow::StopResult InspectorSourcesModule::DoStop()
{
    // The host owns the sources and tears down any left at its own stop; remove ours now so a
    // restart of this module alone does not register them twice.
    DebugServerHostModule* host = mHostOverride ? mHostOverride : mHost.Get();
    if (host)
    {
        for (const char* topic : { "app.modules", "app.streams", "app.timings", "app.event", "blackboard.state", "app.state" })
            host->UnregisterSource(Dia::Core::StringCRC(topic));
    }
    return Dia::ApplicationFlow::StopResult::kDone;
}

}} // namespace Cluiche::AppFlow

namespace { using InspectorSourcesModule_ = Cluiche::AppFlow::InspectorSourcesModule; }
DIA_MODULE(InspectorSourcesModule_);
DIA_DESCRIBE(InspectorSourcesModule_::kTypeId, "Registers the baseline MainPU inspector data sources with the debug server host.");
