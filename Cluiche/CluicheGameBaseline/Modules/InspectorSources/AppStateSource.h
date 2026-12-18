#pragma once
#include <DiaDebugServer/InspectorDataSourceBase.h>
#include <DiaDebugServer/IDebugStateProvider.h>

namespace Cluiche { namespace AppFlow {

// Publishes app.state: {stage, transitioning, shuttingDown}. Change-detected, so a late
// subscriber gets the current value from the server's retained copy (IDC-002).
// The payload keys match what DiaApplicationFlowInspectorPlugin reads for live.state.
class AppStateSource final : public Dia::DebugServer::ChangeDetectedSourceBase
{
public:
    explicit AppStateSource(const Dia::DebugServer::IDebugStateProvider* state);

    Dia::Core::StringCRC           GetTopic()  const override;
    Dia::DebugServer::SourcePolicy GetPolicy() const override;

protected:
    unsigned int CollectAndHash(Json::Value& payload) override;

private:
    const Dia::DebugServer::IDebugStateProvider* mState = nullptr;
};

}} // namespace Cluiche::AppFlow
