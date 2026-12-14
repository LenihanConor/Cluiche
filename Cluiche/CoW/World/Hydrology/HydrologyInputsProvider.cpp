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

// Element-wise: the struct's DynamicArray members are copied by value, never aliased.
static void CopyInputs(const Draoi::HexWorld::Weather::HydrologyInputs& from, Draoi::HexWorld::Weather::HydrologyInputs& to)
{
    const uint32_t n = from.surfaceWetness.Size();
    to.Resize(n);
    for (uint32_t i = 0; i < n; ++i)
    {
        to.surfaceWetness[i] = from.surfaceWetness[i];
        to.openWater[i] = from.openWater[i];
        to.glacierEligible[i] = from.glacierEligible[i];
    }
    to.glacierCheckWeek = from.glacierCheckWeek;
    to.glacierSnowFloor = from.glacierSnowFloor;
    to.present = from.present;
}

bool HydrologyInputsProvider::GetInputs(Draoi::HexWorld::Weather::HydrologyInputs& out)
{
    const Draoi::HexWorld::Hydrology::HydrologySimulation* sim = mStage.CommittedSim();
    if (sim == nullptr) { return false; }

    // HydrologySnapshot::SoilMoisture reads sim.Inundated() and sim.EffectiveSoilCapacity(), which Capture/Run rebuild from the
    // WORKING biome and live parameters. So between Capture and Commit a fresh fill would leak the working set (AC 43). While a
    // step is in flight serve the copy taken at the last quiescent call (the committed week); refill whenever none is in flight.
    if (!sim->IsStepInFlight() || mCachedSim != sim || !mCache.present)
    {
        Draoi::HexWorld::Hydrology::HydrologyParameters params;
        mStage.ParametersForWeather(params);
        if (!FillWeatherInputs(*sim, params, mCache)) { return false; }
        mCachedSim = sim;
    }
    CopyInputs(mCache, out);
    return true;
}

} // namespace Hydrology
} // namespace CoW
