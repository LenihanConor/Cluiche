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
    // Cascade work ranges, fixed at build time: chunk g owns trees chunkFirst[g] .. chunkFirst[g + 1], balanced by prefix
    // sums over tree node counts (whole trees only). The executor sees chunk indices, so results never depend on its split.
    Dia::Core::Containers::DynamicArray<uint32_t> chunkFirst;    // ChunkCount() + 1 entries

    uint32_t ChunkCount() const { return chunkFirst.Size() ? chunkFirst.Size() - 1 : 0; }
    uint32_t TreeCount() const { return treeFirst.Size() ? treeFirst.Size() - 1 : 0; }
};

// Target number of cascade chunks (fewer when there are fewer trees).
static constexpr uint32_t kCascadeChunks = 64;

// Per-Step cascade scratch, sized at Initialise (BuildRoutingTables); Step never allocates.
struct CascadeScratch
{
    Dia::Core::Containers::DynamicArray<double> inflow;       // per node (cells then working basins)
    Dia::Core::Containers::DynamicArray<double> chunkSeaOut;  // per chunk
    Dia::Core::Containers::DynamicArray<double> chunkEvapOut; // per chunk: basin open-water evaporation
    Dia::Core::Containers::DynamicArray<double> chunkMakeup;  // per chunk: lake-only fixedLakeMakeup
    // Per working basin: rain / extra water that landed on its inundated cells this week (P0, task 10, fills it before the
    // cascade; the basin node consumes it and resets it to zero).
    Dia::Core::Containers::DynamicArray<double> basinDirect;
    // Local passes (P0, P2): per-cell staging of water that landed on an inundated cell (gathered per basin in basin cell
    // order, no atomics), and four per-chunk partial sums (in, drawOut, drawUnmet, etOut) over fixed kLocalChunkCells chunks.
    Dia::Core::Containers::DynamicArray<double> cellDirect;   // per cell
    Dia::Core::Containers::DynamicArray<double> chunkAcc;     // kChunkAccStride per local chunk (4 used by the local passes, 6 by P11)
    // P8 recharge: every non-Ocean river cell in ascending cell-id order, built once at Initialise (BuildRoutingTables). The
    // serial recharge loop walks it and skips the rivers not in flood this week, so Step never allocates.
    Dia::Core::Containers::DynamicArray<uint32_t> riverCells;
};

// Local passes run over fixed chunks of cells so per-chunk partial sums, combined in chunk order, are identical at any
// executor split.
static constexpr uint32_t kLocalChunkCells = 256;
static constexpr uint32_t kChunkAccStride = 8;   // doubles per local chunk in CascadeScratch::chunkAcc

// Builds `out` (replacing it). `basinPit[w]` is working basin w's pit cell; `topoOrder` is the topological order of all
// nodes. Allocates (called once at Initialise).
void BuildRoutingTrees(const HydrologyTerrain& terrain, const Dia::Core::Containers::DynamicArray<uint32_t>& working,
                       const Dia::Core::Containers::DynamicArray<uint32_t>& basinOfCell,
                       const Dia::Core::Containers::DynamicArray<uint32_t>& downstream,
                       const Dia::Core::Containers::DynamicArray<uint32_t>& basinPit,
                       const Dia::Core::Containers::DynamicArray<uint32_t>& topoOrder, RoutingTrees& out);

} // Draoi::HexWorld::Hydrology
