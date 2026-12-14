// Where the hydrology parameter sidecar text comes from, and the fixed-buffer fault the parameter store reports.
// A Hydrology twin of Weather's IWeatherSidecarSource / ParamError (the Weather types live in a Weather header and the
// two systems must not depend on each other). The module owns a file source; tests inject a counting one (AC 52).
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-module.md (Parameters; ACs 47-52)
#pragma once

#include <cstddef>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

namespace CoW {
namespace Hydrology {

// A parameter fault in fixed buffers (no allocation; safe on the queue-API call path).
struct ParamError
{
    char key[128];
    char reason[256];
    ParamError() { Clear(); }
    void Clear() { key[0] = '\0'; reason[0] = '\0'; }
    void Set(const char* k, const char* r)
    {
        Copy(key, sizeof(key), k);
        Copy(reason, sizeof(reason), r);
    }
    static void Copy(char* dst, size_t cap, const char* src)
    {
        std::strncpy(dst, src != nullptr ? src : "", cap - 1);
        dst[cap - 1] = '\0';
    }
};

class IHydrologySidecarSource
{
public:
    virtual ~IHydrologySidecarSource() {}
    virtual bool Read(std::string& text, std::string& error) = 0;   // false + error when unreadable
};

class HydrologyFileSidecarSource : public IHydrologySidecarSource
{
public:
    explicit HydrologyFileSidecarSource(const std::string& path) : mPath(path) {}
    bool Read(std::string& text, std::string& error) override
    {
        std::ifstream in(mPath, std::ios::binary);
        if (!in.good())
        {
            error = "cannot read " + mPath;
            return false;
        }
        std::stringstream ss;
        ss << in.rdbuf();
        text = ss.str();
        return true;
    }
private:
    std::string mPath;
};

} // namespace Hydrology
} // namespace CoW
