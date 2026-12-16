#include "Types/InspectorPublishStreamSink.h"
#include <DiaObservation/Log/DiaLog.h>

namespace Cluiche { namespace AppFlow {

void InspectorPublishStreamSink::Publish(Dia::Core::StringCRC topic, const Json::Value& payload,
                                         Dia::DebugServer::PublishMode mode)
{
    InspectorPublishEvent evt;
    evt.topic   = topic;
    evt.mode    = mode;
    evt.payload = payload;

    if (!mSend)
    {
        ++mDropped;
        return;
    }

    const Dia::ApplicationFlow::SendResult result = mSend(evt);
    if (result != Dia::ApplicationFlow::SendResult::kDelivered)
    {
        ++mDropped;
        DIA_LOG_WARNING("DebugServer", "InspectorPublish: topic '%s' not delivered cleanly (%llu dropped in total)",
            topic.AsChar(), mDropped);
    }
}

} } // namespace Cluiche::AppFlow
