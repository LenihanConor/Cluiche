#pragma once
////////////////////////////////////////////////////////////////////////////////
// InspectorPublishStreamSink.h
//
// IInspectorPublishSink for SimPU: each Publish becomes one InspectorPublishEvent
// handed to a send function (normally EventStreamWriter<InspectorPublishEvent>::Send
// on the "InspectorPublish" stream). A send that did not deliver cleanly (stream
// full, writer not connected) is counted and logged, never silent.
//
// Subscriber counts are unknown on SimPU (ODQ 1): GetSubscriberCount returns
// kUnknownSubscribers, so sources publish regardless.
////////////////////////////////////////////////////////////////////////////////
#include "Types/InspectorPublishEvent.h"
#include <DiaDebugServer/IInspectorDataSource.h>
#include <DiaStreams/SendResult.h>
#include <functional>

namespace Cluiche { namespace AppFlow {

class InspectorPublishStreamSink final : public Dia::DebugServer::IInspectorPublishSink
{
public:
    using SendFn = std::function<Dia::ApplicationFlow::SendResult(const InspectorPublishEvent&)>;

    explicit InspectorPublishStreamSink(SendFn send) : mSend(std::move(send)) {}

    void Publish(Dia::Core::StringCRC topic, const Json::Value& payload,
                 Dia::DebugServer::PublishMode mode) override;

    unsigned int GetSubscriberCount(Dia::Core::StringCRC) const override { return kUnknownSubscribers; }

    // Events that were not delivered cleanly (any SendResult other than kDelivered).
    unsigned long long GetDroppedCount() const { return mDropped; }

private:
    SendFn             mSend;
    unsigned long long mDropped = 0;
};

} } // namespace Cluiche::AppFlow
