#pragma once
#include <string>
#include <vector>

namespace CoW {

struct BundleParticipantEntry
{
    std::string kind;
    std::string module;
};

struct BundleModuleConfig
{
    std::vector<BundleParticipantEntry> participants;
    int terrainTimeoutSeconds = 120;
    int readyTimeoutSeconds = 60;
    std::vector<std::string> warnings;   // bad JSON or wrong types; defaults were used for the affected fields
};

// Parses the module config JSON. Never fails: bad input yields defaults plus a warning.
BundleModuleConfig ParseBundleModuleConfig(const char* json);

} // namespace CoW
