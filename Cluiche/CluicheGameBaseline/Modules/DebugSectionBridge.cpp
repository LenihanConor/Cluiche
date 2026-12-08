#include "Modules/DebugSectionBridge.h"

#ifdef DIA_DEBUG

#include <DiaObservation/Log/DiaLog.h>
#include "Modules/AppIdentity.h"

namespace Cluiche { namespace AppFlow {

namespace
{
    // Shared tail: parse args (bad args become {}) and invoke. 'idText'/'cmdText' are for the log line only.
    void InvokeSection(Dia::VisualDebugger::ISection& section, Dia::Core::StringCRC cmd, const char* argsJson,
                       const char* idText, const char* cmdText)
    {
        Json::Value args;
        Json::Reader reader;
        if (argsJson == nullptr || !reader.parse(argsJson, args) || !args.isObject())
        {
            if (argsJson != nullptr && argsJson[0] != '\0')
                DIA_LOG_WARNING("Debug", "DebugSectionBridge: section '%s' command '%s' has malformed args; passing {}", idText, cmdText);
            args = Json::Value(Json::objectValue);
        }
        section.OnCommand(cmd, args);
    }
}

bool RouteSectionCommand(Dia::VisualDebugger::DebugSectionRegistry& registry,
                         const char* id, const char* cmd, const char* argsJson)
{
    if (id == nullptr || cmd == nullptr)
        return false;

    Dia::VisualDebugger::ISection* section = registry.Find(Dia::Core::StringCRC(id));
    if (section == nullptr)
        return false;

    InvokeSection(*section, Dia::Core::StringCRC(cmd), argsJson, id, cmd);
    return true;
}

bool RouteSectionCommand(Dia::VisualDebugger::DebugSectionRegistry& registry,
                         Dia::Core::StringCRC id, Dia::Core::StringCRC cmd, const char* argsJson)
{
    Dia::VisualDebugger::ISection* section = registry.Find(id);
    if (section == nullptr)
        return false;

    InvokeSection(*section, cmd, argsJson, id.AsChar(), cmd.AsChar());
    return true;
}

void BuildSection::GetJSONState(Json::Value& out)
{
    out = Json::Value(Json::objectValue);
#ifdef NDEBUG
    out["config"] = "Release";
#else
    out["config"] = "Debug";
#endif
    out["app"] = CurrentAppIdentity().name;
}

void BuildSection::OnCommand(Dia::Core::StringCRC, const Json::Value&)
{
    // No commands: read-only section.
}

} } // namespace Cluiche::AppFlow

#endif // DIA_DEBUG
