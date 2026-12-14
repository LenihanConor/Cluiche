// A5 hydrology routing: per-cell release rate and the routing trees (connected components of the routing graph).
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/water-pipeline.md (Routing)
#pragma once

#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DraoiHexWorldHydrology/HydrologyParameters.h>
#include <DraoiHexWorldHydrology/HydrologyTypes.h>

#include <cstdint>

namespace Draoi::HexWorld::Hydrology {

// Per-cell release rate: a river cell releases clamp(release_min + release_slope * drop, release_floor, release_ceil),
// any other cell routing.hillslope_release. `drop` is the elevation drop to the downstream cell (negative treated as 0;
// pass 0 at a terminal).
float ReleaseRate(const HydrologyParameters& params, bool isRiver, float drop);

// Routing trees: the weakly connected components of the node graph (nodes 0..N-1 cells, N + w the working basins; edges
// as HydrologySimulation::TopologicalOrder()). Stored as CSR: tree t holds treeNodes[treeFirst[t] .. treeFirst[t + 1]),
// in topological order. Tree ids ascend with each tree's lowest node index.
struct RoutingTrees
{
    Dia::Core::Containers::DynamicArray<uint32_t> treeFirst;    // TreeCount() + 1 entries
    Dia::Core::Containers::DynamicArray<uint32_t> treeNodes;    // every node exactly once
    Dia::Core::Containers::DynamicArray<uint32_t> treeOfNode;   // per node: its tree id
    uint32_t largestTreeNodes = 0;

    uint32_t TreeCount() const { return treeFirst.Size() ? treeFirst.Size() - 1 : 0; }
};

// Builds `out` (replacing it). `basinPit[w]` is working basin w's pit cell; `topoOrder` is the topological order of all
// nodes. Allocates (called once at Initialise).
void BuildRoutingTrees(const HydrologyTerrain& terrain, const Dia::Core::Containers::DynamicArray<uint32_t>& working,
                       const Dia::Core::Containers::DynamicArray<uint32_t>& basinOfCell,
                       const Dia::Core::Containers::DynamicArray<uint32_t>& downstream,
                       const Dia::Core::Containers::DynamicArray<uint32_t>& basinPit,
                       const Dia::Core::Containers::DynamicArray<uint32_t>& topoOrder, RoutingTrees& out);

} // Draoi::HexWorld::Hydrology
