#include "Modules/BlackboardInspectorModule.h"

#ifdef DIA_DEBUG

#include <DiaApplicationFlow/RegistrationMacrosV2.h>
#include <DiaApplicationFlow/Application.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Trace/DiaTrace.h>

#include "Modules/InspectorSources/BlackboardInspectorSource.h"

namespace Cluiche { namespace AppFlow {

const Dia::Core::StringCRC BlackboardInspectorModule::kTypeId("BlackboardInspectorModule");

BlackboardInspectorModule::BlackboardInspectorModule(const Dia::Core::StringCRC& instanceId)
    : SimModule(instanceId)
{}

BlackboardInspectorModule::~BlackboardInspectorModule() = default;

void BlackboardInspectorModule::OnConnectStreams(Dia::ApplicationFlow::Application& app)
{
    mPublishWriter.Connect(app);
}

Dia::ApplicationFlow::StartResult BlackboardInspectorModule::DoStart()
{
    DIA_LOG_INFO("Application", "BlackboardInspectorModule::DoStart");
    ActivateSource(mPublishSink);
    return Dia::ApplicationFlow::StartResult::kReady;
}

void BlackboardInspectorModule::DoUpdate(const Dia::SimTime::SimTimeContext& ctx)
{
    DIA_TRACE_ZONE("BlackboardInspectorModule::DoUpdate", Dia::Observation::Trace::Category::kNone);
    TickSource(ctx.gameDt.AsFloatInSeconds());
}

Dia::ApplicationFlow::StopResult BlackboardInspectorModule::DoStop()
{
    DIA_LOG_INFO("Application", "BlackboardInspectorModule::DoStop");
    DeactivateSource();
    return Dia::ApplicationFlow::StopResult::kDone;
}

void BlackboardInspectorModule::ActivateSource(Dia::DebugServer::IInspectorPublishSink& sink)
{
    if (!mSource)
        mSource = std::make_unique<BlackboardInspectorSource>(mRegistry);
    mSource->Activate(&sink);
}

void BlackboardInspectorModule::TickSource(float dt)
{
    // Subscriber counts are unknown on SimPU (the sink reports kUnknownSubscribers) and the change-detected
    // base returns early on 0 connections, so tick with a constant 1/1: it publishes on first tick and then
    // only when the structural hash changes.
    if (mSource)
        mSource->Tick(dt, 1, 1);
}

void BlackboardInspectorModule::DeactivateSource()
{
    if (mSource)
        mSource->Deactivate();
}

} } // namespace Cluiche::AppFlow

namespace { using BlackboardInspectorModule_ = Cluiche::AppFlow::BlackboardInspectorModule; }
DIA_MODULE(BlackboardInspectorModule_);
DIA_DESCRIBE(BlackboardInspectorModule_::kTypeId,
    "Owns the SimPU BlackboardRegistry and publishes blackboard.state to the debug server");

#endif // DIA_DEBUG
