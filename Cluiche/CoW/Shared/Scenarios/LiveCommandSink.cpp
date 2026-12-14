#include "LiveCommandSink.h"

namespace CoW {
namespace Scenarios {

bool LiveCommandSink::Execute(const std::string& command, const Json::Value& args, std::string& error)
{
    if (!mExecutor)
    {
        error = "no command dispatch available for '" + command + "'";
        return false;
    }
    Json::Value result;
    switch (mExecutor(command, args, result))
    {
    case Dia::DebugServer::SimReplyStatus::Ok:
        break;
    case Dia::DebugServer::SimReplyStatus::UnknownName:
        error = "unknown command '" + command + "'";
        return false;
    default:
        error = "command '" + command + "' failed in its handler";
        return false;
    }
    if (result.isObject() && result.isMember("success") && result["success"].isBool() && !result["success"].asBool())
    {
        error = result.get("error", "command refused").asString();
        return false;
    }
    return true;
}

} // namespace Scenarios
} // namespace CoW
