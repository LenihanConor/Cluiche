#include "HydrologyInputsProvider.h"

#include <DraoiHexWorldHydrology/HydrologySnapshot.h>
#include <World/Hydrology/HydrologyStage.h>

namespace CoW {
namespace Hydrology {

bool FillWeatherInputs(const Draoi::HexWorld::Hydrology::HydrologySimulation& committed,
                       const Draoi::HexWorld::Hydrology::HydrologyParameters& params,
                       Draoi::HexWorld::Weather::HydrologyInputs& out)
{
    if (!committed.IsInitialised()) { return false; }
    const Draoi::HexWorld::Hydrology::HydrologySnapshot snap(committed, params);
    const uint32_t n = snap.GetCellCount();
    if (n == 0) { return false; }

    out.Resize(n);
    for (uint32_t i = 0; i < n; ++i)
    {
        out.surfaceWetness[i] = snap.SurfaceWetness(i);
        out.openWater[i] = snap.OpenWater(i);
        out.glacierEligible[i] = snap.GlacierEligible(i) ? 1 : 0;
    }
    out.glacierCheckWeek = static_cast<uint32_t>(params.glacierCheckWeek);
    out.glacierSnowFloor = params.glacierSnowFloor;
    out.present = true;
    return true;
}

bool HydrologyInputsProvider::GetInputs(Draoi::HexWorld::Weather::HydrologyInputs& out)
{
    const Draoi::HexWorld::Hydrology::HydrologySimulation* sim = mStage.CommittedSim();
    if (sim == nullptr) { return false; }

    // The sim's Inundated() / EffectiveSoilCapacity() are the committed week's values even between Capture and Commit (AC 43),
    // so a fresh fill is always the committed week.
    Draoi::HexWorld::Hydrology::HydrologyParameters params;
    mStage.ParametersForWeather(params);
    return FillWeatherInputs(*sim, params, out);
}

} // namespace Hydrology
} // namespace CoW
