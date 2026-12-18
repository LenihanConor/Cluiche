#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace Draoi::HexWorld::AssetBundle
{
    enum class WorldSize
    {
        Small,
        Standard,
        Large
    };

    // Terrain is exactly one of: a baked terrain file, or a preset + seed + size.
    struct TerrainSource
    {
        bool        isPreset = false;
        std::string baked;                       // relative path, when !isPreset
        std::string preset;                      // preset id, when isPreset
        uint64_t    seed = 0;                    // when isPreset
        WorldSize   size = WorldSize::Small;     // when isPreset

        bool operator==(const TerrainSource& o) const
        {
            return isPreset == o.isPreset && baked == o.baked && preset == o.preset && seed == o.seed && size == o.size;
        }
    };

    // Parsed `.cowworld` document (envelope format `cow.world_bundle`, version 1).
    // Optional part paths are relative; empty means absent.
    struct WorldBundleSpec
    {
        std::string   displayName;
        TerrainSource terrain;
        std::string   weather;
        std::string   ecology;
        std::string   hydro;
        std::string   startState;

        bool operator==(const WorldBundleSpec& o) const
        {
            return displayName == o.displayName && terrain == o.terrain && weather == o.weather
                && ecology == o.ecology && hydro == o.hydro && startState == o.startState;
        }
    };

    struct BundleParseResult
    {
        bool                     ok = false;
        std::string              error;      // set when !ok
        std::vector<std::string> warnings;   // e.g. unknown top-level keys
        WorldBundleSpec          spec;
    };
}
