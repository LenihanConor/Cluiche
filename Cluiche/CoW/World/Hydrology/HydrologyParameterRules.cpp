#include "HydrologyParameterRules.h"

#include <cstring>

namespace CoW {
namespace Hydrology {
namespace ParameterRules {

namespace {
const char* const kKeys[] = { "basin.depth_scale", "basin.min_cells", "basin.min_capacity" };
const char* const kPrefixes[] = { "init.", "spinup." };
}

const char* const* InitOnlyKeys(uint32_t& count)
{
    count = static_cast<uint32_t>(sizeof(kKeys) / sizeof(kKeys[0]));
    return kKeys;
}

const char* const* InitOnlyPrefixes(uint32_t& count)
{
    count = static_cast<uint32_t>(sizeof(kPrefixes) / sizeof(kPrefixes[0]));
    return kPrefixes;
}

bool IsInitOnlyKey(const char* dottedKey)
{
    if (dottedKey == nullptr) { return false; }
    for (const char* k : kKeys)
    {
        if (std::strcmp(dottedKey, k) == 0) { return true; }
    }
    for (const char* p : kPrefixes)
    {
        if (std::strncmp(dottedKey, p, std::strlen(p)) == 0) { return true; }
    }
    return false;
}

} // namespace ParameterRules
} // namespace Hydrology
} // namespace CoW
