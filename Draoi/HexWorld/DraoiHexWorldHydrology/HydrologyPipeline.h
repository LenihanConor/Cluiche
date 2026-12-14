// A5 hydrology weekly pipeline: the pass sequence run by HydrologySimulation::Step.
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/water-pipeline.md
#pragma once

#include <DraoiHexWorldHydrology/BasinCurve.h>
#include <DraoiHexWorldHydrology/HydrologyParameters.h>
#include <DraoiHexWorldHydrology/HydrologyRouting.h>
#include <DraoiHexWorldHydrology/HydrologyTypes.h>
#include <DraoiHexWorldHydrology/WaterInput.h>
#include <DiaParallelExecutor/IParallelExecutor.h>

namespace Draoi::HexWorld::Hydrology {

// Everything a pass reads or writes. `fields` / `basins` are the working set (Step swaps it in afterwards).
struct StepContext
{
    const HydrologyTerrain*  terrain = nullptr;
    BiomeIndex               oceanBiome = kNoBiome;
    BiomeIndex               lakeBiome = kNoBiome;     // registry Lake role (P7 exposedWeeks)
    const HydrologyParameters* params = nullptr;      // effective parameters
    // Per cell soilCapacity[biome] * soilDepthMult (owned by the simulation); biomes outside [0, biomeCount) read as the fallback.
    const Dia::Core::Containers::DynamicArray<float>* soilCapacity = nullptr;
    uint32_t                 biomeCount = 0;
    BiomeIndex               fallbackBiome = kNoBiome;
    const WaterInput*        input = nullptr;
    Dia::ParallelExecutor::IParallelExecutor* executor = nullptr;
    HydrologyFields*         fields = nullptr;
    BasinState*              basins = nullptr;
    WaterTotals*             totals = nullptr;
    double                   storagePrev = 0.0;
    // Routing tables owned by the simulation (read-only here) and the cascade scratch.
    const Dia::Core::Containers::DynamicArray<uint32_t>* downstream = nullptr;
    const Dia::Core::Containers::DynamicArray<float>*    releaseRate = nullptr;
    const Dia::Core::Containers::DynamicArray<uint8_t>*  inundated = nullptr;
    // Basin tables owned by the simulation: per cell its working basin (kNoBasin for none), per working basin its stored pit
    // cell, curve and inundated-cell count, and the working list (indices into terrain->basins).
    const Dia::Core::Containers::DynamicArray<uint32_t>* basinOfCell = nullptr;
    const Dia::Core::Containers::DynamicArray<uint32_t>* basinPit = nullptr;
    const Dia::Core::Containers::DynamicArray<uint32_t>* working = nullptr;
    const Dia::Core::Containers::DynamicArray<uint32_t>* inundatedCount = nullptr;
    const BasinCurve*        curves = nullptr;
    const RoutingTrees*      trees = nullptr;
    CascadeScratch*          cascade = nullptr;
};

// Runs P0..P11 in the fixed order (see HydrologyPipeline.cpp).
void RunPasses(StepContext& ctx);

// P6 cascade (HydrologyRouting.cpp): cell nodes and basin nodes. P7 (task 15) owns the inundation and exposure counters.
void RunCascade(StepContext& ctx);

// Sums the stores of the land cells (Ocean cells are terminals and hold nothing) plus every basin volume into the
// soilStore..glacierStore / basinStore members and `storage` of `totals`. Cell order, double accumulation.
void SumStores(const HydrologyTerrain& terrain, BiomeIndex oceanBiome, const HydrologyFields& fields,
               const BasinState& basins, WaterTotals& totals);

} // Draoi::HexWorld::Hydrology
