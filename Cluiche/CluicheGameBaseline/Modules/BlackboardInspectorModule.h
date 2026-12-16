#pragma once

#ifdef DIA_DEBUG

#include <DiaApplicationFlow/SimModule.h>
#include <DiaApplicationFlow/PUAffinity.h>
#include <DiaBlackboard/BlackboardRegistry.h>
#include <DiaCore/SimTime/SimTimeContext.h>
#include <DiaDebugServer/IInspectorDataSource.h>
#include <DiaStreams/EventStreamWriter.h>
#include <DiaCore/CRC/StringCRC.h>
#include <memory>
#include "Types/InspectorPublishEvent.h"
#include "Types/InspectorPublishStreamSink.h"

namespace Cluiche { namespace AppFlow {

class BlackboardInspectorSource;

// Owns the BlackboardRegistry on SimPU (boards live there) and publishes blackboard.state
// (kLatest) to Main over the InspectorPublish stream. Game modules reach it with
// ModuleRef<BlackboardInspectorModule> and Register/Unregister their boards in DoStart/DoStop.
class BlackboardInspectorModule : public Dia::ApplicationFlow::SimModule
{
public:
    static const Dia::Core::StringCRC kTypeId;
    static constexpr Dia::ApplicationFlow::PUAffinity kAllowedPUs = Dia::ApplicationFlow::PUAffinity::kSim;
    static constexpr const char* kDescription = "Owns the SimPU BlackboardRegistry and publishes blackboard.state to the debug server";

    explicit BlackboardInspectorModule(const Dia::Core::StringCRC& instanceId);
    ~BlackboardInspectorModule() override;

    Dia::Blackboard::BlackboardRegistry& GetRegistry() { return mRegistry; }

    // Source lifecycle against an explicit sink. DoStart/DoUpdate/DoStop drive these with the stream sink;
    // tests drive them with a fake sink.
    void ActivateSource(Dia::DebugServer::IInspectorPublishSink& sink);
    void TickSource(float dt);
    void DeactivateSource();

protected:
    void                              OnConnectStreams(Dia::ApplicationFlow::Application& app) override;
    Dia::ApplicationFlow::StartResult DoStart()          override;
    void                              DoUpdate(const Dia::SimTime::SimTimeContext& ctx) override;
    Dia::ApplicationFlow::StopResult  DoStop()           override;

private:
    Dia::Blackboard::BlackboardRegistry mRegistry;
    std::unique_ptr<BlackboardInspectorSource> mSource;

    Dia::ApplicationFlow::EventStreamWriter<InspectorPublishEvent> mPublishWriter{
        this, Dia::Core::StringCRC("InspectorPublish")};
    InspectorPublishStreamSink mPublishSink{
        [this](const InspectorPublishEvent& e) { return mPublishWriter.Send(e); }};
};

} } // namespace Cluiche::AppFlow

#endif // DIA_DEBUG
