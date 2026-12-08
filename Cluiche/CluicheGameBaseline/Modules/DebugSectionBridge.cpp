#include "Modules/DebugSectionBridge.h"

#ifdef DIA_DEBUG

#include <DiaObservation/Log/DiaLog.h>
#include "Modules/AppIdentity.h"

namespace Cluiche { namespace AppFlow {

std::string BuildSectionsPayload(const Dia::VisualDebugger::DebugSectionRegistry& registry,
                                 const Dia::VisualDebugger::IToolRefResolver& resolver)
{
    Json::Value sectionsRoot;
    Dia::VisualDebugger::WriteSectionRegistryJSON(registry, sectionsRoot);

    // Add the string key to each section, in the same registration order the export used.
    Json::Value& sections = sectionsRoot["sections"];
    Json::ArrayIndex index = 0;
    registry.VisitAll([&](Dia::VisualDebugger::ISection& section)
    {
        if (index < sections.size())
            sections[index]["key"] = section.GetId().AsChar();
        ++index;
    });

    Json::Value descriptorsRoot;
    Dia::VisualDebugger::WriteDescriptorsJSON(registry, resolver, descriptorsRoot);

    Json::Value root(Json::objectValue);
    root["sections"] = sections;
    root["descriptors"] = descriptorsRoot["descriptors"];

    Json::FastWriter writer;
    writer.omitEndingLineFeed();
    return writer.write(root);
}

bool RouteSectionCommand(Dia::VisualDebugger::DebugSectionRegistry& registry,
                         const char* id, const char* cmd, const char* argsJson)
{
    if (id == nullptr || cmd == nullptr)
        return false;

    Dia::VisualDebugger::ISection* section = registry.Find(Dia::Core::StringCRC(id));
    if (section == nullptr)
        return false;

    Json::Value args;
    Json::Reader reader;
    if (argsJson == nullptr || !reader.parse(argsJson, args) || !args.isObject())
    {
        if (argsJson != nullptr && argsJson[0] != '\0')
            DIA_LOG_WARNING("Debug", "DebugSectionBridge: section '%s' command '%s' has malformed args; passing {}", id, cmd);
        args = Json::Value(Json::objectValue);
    }

    section->OnCommand(Dia::Core::StringCRC(cmd), args);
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
