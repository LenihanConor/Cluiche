// Weather testbed storm cell chooser (Feature 3, run R4): the cell the storm forcing is placed on.
#pragma once

#include <DraoiHexWorldWeather/WeatherTypes.h>

#include <cstdint>

namespace CoW {
namespace WeatherTestbed {

// A storm needs open sea to travel from: at least this many hex steps from the map edge.
constexpr uint32_t kStormMinEdgeSteps = 6;

// The ocean cell nearest the map centre (hex steps from the centre cell) that is at least kStormMinEdgeSteps from the map
// edge; ties go to the lowest cell index. Returns false and leaves `cell` untouched when the terrain is inconsistent or has
// no such cell (the run is then an InvalidWorld: the world has no usable ocean).
bool ChooseStormCell(const Draoi::HexWorld::Weather::WeatherTerrain& terrain, uint32_t& cell);

}  // namespace WeatherTestbed
}  // namespace CoW
