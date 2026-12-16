// A5 hydrology presets: apply a loaded preset's start state to a HydrologySimulation.
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-presets-and-regression.md ("ApplyHydrologyPreset")
//
// Task 11 shell: in-flight guard + validate-first (no mutation on failure). Reset and fills are Tasks 12/13.
#pragma once

#include <DiaCore/Strings/String128.h>
#include <DiaCore/Strings/String256.h>
#include <DraoiHexWorld/CellSelector.h>
#include <DraoiHexWorldHydrology/HydrologyPreset.h>

#include <cstdint>

namespace Draoi::HexWorld::Hydrology {

class HydrologySimulation;
struct HydrologyTerrain;
struct HydrologyParameters;

// First failure of an apply. key: the offending selector / path; reason: why.
struct HydrologyPresetError
{
    Dia::Core::Containers::String128 key;
    Dia::Core::Containers::String256 reason;
};

struct HydrologyPresetResult
{
    bool                 ok = false;
    uint8_t              startWeek = 0;   // the preset's start week (0-51), valid when ok
    HydrologyPresetError error;
};

// `resolved` is the preset's selector set, already Resolve'd against the world. Validates every selector used by a fill,
// basin fill, phase `where` or melt resolves to >= 1 cell; on any failure the simulation is untouched.
// A step in flight is refused with an error in BOTH Debug and Release (the spec's Debug assertion is not used, so the
// guard is testable); nothing is mutated.
HydrologyPresetResult ApplyHydrologyPreset(HydrologySimulation& sim, const HydrologyPreset& preset,
                                           const CellSelectorSet& resolved, const HydrologyTerrain& terrain,
                                           const HydrologyParameters& params);

} // namespace Draoi::HexWorld::Hydrology
