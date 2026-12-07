// Weather testbed weather checks (Feature 2).
#include <Shared/Weather/WeatherTestbed/WeatherTestbedWeatherChecks.h>

#include <Shared/Weather/WeatherTestbed/WeatherTestbedChecksT1.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedChecksT2.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedChecksT3.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedChecksT4.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedChecksT5.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedChecksT6.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedChecksT7.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedChecksT8.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedChecksT9.h>

namespace CoW {
namespace WeatherTestbed {
namespace WeatherTestbedWeatherChecks {

const std::vector<const Draoi::HexWorld::SimRunner::ICheck*>& AllChecks()
{
    // Test order T1..T9; each ChecksT<n>::All() holds function-local statics, so the pointers are stable for the process.
    static const std::vector<const Draoi::HexWorld::SimRunner::ICheck*> sChecks = [] {
        std::vector<const Draoi::HexWorld::SimRunner::ICheck*> all;
        for (const auto* list : {&ChecksT1::All(), &ChecksT2::All(), &ChecksT3::All(), &ChecksT4::All(), &ChecksT5::All(),
                                 &ChecksT6::All(), &ChecksT7::All(), &ChecksT8::All(), &ChecksT9::All()})
            all.insert(all.end(), list->begin(), list->end());
        return all;
    }();
    return sChecks;
}

bool NameOf(Dia::Core::StringCRC id, Dia::Core::Containers::String128& out)
{
    for (const Draoi::HexWorld::SimRunner::ICheck* check : AllChecks())
    {
        if (check->Id() == id)
        {
            out.SetText(check->Id().AsChar());
            return true;
        }
    }
    return false;
}

Draoi::HexWorld::SimRunner::NameLookup NameLookupForChecks()
{
    Draoi::HexWorld::SimRunner::NameLookup lookup;
    lookup.nameOf = [](void*, Dia::Core::StringCRC id, Dia::Core::Containers::String128& out) { return NameOf(id, out); };
    return lookup;
}

}  // namespace WeatherTestbedWeatherChecks
}  // namespace WeatherTestbed
}  // namespace CoW
