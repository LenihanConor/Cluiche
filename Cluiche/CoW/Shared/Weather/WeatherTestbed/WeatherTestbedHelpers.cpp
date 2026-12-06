// Weather testbed helpers (Feature 2).
#include <Shared/Weather/WeatherTestbed/WeatherTestbedHelpers.h>

namespace CoW {
namespace WeatherTestbed {

bool SeasonOfWeek(uint32_t week, Draoi::HexWorld::Weather::Season& out)
{
    using Draoi::HexWorld::Weather::Season;
    if (week < 1 || week > 52)
        return false;
    out = static_cast<Season>((week - 1) / 13);
    return true;
}

}  // namespace WeatherTestbed
}  // namespace CoW
