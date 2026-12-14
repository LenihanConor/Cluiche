// Test seam for HydrologySimulation: documented const_cast wrappers over the committed state, and a friend accessor for
// private rebuilds. Test-only; production code never includes this header.
#pragma once

#include <DraoiHexWorldHydrology/HydrologySimulation.h>

namespace Draoi::HexWorld::Hydrology::Testing {

// Non-const view of the committed per-cell fields. Legal: the simulation owns a non-const HydrologyFields and Fields()
// only hides that behind a const reference. Edits are visible through sim.Fields().
inline HydrologyFields& MutableFields(HydrologySimulation& sim)
{
    return const_cast<HydrologyFields&>(sim.Fields());
}

// Non-const view of the committed per-basin state (volume, iceFraction, level), indexed by working-basin position.
inline BasinState& MutableBasins(HydrologySimulation& sim)
{
    return const_cast<BasinState&>(sim.Basins());
}

// Friend of HydrologySimulation: reaches private rebuilds so tests can run them after editing MutableBasins.
struct SimulationAccess
{
    // Rebuilds the per-cell inundated bytes from the committed basin levels (what Step does at its start).
    static void BuildInundated(HydrologySimulation& sim) { sim.BuildInundated(); }
    // The effective parameter set the tables were last built from, and the flood alpha / release-rate tables.
    static const HydrologyParameters& TablesParams(const HydrologySimulation& sim) { return sim.mTablesParams; }
    static float FloodAlpha(const HydrologySimulation& sim) { return sim.mFloodAlpha; }
    static const Dia::Core::Containers::DynamicArray<float>& ReleaseRate(const HydrologySimulation& sim) { return sim.mReleaseRate; }
    // Initialise-time parameter copy (source of the init-only members in Step).
    static const HydrologyParameters& InitParams(const HydrologySimulation& sim) { return sim.mParams; }
    // Read-only views of the Step working set and scratch (allocation-stability tests, water-pipeline task 23).
    static const HydrologyFields& WorkFields(const HydrologySimulation& sim) { return sim.mWorkFields; }
    static const BasinState& WorkBasins(const HydrologySimulation& sim) { return sim.mWorkBasins; }
    static const CascadeScratch& Cascade(const HydrologySimulation& sim) { return sim.mCascade; }
    static const RoutingTrees& Trees(const HydrologySimulation& sim) { return sim.mTrees; }
};

} // Draoi::HexWorld::Hydrology::Testing
