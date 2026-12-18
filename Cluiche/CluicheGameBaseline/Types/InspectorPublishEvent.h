#pragma once
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Json/external/json/json.h>
#include <DiaDebugServer/IInspectorDataSource.h>

namespace Cluiche { namespace AppFlow {

// One inspector publish from SimPU to MainPU, carried on the "InspectorPublish"
// EventStream. DebugServerHostModule drains these and publishes each through the
// server sink with the same mode. The host need not know the sender.
struct InspectorPublishEvent
{
    Dia::Core::StringCRC          topic;
    Dia::DebugServer::PublishMode mode = Dia::DebugServer::PublishMode::kLatest;
    Json::Value                   payload;
};

} } // namespace Cluiche::AppFlow
