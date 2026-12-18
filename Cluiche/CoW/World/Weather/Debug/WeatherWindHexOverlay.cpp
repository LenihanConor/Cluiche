#include <World/Weather/Debug/WeatherWindHexOverlay.h>

#ifdef DIA_DEBUG

namespace CoW {
namespace WeatherDebug {

const char* WeatherWindHexOverlay::Id() const { return WeatherWindOverlay::OverlayIdText(); }

} // namespace WeatherDebug
} // namespace CoW

#endif // DIA_DEBUG
