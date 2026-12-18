#include "SimHostCatalogue.h"

#include <DiaCore/CRC/StringCRC.h>

#include <vector>

namespace CoW {
namespace Scenarios {

const CommandSpec* SimHostCatalogue::Find(const std::string& command) const
{
    const auto cached = mCache.find(command);
    if (cached != mCache.end()) { return &cached->second; }

    const Dia::DebugServer::SimHelpStored* help = mHost.GetHelp(Dia::Core::StringCRC(command.c_str()));
    if (help == nullptr) { return nullptr; }

    // The stored strings live as long as the registration; SpecFromValueParams copies what it needs.
    std::vector<Dia::API::ValueParam> params;
    params.reserve(help->paramCount);
    for (uint32_t i = 0; i < help->paramCount; ++i)
    {
        const Dia::DebugServer::SimParamStored& p = help->params[i];
        Dia::API::ValueParam v;
        v.name = p.name;
        v.type = p.type;
        v.required = p.required;
        v.description = p.description;
        v.unit = p.unit;
        v.hasRange = p.hasRange;
        v.min = p.min;
        v.max = p.max;
        v.enumValues = p.enumValues[0] != '\0' ? p.enumValues : nullptr;
        params.push_back(v);
    }
    const CommandSpec spec = SpecFromValueParams(command.c_str(), params.data(), static_cast<unsigned int>(params.size()));
    return &(mCache[command] = spec);
}

} // namespace Scenarios
} // namespace CoW
