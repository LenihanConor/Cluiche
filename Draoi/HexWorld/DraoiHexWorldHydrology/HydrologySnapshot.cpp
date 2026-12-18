#include "HydrologySnapshot.h"

#include <algorithm>

namespace Draoi::HexWorld::Hydrology {

HydrologySnapshot::HydrologySnapshot(const HydrologySimulation& sim, const HydrologyParameters& params)
{
    if (!sim.IsInitialised()) return;
    mSim = &sim;
    mWeek = sim.CommittedWeek();
    mIceCrossingMin = params.freezeIceCrossingMin;
    mLowFlowFraction = params.riverLowFlowFraction;
    mBankfullFactor = params.floodBankfullFactor;
    mMinFlow = params.floodMinFlow;
    mSurfaceScale = params.wetnessSurfaceScale;
    mSoilWeight = params.wetnessSoilWeight;
}

float HydrologySnapshot::SoilMoisture(uint32_t cell) const
{
    if (mSim->Inundated()[cell] != 0) return 1.0f;
    const float capacity = mSim->EffectiveSoilCapacity()[cell];
    if (!(capacity > 0.0f)) return 0.0f;
    return std::clamp(mSim->Fields().soilMoisture[cell] / capacity, 0.0f, 1.0f);
}

RiverState HydrologySnapshot::RiverState(uint32_t cell) const
{
    if (mSim->Terrain().isRiver[cell] == 0) return Hydrology::RiverState::Normal;
    if (mSim->Fields().ice[cell] >= mIceCrossingMin) return Hydrology::RiverState::Frozen;
    const float mean = mSim->Fields().meanFlow[cell];
    const float flow = mSim->Fields().riverFlow[cell];
    if (flow < mLowFlowFraction * mean) return Hydrology::RiverState::Dry;
    if (flow < 0.7f * mean) return Hydrology::RiverState::Low;
    if (flow <= mBankfullFactor * std::max(mean, mMinFlow)) return Hydrology::RiverState::Normal;
    return Hydrology::RiverState::Flood;
}

float HydrologySnapshot::SurfaceWetness(uint32_t cell) const
{
    const float v = mSim->Fields().surfaceWater[cell] / mSurfaceScale + mSoilWeight * SoilMoisture(cell);
    return std::clamp(v, 0.0f, 1.0f);
}

} // namespace Draoi::HexWorld::Hydrology
