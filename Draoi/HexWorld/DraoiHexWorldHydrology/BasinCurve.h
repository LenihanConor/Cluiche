// A5 hydrology basin volume/level curve: piecewise linear volume as a function of water level, built once per basin
// from the footprint's bed elevations. Pure; no allocation after Build. Shared by Initialise, Feature 2 and load.
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-data.md
#pragma once

#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DraoiHexWorldHydrology/HydrologyTypes.h>

#include <cstdint>

namespace Draoi::HexWorld::Hydrology {

class BasinCurve
{
public:
    // V(level) = sum over footprint cells with bed < level of (level - bed) * depthScale, up to spillHeight.
    // Allocates (the only call that does).
    void Build(const HydrologyTerrain& terrain, const BasinRecord& basin, float depthScale);

    float Capacity() const;                         // V(spillHeight)
    float LevelForVolume(float volume) const;       // clamped to [lowest bed, spillHeight]
    float VolumeForLevel(float level) const;        // clamped to [0, Capacity()]
    float LowestBed() const;
    float SpillHeight() const;

private:
    // Knots: level[i] is the i-th smallest bed (clamped to spillHeight); the last knot is spillHeight.
    Dia::Core::Containers::DynamicArray<float> mLevel;
    Dia::Core::Containers::DynamicArray<float> mVolume;
    float mDepthScale = 0.0f;
};

} // namespace Draoi::HexWorld::Hydrology
