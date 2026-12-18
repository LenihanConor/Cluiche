#pragma once
// Hand-written POD bus messages, following GameSpeedMessages.h. Must stay trivially copyable.
// Register on the bus with bus.RegisterType<T, N>().
#include <DiaCore/CRC/StringCRC.h>
#include <cstdint>
#include <cstring>

namespace CoW {

// bundleId is the StringCRC value of the bundle id.
struct WorldBundleLoaded
{
    static inline const Dia::Core::StringCRC kTypeId{ "CoW.WorldBundleLoaded" };
    uint32_t bundleId = 0;
};

struct WorldBundleFailed
{
    static inline const Dia::Core::StringCRC kTypeId{ "CoW.WorldBundleFailed" };
    uint32_t bundleId = 0;
    uint32_t step = 0;
    char message[96] = {};
};

// Published once per successful save, after the asset file and the catalogue record are both written.
// kind: weather | ecology | hydro | bake | startstate | bundle. Text is truncated (NUL-terminated).
struct WorldAssetSaved
{
    static inline const Dia::Core::StringCRC kTypeId{ "CoW.WorldAssetSaved" };
    char kind[16] = {};
    char id[56] = {};
};

inline WorldAssetSaved MakeSaved(const char* kind, const char* id)
{
    WorldAssetSaved m;
    if (kind != nullptr) { std::strncpy(m.kind, kind, sizeof(m.kind) - 1); }
    if (id != nullptr) { std::strncpy(m.id, id, sizeof(m.id) - 1); }
    return m;
}

// Builds a failure message; the text is truncated to 95 characters plus NUL.
inline WorldBundleFailed MakeFailed(uint32_t bundleId, uint32_t step, const char* text)
{
    WorldBundleFailed m;
    m.bundleId = bundleId;
    m.step = step;
    if (text != nullptr)
    {
        std::strncpy(m.message, text, sizeof(m.message) - 1);
        m.message[sizeof(m.message) - 1] = '\0';
    }
    return m;
}

} // namespace CoW
