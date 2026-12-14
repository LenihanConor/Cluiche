// A5 -> A4 seam, hydrology side (Hydrology F3 Task 15, spec AC 4, 41-43). Weather's Capture calls GetInputs on SimPU and gets
// copies of the COMMITTED week (never the working set) plus the latched glacier parameters.
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-module.md (Weather coupling back)
#pragma once

#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <DraoiHexWorldWeather/WeatherTypes.h>
#include <World/Weather/HydrologyInputsProvider.h>

namespace CoW {
namespace Hydrology {

class HydrologyStage;

// Copies surfaceWetness (HydrologySnapshot::SurfaceWetness), openWater and glacierEligible from the sim's committed fields,
// and glacierCheckWeek / glacierSnowFloor from `params`; sets out.present. Returns false and leaves `out` untouched when the
// sim is not initialised. SimPU only.
bool FillWeatherInputs(const Draoi::HexWorld::Hydrology::HydrologySimulation& committed,
                       const Draoi::HexWorld::Hydrology::HydrologyParameters& params,
                       Draoi::HexWorld::Weather::HydrologyInputs& out);

// IHydrologyInputsProvider over a HydrologyStage. The stage must outlive the provider. Hand it to Weather's SetHydrologyProvider.
class HydrologyInputsProvider : public Weather::IHydrologyInputsProvider
{
public:
    explicit HydrologyInputsProvider(const HydrologyStage& stage) : mStage(stage) {}
    // false (out untouched) before the first world is ready. SimPU, inside Weather's Capture.
    bool GetInputs(Draoi::HexWorld::Weather::HydrologyInputs& out) override;

private:
    const HydrologyStage& mStage;
    Draoi::HexWorld::Weather::HydrologyInputs mCache;                       // the committed week as of the last quiescent call
    const Draoi::HexWorld::Hydrology::HydrologySimulation* mCachedSim = nullptr;
};

} // namespace Hydrology
} // namespace CoW
