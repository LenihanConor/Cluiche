#pragma once

#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DraoiHexWorldHydrology/WaterInput.h>

#include <stdint.h>

namespace CoW {
namespace Hydrology {

// Weather's working copy for the captured step (valid Capture to Commit). Null glacierInput = zero.
struct WeatherWorkingPointers
{
    const float* waterToGround = nullptr;
    const float* temperature   = nullptr;
    const float* snowPack      = nullptr;
    const float* glacierInput  = nullptr;
    uint32_t     cellCount     = 0;
};

// Adapter-private seam. The real implementation wraps WeatherSimulation::GetWorkingFields() / GetHandoff() and
// forwards FillGroundWaterInfluence to Draoi::HexWorld::Weather::FillGroundWaterInfluence(handoff, factor, anyActive, out).
class IWeatherWorkingView
{
public:
    virtual ~IWeatherWorkingView() = default;
    // False = the working copy is not available for this step.
    virtual bool GetWorkingOutput(WeatherWorkingPointers& out) const = 0;
    // True = influence is active and `out` holds the signed per-cell array; false = none (out untouched).
    virtual bool FillGroundWaterInfluence(Dia::Core::Containers::DynamicArray<float>& out) const = 0;
};

enum class ResolveResult : uint8_t { Ok, InvalidView, NoInput };

// Result of one Resolve. Owns the influence storage `input.groundWaterInfluence` may point into, so keep it in place.
struct ResolvedWaterInput
{
    ResolvedWaterInput() = default;
    ResolvedWaterInput(const ResolvedWaterInput&) = delete;
    ResolvedWaterInput& operator=(const ResolvedWaterInput&) = delete;

    Draoi::HexWorld::Hydrology::WaterInput input;
    bool usedViewOverDriver = false;   // both a view and a driver were configured; the view won (stage logs one Info)
    Dia::Core::Containers::DynamicArray<float> influenceStorage;
};

class HydrologyInputResolver
{
public:
    // weekOfYear: 0..51, supplied by the caller. A set view wins over a driver. The driver's WaterInput points into the
    // driver and is valid until its next ForWeek / Set call.
    static ResolveResult Resolve(uint32_t weekOfYear, uint32_t expectedCellCount, const IWeatherWorkingView* view,
                                 const Draoi::HexWorld::Hydrology::FixedWaterInput* driver, ResolvedWaterInput& out);
};

} // namespace Hydrology
} // namespace CoW
