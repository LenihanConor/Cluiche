// The weather preset type lives in Draoi (pure sim code); CoW queues it by value (it is move-only).
#pragma once

#include <DraoiHexWorldWeather/WeatherPreset.h>

namespace CoW {
namespace Weather {

using WeatherPreset = Draoi::HexWorld::Weather::WeatherPreset;

} // namespace Weather
} // namespace CoW
