// Hydrology field contribution: registers the committed hydrology state as hydro.<field> in a WorldCellFields.
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-data.md (Task 14); pattern: DraoiHexWorld/BiomeFieldContribution.h.
// Slot "hydro"; float fields surface_water, soil_moisture, ground_water, river_flow, open_water, ice, glacier, passability
// (Passability enum as float), basin_kind (BasinKind: none 0, lake 1, dry 2), and flooded (bool reader plus 1/0 float).
// Lifetime: the caller keeps the HydrologySimulation and the source alive at fixed addresses until WorldCellFields::Clear
// (readers point into the source), and re-registers after each Clear. A null or uninitialised simulation reads 0/false.
#pragma once

#include <DraoiHexWorld/WorldCellFields.h>

namespace Draoi::HexWorld::Hydrology {

class HydrologySimulation;

class HydrologyFieldSource
{
public:
    HydrologyFieldSource() = default;
    explicit HydrologyFieldSource(const HydrologySimulation* sim) : mSim(sim) {}
    HydrologyFieldSource(const HydrologyFieldSource&) = delete;
    HydrologyFieldSource& operator=(const HydrologyFieldSource&) = delete;

    void SetSimulation(const HydrologySimulation* sim) { mSim = sim; }
    const HydrologySimulation* Simulation() const { return mSim; }

private:
    const HydrologySimulation* mSim = nullptr;
};

// Registers every hydro.* field. Re-register after Clear to refresh.
void RegisterHydrologyFields(WorldCellFields& fields, HydrologyFieldSource& source);

} // namespace Draoi::HexWorld::Hydrology
