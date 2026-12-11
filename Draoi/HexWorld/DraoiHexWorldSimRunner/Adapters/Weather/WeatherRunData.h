// WeatherRunData: the read-only data the weather adapter hands to a run's trace (IWorldSimTrace::RunData(WeatherSimKind())).
// Weather checks read terrain, run parameters and setup info through it. Pointers stay valid as long as the trace.
#pragma once

#include <DraoiHexWorldSimRunner/Adapters/Weather/WeatherSetup.h>

#include <DraoiHexWorldWeather/WeatherParameters.h>
#include <DraoiHexWorldWeather/WeatherTypes.h>

namespace Draoi::HexWorld::SimRunner::Weather
{
    struct WeatherRunData
    {
        const ::Draoi::HexWorld::Weather::WeatherTerrain*    terrain = nullptr;   // the world's terrain (owned by the world view)
        const ::Draoi::HexWorld::Weather::WeatherParameters* params = nullptr;    // the run's parameters after setup overrides
        const WeatherSetupInfo*                              setup = nullptr;     // what the run's setup resolved to
    };
}
