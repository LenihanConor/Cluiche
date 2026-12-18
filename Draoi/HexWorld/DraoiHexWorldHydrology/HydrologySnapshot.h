// A5 hydrology snapshot: a const view over a HydrologySimulation's committed state plus the derived reader accessors
// (SoilMoisture, RiverState, SurfaceWetness). Valid until the next Commit; empty (GetCellCount() == 0) until the
// simulation is initialised. Copies only the few parameter scalars it needs, so the params argument need not outlive it.
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-module.md (Snapshot)
#pragma once

#include <DraoiHexWorldHydrology/HydrologySimulation.h>

#include <cstdint>

namespace Draoi::HexWorld::Hydrology {

class HydrologySnapshot
{
public:
    HydrologySnapshot() = default;
    // Empty when `sim` is not initialised. `sim` must outlive the snapshot.
    HydrologySnapshot(const HydrologySimulation& sim, const HydrologyParameters& params);

    uint64_t GetWeek() const       { return mWeek; }
    uint32_t GetCellCount() const  { return mSim ? mSim->Fields().CellCount() : 0u; }
    uint32_t GetBasinCount() const { return mSim ? mSim->WorkingBasins().Size() : 0u; }

    // soilMoisture / (soil_capacity[biome] * depth multiplier) in [0,1]; 0 when the capacity is 0; 1 when inundated.
    float SoilMoisture(uint32_t cell) const;
    float SoilStore(uint32_t cell) const { return mSim->Fields().soilMoisture[cell]; }
    float RiverFlow(uint32_t cell) const { return mSim->Fields().riverFlow[cell]; }
    float MeanFlow(uint32_t cell) const  { return mSim->Fields().meanFlow[cell]; }
    Hydrology::RiverState RiverState(uint32_t cell) const;

    bool  Flooded(uint32_t cell) const { return mSim->Fields().flooded[cell] != 0; }
    float Ice(uint32_t cell) const     { return mSim->Fields().ice[cell]; }
    float Glacier(uint32_t cell) const { return mSim->Fields().glacier[cell]; }
    float BasinIceFraction(uint32_t basin) const { return mSim->Basins().iceFraction[basin]; }

    uint32_t LowFlowWeeks(uint32_t cell) const     { return mSim->Fields().lowFlowWeeks[cell]; }
    uint32_t GlacierWeeks(uint32_t cell) const     { return mSim->Fields().glacierWeeks[cell]; }
    uint32_t GlacierFreeWeeks(uint32_t cell) const { return mSim->Fields().glacierFreeWeeks[cell]; }
    uint32_t InundatedWeeks(uint32_t cell) const   { return mSim->Fields().inundatedWeeks[cell]; }
    uint32_t ExposedWeeks(uint32_t cell) const     { return mSim->Fields().exposedWeeks[cell]; }

    Passability PassabilityAt(uint32_t cell) const { return static_cast<Passability>(mSim->Fields().passability[cell]); }

    // clamp01(surfaceWater / wetness.surface_scale + wetness.soil_weight * SoilMoisture(cell)).
    float SurfaceWetness(uint32_t cell) const;
    float OpenWater(uint32_t cell) const { return mSim->Fields().openWater[cell]; }
    bool  GlacierEligible(uint32_t cell) const { return mSim->Fields().glacierEligible[cell] != 0; }

    float Level(uint32_t basin) const  { return mSim->Basins().level[basin]; }
    float Volume(uint32_t basin) const { return mSim->Basins().volume[basin]; }

private:
    const HydrologySimulation* mSim = nullptr;
    uint64_t mWeek = 0;
    float mIceCrossingMin = 0.0f, mLowFlowFraction = 0.0f, mBankfullFactor = 0.0f, mMinFlow = 0.0f,
          mSurfaceScale = 0.0f, mSoilWeight = 0.0f;
};

} // namespace Draoi::HexWorld::Hydrology
