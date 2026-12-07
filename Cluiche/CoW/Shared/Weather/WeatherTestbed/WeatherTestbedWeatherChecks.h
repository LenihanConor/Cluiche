// Weather testbed weather checks (Feature 2): the check list. The guard lives in Draoi (SimRunner EvaluateWithGuards).
#pragma once

#include <DraoiHexWorldSimRunner/CheckTypes.h>

#include <vector>

namespace CoW {
namespace WeatherTestbed {
namespace WeatherTestbedWeatherChecks {

// Every registered check. Function-local statics, non-owning pointers valid for the process lifetime.
// The concatenation of every ChecksT<n>::All(), in test order, each id once. Same pointers on every call.
const std::vector<const Draoi::HexWorld::SimRunner::ICheck*>& AllChecks();

// Adds every check once to any registry with `Add(const ICheck&)`. (Feature 4's CheckRegistry will be the real target;
// until it exists the tests use a minimal local registry.)
template <class Registry>
void RegisterAll(Registry& registry)
{
    for (const Draoi::HexWorld::SimRunner::ICheck* check : AllChecks()) registry.Add(*check);
}

}  // namespace WeatherTestbedWeatherChecks
}  // namespace WeatherTestbed
}  // namespace CoW
