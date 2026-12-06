// Weather testbed weather checks (Feature 2).
#include <Shared/Weather/WeatherTestbed/WeatherTestbedWeatherChecks.h>

namespace CoW {
namespace WeatherTestbed {
namespace WeatherTestbedWeatherChecks {

const std::vector<const Draoi::HexWorld::SimRunner::ICheck*>& AllChecks()
{
    static const std::vector<const Draoi::HexWorld::SimRunner::ICheck*> sChecks;   // checks arrive in plan tasks 7-15
    return sChecks;
}

}  // namespace WeatherTestbedWeatherChecks
}  // namespace WeatherTestbed
}  // namespace CoW
