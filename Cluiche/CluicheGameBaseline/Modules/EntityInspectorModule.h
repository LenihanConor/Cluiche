#pragma once

#ifdef DIA_DEBUG

#include <DiaApplicationFlow/SimModule.h>
#include <DiaApplicationFlow/PUAffinity.h>
#include <DiaApplicationFlow/ModuleRefV2.h>
#include <DiaCore/SimTime/SimTimeContext.h>
#include <DiaStreams/EventStreamWriter.h>
#include <DiaCore/CRC/StringCRC.h>
#include "Modules/EntityModule.h"
#include "Modules/SimQueryHostModule.h"
#include "Types/InspectorPublishEvent.h"
#include "Types/InspectorPublishStreamSink.h"


namespace Cluiche { namespace AppFlow {

class EntityInspectorModule : public Dia::ApplicationFlow::SimModule
{
public:
    static const Dia::Core::StringCRC kTypeId;
    static constexpr Dia::ApplicationFlow::PUAffinity kAllowedPUs = Dia::ApplicationFlow::PUAffinity::kSim;
    static constexpr const char* kDescription = "Pushes entity.inspect payloads to the debug server for DiaEntityInspector";

    explicit EntityInspectorModule(const Dia::Core::StringCRC& instanceId);
    ~EntityInspectorModule() override;

protected:
    void                              OnConnectStreams(Dia::ApplicationFlow::Application& app) override;
    Dia::ApplicationFlow::StartResult DoStart()          override;
    void                              DoUpdate(const Dia::SimTime::SimTimeContext& ctx) override;
    Dia::ApplicationFlow::StopResult  DoStop()           override;

private:
    void RegisterHandlers();
    void UnregisterHandlers();
    void PushInspect(uint32_t selectedId);

    Dia::ApplicationFlow::ModuleRef<EntityModule> mEntityRef{this};
    // entity.inspect_request is sim-hosted: the handler runs on this PU (SimPU), next to the entity domain.
    Dia::ApplicationFlow::ModuleRef<SimQueryHostModule> mSimQueryHostRef{this};

    Dia::ApplicationFlow::EventStreamWriter<InspectorPublishEvent> mPublishWriter{
        this, Dia::Core::StringCRC("InspectorPublish")};
    // Sim-side sink: kLatest/kOrdered publishes travel to Main over the InspectorPublish stream.
    InspectorPublishStreamSink mPublishSink{
        [this](const InspectorPublishEvent& e) { return mPublishWriter.Send(e); }};

    bool mQueryRegistered = false;
    bool mWriteRegistered = false;
    bool mFindRegistered  = false;

    int      mSlowPollCounter = 0;
    uint64_t mFrameCounter    = 0;

    static constexpr int kSlowPollInterval = 30;
};

} } // namespace Cluiche::AppFlow

#endif // DIA_DEBUG
