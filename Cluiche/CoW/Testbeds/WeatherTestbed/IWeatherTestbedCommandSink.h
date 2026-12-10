#pragma once
// IWeatherTestbedCommandSink: the seam through which WeatherTestbedModule posts the commands a control lists in
// WeatherTestbedCardModel (all sim-hosted commands, including cow.gamespeed.*). Tests use a fake; the real sink routes
// through the sim-hosted command registry. SimPU only.
#include <Testbeds/WeatherTestbed/WeatherTestbedCardModel.h>

#include <string>

namespace CoW {

class IWeatherTestbedCommandSink
{
public:
    virtual ~IWeatherTestbedCommandSink() = default;

    // Posts one command. False = it was not accepted; `*outError` (when given) says why.
    virtual bool Post(const WeatherTestbedCardCommand& command, std::string* outError) = 0;
};

} // namespace CoW
