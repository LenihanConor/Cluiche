#include "HydrologyInputResolver.h"

namespace CoW {
namespace Hydrology {

ResolveResult HydrologyInputResolver::Resolve(uint32_t weekOfYear, uint32_t expectedCellCount, const IWeatherWorkingView* view,
                                              const Draoi::HexWorld::Hydrology::FixedWaterInput* driver, ResolvedWaterInput& out)
{
    out.input = Draoi::HexWorld::Hydrology::WaterInput();
    out.usedViewOverDriver = false;

    if (view)
    {
        WeatherWorkingPointers w;
        if (!view->GetWorkingOutput(w) || !w.waterToGround || !w.temperature || !w.snowPack || w.cellCount != expectedCellCount)
            return ResolveResult::InvalidView;

        out.usedViewOverDriver = (driver != nullptr);
        out.input.waterToGround = w.waterToGround;
        out.input.temperature   = w.temperature;
        out.input.snowPack      = w.snowPack;
        out.input.glacierInput  = w.glacierInput;
        out.input.week          = static_cast<uint8_t>(weekOfYear);
        if (view->FillGroundWaterInfluence(out.influenceStorage))
            out.input.groundWaterInfluence = out.influenceStorage.Size() ? &out.influenceStorage[0] : nullptr;
        return ResolveResult::Ok;
    }

    if (driver)
    {
        out.input = driver->ForWeek(weekOfYear);
        return ResolveResult::Ok;
    }
    return ResolveResult::NoInput;
}

} // namespace Hydrology
} // namespace CoW
