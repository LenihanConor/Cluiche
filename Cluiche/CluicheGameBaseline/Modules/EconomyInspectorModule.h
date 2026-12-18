#pragma once

#ifdef DIA_DEBUG

#include <DiaApplicationFlow/SimModule.h>
#include <DiaApplicationFlow/PUAffinity.h>
#include <DiaDebugServer/IInspectorDataSource.h>
#include <DiaStreams/EventStreamWriter.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/SimTime/SimTimeContext.h>
#include <memory>
#include "Types/InspectorPublishEvent.h"
#include "Types/InspectorPublishStreamSink.h"

namespace Dia { namespace Economy {
    class EconomySystem;
    class EconomySchema;
} }

namespace Cluiche { namespace AppFlow {

class EconomyInspectorModule : public Dia::ApplicationFlow::SimModule
{
public:
    static const Dia::Core::StringCRC kTypeId;
    static constexpr Dia::ApplicationFlow::PUAffinity kAllowedPUs = Dia::ApplicationFlow::PUAffinity::kSim;
    static constexpr const char* kDescription = "Pushes economy inspector payloads to the debug server";

    explicit EconomyInspectorModule(const Dia::Core::StringCRC& instanceId);
    ~EconomyInspectorModule() override;

    // Called by a game stage after its EconomySystem is ready.
    // Creates and activates the 4 sources.
    void Bind(Dia::Economy::EconomySystem& system,
              const Dia::Economy::EconomySchema& schema);

    // Called before the stage tears down its EconomySystem.
    void Unbind();

    // Source lifecycle against an explicit sink. DoStart/DoUpdate/DoStop drive these with the stream sink;
    // tests drive them with a fake sink.
    void ActivateSources(Dia::DebugServer::IInspectorPublishSink& sink);
    void TickSources(float dt);
    void DeactivateSources();

protected:
    void                              OnConnectStreams(Dia::ApplicationFlow::Application& app) override;
    Dia::ApplicationFlow::StartResult DoStart()          override;
    void                              DoUpdate(const Dia::SimTime::SimTimeContext& ctx) override;
    Dia::ApplicationFlow::StopResult  DoStop()            override;

private:
    Dia::DebugServer::IInspectorPublishSink* mSink = nullptr;

    Dia::ApplicationFlow::EventStreamWriter<InspectorPublishEvent> mPublishWriter{
        this, Dia::Core::StringCRC("InspectorPublish")};
    InspectorPublishStreamSink mPublishSink{
        [this](const InspectorPublishEvent& e) { return mPublishWriter.Send(e); }};
    bool mSourcesActive = false;

    std::unique_ptr<Dia::DebugServer::IInspectorDataSource> mSchemaSource;
    std::unique_ptr<Dia::DebugServer::IInspectorDataSource> mInstancesSource;
    std::unique_ptr<Dia::DebugServer::IInspectorDataSource> mModifiersSource;
    std::unique_ptr<Dia::DebugServer::IInspectorDataSource> mEventsSource;
};

} } // namespace Cluiche::AppFlow

#endif // DIA_DEBUG
