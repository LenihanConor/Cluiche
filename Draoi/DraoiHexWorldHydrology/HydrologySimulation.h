// A5 hydrology simulation: owns a copy of the terrain plus the committed per-cell and per-basin state.
// Feature 1 task 6: class shell and structural validation in Initialise.
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-data.md
#pragma once

#include <DiaCore/Strings/String256.h>
#include <DraoiHexWorld/BiomeRegistry.h>
#include <DraoiHexWorldHydrology/HydrologyParameters.h>
#include <DraoiHexWorldHydrology/HydrologyTypes.h>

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

private:
    HydrologyTerrain mTerrain;
    HydrologyFields  mFields;
    BasinState       mBasins;
    bool             mInitialised = false;
};

} // namespace Draoi::HexWorld::Hydrology
