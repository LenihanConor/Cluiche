// Weather testbed weather checks (Feature 2): the check list. The guard lives in Draoi (SimRunner EvaluateWithGuards).
#pragma once

#include <DraoiHexWorldSimRunner/BaselineStore.h>
#include <DraoiHexWorldSimRunner/CheckTypes.h>

#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Strings/String128.h>

#include <vector>

namespace CoW {
namespace WeatherTestbed {
namespace WeatherTestbedWeatherChecks {

// Every registered check. Function-local statics, non-owning pointers valid for the process lifetime.
// The concatenation of every ChecksT<n>::All(), in test order, each id once. Same pointers on every call.
const std::vector<const Draoi::HexWorld::SimRunner::ICheck*>& AllChecks();

// The one name table: id -> name, built from the registered checks (each check owns its id string), so it cannot drift from
// AllChecks(). Returns false for an id that is not registered. Drives BaselineStore::Record.
bool NameOf(Dia::Core::StringCRC id, Dia::Core::Containers::String128& out);

// The same table as a Draoi NameLookup (stateless; valid for the process lifetime).
Draoi::HexWorld::SimRunner::NameLookup NameLookupForChecks();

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
