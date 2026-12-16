#pragma once
#include <DiaDebugServer/InspectorDataSourceBase.h>
#include <DiaApplicationFlow/IApplicationInspectable.h>
#include <DiaDebugServer/DebugServer.h>

namespace Cluiche { namespace AppFlow {

// Broadcasts app.event — stage transitions, module state changes, shutdown.
// Event-driven: fires from the $lifecycle stream tap. Unlimited rate.
class LifecycleEventSource final : public Dia::DebugServer::EventDrivenSourceBase
{
public:
    LifecycleEventSource(Dia::ApplicationFlow::IApplicationInspectable* app,
                         const double* uptimeSecs,
                         Dia::DebugServer::DebugServer* stageBroadcaster = nullptr);

    Dia::Core::StringCRC           GetTopic()  const override;
    Dia::DebugServer::SourcePolicy GetPolicy() const override;
    void Activate(Dia::DebugServer::IInspectorPublishSink* sink) override;
    void Deactivate() override;

private:
    Dia::ApplicationFlow::IApplicationInspectable* mApp        = nullptr;
    const double*                                  mUptimeSecs = nullptr;
    Dia::DebugServer::DebugServer*                 mStageBroadcaster = nullptr; // Main-only: BroadcastStageTransition
    unsigned int                                   mTapId      = 0;
};

}} // namespace Cluiche::AppFlow
