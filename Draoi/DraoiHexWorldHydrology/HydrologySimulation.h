// A5 hydrology simulation: owns a copy of the terrain plus the committed per-cell and per-basin state.
// Feature 1 task 6: class shell and structural validation in Initialise.
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-data.md
#pragma once

#include <DiaCore/Strings/String256.h>
#include <DraoiHexWorld/BiomeRegistry.h>
#include <DraoiHexWorldHydrology/HydrologyParameters.h>
#include <DraoiHexWorldHydrology/BasinCurve.h>
#include <DraoiHexWorldHydrology/HydrologyTypes.h>

#include <vector>

namespace Draoi::HexWorld::Hydrology {

class HydrologySimulation
{
public:
    // Validates the terrain structurally, then copies it and sizes the committed state. All-or-nothing: on failure
    // returns false with `err` naming the first problem and the simulation is exactly as it was before the call.
    bool Initialise(const HydrologyTerrain& terrain, const HydrologyParameters& params,
                    const Draoi::HexWorld::BiomeRegistry& biomes, Dia::Core::Containers::String256& err);

    const HydrologyFields&  Fields() const        { return mFields; }
    const BasinState&       Basins() const        { return mBasins; }
    const HydrologyTerrain& Terrain() const       { return mTerrain; }
    bool                    IsInitialised() const { return mInitialised; }

    // Working basins (indices into Terrain().basins); BasinState arrays and curves are indexed by position in this list.
    const Dia::Core::Containers::DynamicArray<uint32_t>& WorkingBasins() const { return mWorkingBasins; }
    uint32_t DroppedBasinCount() const { return mDroppedBasinCount; }
    // Per cell: soilCapacity[biome] * soilDepthMult, computed once at Initialise.
    const Dia::Core::Containers::DynamicArray<float>& EffectiveSoilCapacity() const { return mEffectiveSoilCapacity; }

    // Effective per-cell flow directions (0..5 = hex direction, 6 = sink): World Generation's, except inside real
    // basins where they descend the bed toward the basin's pit. Terrain().flowDirection stays the original.
    const Dia::Core::Containers::DynamicArray<uint8_t>& FlowDirection() const { return mFlowDirection; }

private:
    // Builds the effective flow directions (see FlowDirection()).
    void BuildFlowDirections(const HydrologyTerrain& terrain, const Dia::Core::Containers::DynamicArray<uint32_t>& working,
                             const Dia::Core::Containers::DynamicArray<uint32_t>& basinOfCell,
                             Dia::Core::Containers::DynamicArray<uint8_t>& out) const;
    // Chooses the working basin set and builds mWorkingBasins, mCurves, mBasinOfCell (tiny non-lake depressions are dropped).
    void BuildWorkingBasins(const HydrologyTerrain& terrain, const HydrologyParameters& params,
                            Dia::Core::Containers::DynamicArray<uint32_t>& working, std::vector<BasinCurve>& curves,
                            Dia::Core::Containers::DynamicArray<uint32_t>& basinOfCell, uint32_t& dropped) const;
    // Routing tables (Feature 2 fills this).
    void BuildRoutingTables();

    HydrologyTerrain mTerrain;
    HydrologyFields  mFields;
    BasinState       mBasins;
    Dia::Core::Containers::DynamicArray<uint32_t> mWorkingBasins;
    std::vector<BasinCurve>                       mCurves;
    Dia::Core::Containers::DynamicArray<uint32_t> mBasinOfCell;
    Dia::Core::Containers::DynamicArray<float>    mEffectiveSoilCapacity;
    Dia::Core::Containers::DynamicArray<uint8_t>  mFlowDirection;
    uint32_t         mDroppedBasinCount = 0;
    bool             mInitialised = false;
};

} // namespace Draoi::HexWorld::Hydrology
