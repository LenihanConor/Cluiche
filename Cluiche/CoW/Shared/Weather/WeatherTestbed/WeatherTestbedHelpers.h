// Weather testbed helpers (Feature 2).
#pragma once

#include <DraoiHexWorldWeather/WeatherTypes.h>

#include <stdint.h>

namespace CoW {
namespace WeatherTestbed {

// Season of a 1-based week-of-year: Spring 1-13, Summer 14-26, Autumn 27-39, Winter 40-52.
// Returns false (out untouched) for week 0 or > 52.
bool SeasonOfWeek(uint32_t week, Draoi::HexWorld::Weather::Season& out);

}  // namespace WeatherTestbed
}  // namespace CoW
