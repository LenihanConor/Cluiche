#include "Modules/InspectorSources/AppStateSource.h"

namespace Cluiche { namespace AppFlow {

AppStateSource::AppStateSource(const Dia::DebugServer::IDebugStateProvider* state)
    : mState(state)
{
}

Dia::Core::StringCRC AppStateSource::GetTopic() const
{
    static const Dia::Core::StringCRC kTopic("app.state");
    return kTopic;
}

Dia::DebugServer::SourcePolicy AppStateSource::GetPolicy() const
{
    return { Dia::DebugServer::SourceStrategy::kChangeDetected, 0.0f, 0, 0.0f };
}

unsigned int AppStateSource::CollectAndHash(Json::Value& payload)
{
    if (!mState) return 0;

    const Dia::Core::StringCRC stage = mState->GetCurrentStage();
    const bool transitioning = mState->IsTransitioning();
    const bool shuttingDown  = mState->IsShuttingDown();

    payload["stage"]        = stage.AsChar();
    payload["transitioning"] = transitioning;
    payload["shuttingDown"]  = shuttingDown;

    unsigned int hash = 0;
    for (const char* c = stage.AsChar(); *c; ++c)
        hash = HashCombine(hash, static_cast<unsigned int>(*c));
    hash = HashCombine(hash, transitioning ? 1u : 0u);
    hash = HashCombine(hash, shuttingDown ? 2u : 0u);
    return hash;
}

}} // namespace Cluiche::AppFlow
