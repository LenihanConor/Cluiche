#pragma once
// In-process API of the HexWorldAssetBundle module for stage code on SimPU. Shaped like IWeatherTestbedBundleLoader
// (RequestLoad / Poll / IsReady) so the WeatherTestbed adapter is a thin wrapper. Plain data; no module types.
#include <cstdint>
#include <string>
#include <vector>

namespace CoW {

enum class WorldBundlePoll : uint8_t
{
    kPending,   // a load is in flight
    kLoaded,    // `status` is filled in
    kFailed,    // the load failed (or none was requested); `error` names why
};

struct WorldBundleStatus
{
    std::string bundleId;                 // loaded bundle id; empty when none or a terrain-only load
    std::string terrainSize;              // from the terrain participant's Capture() "size"; empty when unknown
    std::string contentHash;              // from the terrain participant's Capture() "hash"; empty when unknown
    uint32_t worldRevision = 0;           // revision the parameter participants must reach (IsReady)
    std::vector<std::string> staleParts;  // "weather" | "ecology" | "hydro" | "startState" parts reported stale
    std::string state;                    // Describe(): "idle", the step name, "done", "partial" or "failed"
    std::string lastError;                // Describe(): the last failure text, empty when none
    bool partial = false;                 // loaded with the start state skipped (participants not ready in time)
};

class IHexWorldAssetBundleApi
{
public:
    virtual ~IHexWorldAssetBundleApi() = default;

    // False = not accepted (a bundle is loading, or the id is refused); `error` says why.
    virtual bool RequestLoad(const char* bundleId, std::string& error) = 0;
    // Progress of the request in flight. kLoaded fills `status`; kFailed fills `error`.
    virtual WorldBundlePoll Poll(WorldBundleStatus& status, std::string& error) = 0;
    // True when every parameter participant has caught up with `worldRevision`.
    virtual bool IsReady(uint32_t worldRevision) const = 0;
    // Current status without side effects.
    virtual WorldBundleStatus Describe() const = 0;
    // Ids of the world bundles on disk, sorted. Empty when they cannot be listed.
    virtual std::vector<std::string> ListBundleIds() const { return {}; }
};

} // namespace CoW
