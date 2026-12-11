// Weather testbed Distance helpers (Feature 2).
#pragma once

#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DraoiHexWorldWeather/WeatherTypes.h>

#include <stdint.h>

namespace CoW {
namespace WeatherTestbed {

enum class SourcePredicate : uint8_t
{
    OceanOnly,   // cells with WaterSource::Ocean (lakes and rivers are not sources)
    AnyWater,    // cells with any WaterSource other than None
    MapEdge      // cells on the grid boundary
};

// Held by cells no source reaches (or when no cell is a source). Callers exclude these from bands.
constexpr uint32_t kUnreachable = 0xFFFFFFFFu;

// Multi-source hex-step BFS over Dia::Geometry2D::HexTopology(width, height). `out` is fully replaced with
// width*height entries (source cells 0, others the exact step count or kUnreachable). Returns false (out cleared)
// when the terrain is not consistent.
bool ComputeDistance(const Draoi::HexWorld::Weather::WeatherTerrain& terrain, SourcePredicate predicate,
                     Dia::Core::Containers::DynamicArray<uint32_t>& out);

}  // namespace WeatherTestbed
}  // namespace CoW
