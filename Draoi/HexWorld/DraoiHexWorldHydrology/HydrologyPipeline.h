// A5 hydrology weekly pipeline: the pass sequence run by HydrologySimulation::Step.
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/water-pipeline.md
#pragma once

#include <DraoiHexWorldHydrology/HydrologyParameters.h>
#include <DraoiHexWorldHydrology/HydrologyTypes.h>
#include <DraoiHexWorldHydrology/WaterInput.h>
#include <DiaParallelExecutor/IParallelExecutor.h>

namespace Draoi::HexWorld::Hydrology {

// Everything a pass reads or writes. `fields` / `basins` are the working set (Step swaps it in afterwards).
struct StepContext
{
    const HydrologyTerrain*  terrain = nullptr;
    BiomeIndex               oceanBiome = kNoBiome;
    const HydrologyParameters* params = nullptr;      // effective parameters
    const WaterInput*        input = nullptr;
    Dia::ParallelExecutor::IParallelExecutor* executor = nullptr;
    HydrologyFields*         fields = nullptr;
    BasinState*              basins = nullptr;
    WaterTotals*             totals = nullptr;
    double                   storagePrev = 0.0;
};

// Runs P0..P11 in the fixed order (see HydrologyPipeline.cpp).
void RunPasses(StepContext& ctx);

// Sums the stores of the land cells (Ocean cells are terminals and hold nothing) plus every basin volume into the
// soilStore..glacierStore / basinStore members and `storage` of `totals`. Cell order, double accumulation.
void SumStores(const HydrologyTerrain& terrain, BiomeIndex oceanBiome, const HydrologyFields& fields,
               const BasinState& basins, WaterTotals& totals);

} // Draoi::HexWorld::Hydrology
