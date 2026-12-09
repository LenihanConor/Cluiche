// A4 weather test terrains: deterministic hand-built worlds for preset and regression tests.
// Ships with the library (no gtest dependency). Spec: docs/specs/applications/cow/systems/draoihexworldweather/presets-and-regression.md
#pragma once

#include <DraoiHexWorld/BiomeRegistry.h>
#include <DraoiHexWorld/WorldCellFields.h>
#include <DraoiHexWorldWeather/WeatherTypes.h>

#include <cstdint>
#include <memory>
#include <vector>

namespace Draoi {
namespace HexWorld {
namespace Weather {
namespace Testing {

// The coast-and-ridge test world: west third ocean, a one-cell coast, a lowland plain, a north-south ridge near 60% of
// the width, a leeward interior at elevation 0.3. No RNG. Named lists are sorted ascending and de-duplicated.
// Land-only lists (coastal, inland, windward, leeward, lowland) exclude ocean cells; `mountain` is elevation >= 0.6.
struct CoastRange
{
    WeatherTerrain terrain;

    uint32_t oceanColumns = 0;   // columns [0, oceanColumns) are ocean
    uint32_t coastColumn = 0;    // the one-cell-wide coast
    uint32_t ridgeColumn = 0;    // the ridge crest (elevation 1.0)

    std::vector<uint32_t> coastal;    // land cells 1..2 hex steps from ocean
    std::vector<uint32_t> inland;     // land cells at least 6 hex steps from ocean
    std::vector<uint32_t> windward;   // land cells between the coast and the ridge crest (west of it)
    std::vector<uint32_t> leeward;    // land cells east of the ridge crest
    std::vector<uint32_t> mountain;   // elevation >= 0.6
    std::vector<uint32_t> lowland;    // land cells with elevation < 0.4

    // Fields over `terrain`: terrain.elevation, terrain.latitude, terrain.water_source (0 none, 1 ocean, 2 lake, 3 river),
    // terrain.is_ocean (bool), biome.index, and biome.tag.<name> (bool) for every registry tag. Valid while this
    // result (or a copy of it) is alive; the biome registry passed to MakeCoastRange must outlive it.
    std::shared_ptr<WorldCellFields> fields;
    std::shared_ptr<const void>      fieldBacking;   // owns the arrays the readers point at
};

// Uses the shipped biome registry (BiomeTestRegistry). Biomes are chosen through registry roles and tags only.
CoastRange MakeCoastRange(uint32_t width, uint32_t height);
CoastRange MakeCoastRange(uint32_t width, uint32_t height, const BiomeRegistry& registry);

} // namespace Testing
} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
