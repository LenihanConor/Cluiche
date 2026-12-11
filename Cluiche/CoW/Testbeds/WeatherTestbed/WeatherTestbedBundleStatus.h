#pragma once
// WeatherTestbedBundleStatus: what the WeatherTestbed card and `cow.weathertestbed.status` report about the loaded world
// bundle (read-only): id, size, terrain hash and revision. Plain data; no dependencies on unbuilt systems.
// Spec: docs/specs/applications/cow/systems/weathertestbed/stage-and-world.md (bundle load, status, AC 4).
#include <cstdint>
#include <string>

namespace CoW {

struct WeatherTestbedBundleStatus
{
    std::string bundleId;        // e.g. "coast_range"
    std::string size;            // e.g. "Small"
    uint64_t    terrainHash = 0; // the bundle's recorded terrain hash
    uint32_t    revision = 0;    // world revision the weather must reach (IsReady(revision))

    bool operator==(const WeatherTestbedBundleStatus& o) const
    {
        return bundleId == o.bundleId && size == o.size && terrainHash == o.terrainHash && revision == o.revision;
    }
};

} // namespace CoW
