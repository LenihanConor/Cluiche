// Weather testbed weather checks (Feature 2): the check list. The guard lives in Draoi (SimRunner EvaluateWithGuards).
#pragma once

#include <DraoiHexWorldSimRunner/CheckTypes.h>

#include <vector>

namespace CoW {
namespace WeatherTestbed {
namespace WeatherTestbedWeatherChecks {

// Every registered check. Function-local statics, non-owning pointers valid for the process lifetime.
const std::vector<const Draoi::HexWorld::SimRunner::ICheck*>& AllChecks();

}  // namespace WeatherTestbedWeatherChecks
}  // namespace WeatherTestbed
}  // namespace CoW
