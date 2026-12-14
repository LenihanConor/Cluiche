#include "HydrologyRunner.h"

namespace Draoi::HexWorld::Hydrology {

bool HydrologyRunner::StepWeek(uint32_t weekIndex, const HydrologyParameters& params, const WaterInput& input,
                               Dia::ParallelExecutor::IParallelExecutor& executor)
{
    if (!mSim->IsInitialised())
        return false;
    WaterInput in = input;
    in.week = static_cast<uint8_t>(weekIndex % 52);
    mSim->Step(params, in, executor);
    mSim->SetCommittedWeek(weekIndex);
    return true;
}

bool HydrologyRunner::RunFixed(const FixedWaterInput& driver, uint32_t weeks, const HydrologyParameters& params,
                               Dia::ParallelExecutor::IParallelExecutor& executor, CancelFn cancelled, void* cancelContext)
{
    for (uint32_t w = 0; w < weeks; ++w)
    {
        if (cancelled && cancelled(cancelContext, w))
            return false;
        if (!StepWeek(w, params, driver.ForWeek(w), executor))
            return false;
    }
    return true;
}

} // namespace Draoi::HexWorld::Hydrology
