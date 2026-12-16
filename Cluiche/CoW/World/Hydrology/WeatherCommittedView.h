// IWeatherWorkingView over a const WeatherSimulation's COMMITTED fields (the coupled spin-up: Weather's job hands the host
// the sim after each week). Unlike HydrologyModule::WeatherViewAdapter it reads nothing from the live module, so it is safe
// on the spin-up job thread. No ground-water influence in a spin-up. Spec: hydrology coupled spin-up.
#pragma once

#include <DraoiHexWorldWeather/WeatherSimulation.h>
#include <World/Hydrology/HydrologyInputResolver.h>

namespace CoW {
namespace Hydrology {

class WeatherCommittedView : public IWeatherWorkingView
{
public:
    explicit WeatherCommittedView(const Draoi::HexWorld::Weather::WeatherSimulation& weather) : mWeather(weather) {}

    bool GetWorkingOutput(WeatherWorkingPointers& out) const override
    {
        const Draoi::HexWorld::Weather::WeatherFields& fields = mWeather.Fields();
        const Draoi::HexWorld::Weather::WeatherHandoff& handoff = mWeather.GetHandoff();
        const uint32_t count = fields.CellCount();
        if (count == 0) { return false; }
        out.waterToGround = fields.waterToGround.Size() == count ? &fields.waterToGround[0] : nullptr;
        out.temperature = fields.temperature.Size() == count ? &fields.temperature[0] : nullptr;
        out.snowPack = fields.snowPack.Size() == count ? &fields.snowPack[0] : nullptr;
        out.glacierInput = handoff.glacierInput.Size() == count ? &handoff.glacierInput[0] : nullptr;
        out.cellCount = count;
        return true;
    }

    bool FillGroundWaterInfluence(Dia::Core::Containers::DynamicArray<float>&) const override { return false; }

private:
    const Draoi::HexWorld::Weather::WeatherSimulation& mWeather;
};

} // namespace Hydrology
} // namespace CoW
