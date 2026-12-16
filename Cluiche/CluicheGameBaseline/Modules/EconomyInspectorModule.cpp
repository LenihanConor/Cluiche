#include "Modules/EconomyInspectorModule.h"

#ifdef DIA_DEBUG

#include <DiaApplicationFlow/RegistrationMacrosV2.h>
#include <DiaApplicationFlow/Application.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Trace/DiaTrace.h>

#include "Modules/InspectorSources/EconomySchemaSource.h"
#include "Modules/InspectorSources/EconomyInstancesSource.h"
#include "Modules/InspectorSources/EconomyModifiersSource.h"
#include "Modules/InspectorSources/EconomyEventsSource.h"

namespace Cluiche { namespace AppFlow {

const Dia::Core::StringCRC EconomyInspectorModule::kTypeId("EconomyInspectorModule");

EconomyInspectorModule::EconomyInspectorModule(const Dia::Core::StringCRC& instanceId)
    : SimModule(instanceId)
{}

EconomyInspectorModule::~EconomyInspectorModule()
{
    DeactivateSources();
}

void EconomyInspectorModule::OnConnectStreams(Dia::ApplicationFlow::Application& app)
{
    mPublishWriter.Connect(app);
}

Dia::ApplicationFlow::StartResult EconomyInspectorModule::DoStart()
{
    DIA_LOG_INFO("Application", "EconomyInspectorModule::DoStart");
    ActivateSources(mPublishSink);
    return Dia::ApplicationFlow::StartResult::kReady;
}

void EconomyInspectorModule::DoUpdate(const Dia::SimTime::SimTimeContext& ctx)
{
    DIA_TRACE_ZONE("EconomyInspectorModule::DoUpdate", Dia::Observation::Trace::Category::kNone);
    TickSources(ctx.gameDt.AsFloatInSeconds());
}

void EconomyInspectorModule::TickSources(float dt)
{
    if (!mSourcesActive)
        return;

    // Subscriber counts are unknown on SimPU (the sink reports kUnknownSubscribers) and the change-detected
    // base returns early on 0 connections, so tick with a constant 1/1: each source publishes on first tick
    // and then only when its structural hash changes.
    if (mSchemaSource)    mSchemaSource->Tick(dt, 1, 1);
    if (mInstancesSource) mInstancesSource->Tick(dt, 1, 1);
    if (mModifiersSource) mModifiersSource->Tick(dt, 1, 1);
    if (mEventsSource)    mEventsSource->Tick(dt, 1, 1);
}

Dia::ApplicationFlow::StopResult EconomyInspectorModule::DoStop()
{
    DIA_LOG_INFO("Application", "EconomyInspectorModule::DoStop");
    DeactivateSources();
    mSink = nullptr;
    return Dia::ApplicationFlow::StopResult::kDone;
}

void EconomyInspectorModule::Bind(Dia::Economy::EconomySystem& system,
                                   const Dia::Economy::EconomySchema& schema)
{
    if (mSourcesActive)
        DeactivateSources();

    mSchemaSource    = std::make_unique<EconomySchemaSource>(schema, system);
    mInstancesSource = std::make_unique<EconomyInstancesSource>(system);
    mModifiersSource = std::make_unique<EconomyModifiersSource>(system);
    mEventsSource    = std::make_unique<EconomyEventsSource>(system);

    if (mSink)
    {
        ActivateSources(*mSink);
        DIA_LOG_INFO("Application", "EconomyInspectorModule::Bind — 4 sources activated");
    }
    else
    {
        DIA_LOG_INFO("Application", "EconomyInspectorModule::Bind — 4 sources created, activation deferred until a sink is attached (DoStart)");
    }
}

void EconomyInspectorModule::Unbind()
{
    DeactivateSources();
    mSchemaSource.reset();
    mInstancesSource.reset();
    mModifiersSource.reset();
    mEventsSource.reset();
    DIA_LOG_INFO("Application", "EconomyInspectorModule::Unbind — sources released");
}

void EconomyInspectorModule::ActivateSources(Dia::DebugServer::IInspectorPublishSink& sink)
{
    mSink = &sink;
    if (mSourcesActive)
        return;
    if (mSchemaSource)    mSchemaSource->Activate(&sink);
    if (mInstancesSource) mInstancesSource->Activate(&sink);
    if (mModifiersSource) mModifiersSource->Activate(&sink);
    if (mEventsSource)    mEventsSource->Activate(&sink);
    mSourcesActive = mSchemaSource || mInstancesSource || mModifiersSource || mEventsSource;
}

void EconomyInspectorModule::DeactivateSources()
{
    if (!mSourcesActive)
        return;
    if (mEventsSource)    mEventsSource->Deactivate();
    if (mModifiersSource) mModifiersSource->Deactivate();
    if (mInstancesSource) mInstancesSource->Deactivate();
    if (mSchemaSource)    mSchemaSource->Deactivate();
    mSourcesActive = false;
}

} } // namespace Cluiche::AppFlow

namespace { using EconomyInspectorModule_ = Cluiche::AppFlow::EconomyInspectorModule; }
DIA_MODULE(EconomyInspectorModule_);
DIA_DESCRIBE(EconomyInspectorModule_::kTypeId,
    "Pushes economy inspector payloads (instances/modifiers/events/schema) to the debug server");

#endif // DIA_DEBUG
