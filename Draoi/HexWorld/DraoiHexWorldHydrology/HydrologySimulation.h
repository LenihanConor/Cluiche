// A5 hydrology simulation: owns a copy of the terrain plus the committed per-cell and per-basin state.
// Feature 1 task 6: class shell and structural validation in Initialise.
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-data.md
#pragma once

#include <DiaCore/Strings/String256.h>
#include <DraoiHexWorld/BiomeRegistry.h>
#include <DraoiHexWorldHydrology/HydrologyLatch.h>
#include <DraoiHexWorldHydrology/HydrologyParameters.h>
#include <DraoiHexWorldHydrology/HydrologyRouting.h>
#include <DraoiHexWorldHydrology/BasinCurve.h>
#include <DraoiHexWorldHydrology/HydrologyTypes.h>
#include <DraoiHexWorldHydrology/WaterInput.h>
#include <DiaParallelExecutor/IParallelExecutor.h>

#include <vector>

namespace Draoi::HexWorld::Hydrology {

namespace Testing { struct SimulationAccess; }

class HydrologySimulation
{
    friend struct Testing::SimulationAccess;   // Testing/HydrologyTestAccess.h: reaches private rebuilds and tables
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
    // Per cell: soilCapacity[biome] * soilDepthMult. Always the COMMITTED week's values: between Capture and Commit this is the
    // copy frozen at Capture, so a reader never sees the live parameters or biome edits a step is still applying.
    const Dia::Core::Containers::DynamicArray<float>& EffectiveSoilCapacity() const
    {
        return mStepInFlight ? mCommittedSoilCapacity : mEffectiveSoilCapacity;
    }

    // Effective per-cell flow directions (0..5 = hex direction, 6 = sink): World Generation's, except inside real
    // basins where they descend the bed toward the basin's pit. Terrain().flowDirection stays the original.
    const Dia::Core::Containers::DynamicArray<uint8_t>& FlowDirection() const { return mFlowDirection; }

    // Per cell: the cell reached via FlowDirection() (kNoCell for a sink or off-grid step).
    const Dia::Core::Containers::DynamicArray<uint32_t>& Downstream() const { return mDownstream; }
    // Deterministic topological order over nodes: cells 0..N-1, then one node per working basin (N + working index).
    // Edges: cell -> downstream cell, every footprint cell -> its basin node, basin node -> spill cell (a pit that steps
    // into its own footprint has no cell edge: the basin node subsumes it). Ready ties break by ascending node index.
    const Dia::Core::Containers::DynamicArray<uint32_t>& TopologicalOrder() const { return mTopoOrder; }

    // Routing trees (water-pipeline task 6): weakly connected components of the node graph behind TopologicalOrder(),
    // built once at Initialise. CSR: tree t holds TreeNodes()[TreeFirst()[t] .. TreeFirst()[t + 1]) in topological order.
    // Every node (N cells + working basins) is in exactly one tree; TreeOfNode() is the per-node tree id.
    uint32_t TreeCount() const { return mTrees.TreeCount(); }
    const Dia::Core::Containers::DynamicArray<uint32_t>& TreeFirst() const { return mTrees.treeFirst; }
    const Dia::Core::Containers::DynamicArray<uint32_t>& TreeNodes() const { return mTrees.treeNodes; }
    const Dia::Core::Containers::DynamicArray<uint32_t>& TreeOfNode() const { return mTrees.treeOfNode; }
    uint32_t LargestTreeNodes() const { return mTrees.largestTreeNodes; }

    // Phase-scaled seed for the slow stores; call once after Initialise, before spin-up. Per cell, N entries each.
    // coldness: 0 (warm point) .. 1 (coldest), clamped; null = 0 everywhere. snowSurvivesSummer: non-zero = glacier
    // seeded on that cell; null = none. Lake basins start at capacity * lerp(1, spinup.lake_seed_cold, mean coldness
    // over the footprint); level, openWater and passability are re-derived. Safe no-op before a successful Initialise.
    void ApplyPhaseSeed(const float* coldness, const uint8_t* snowSurvivesSummer);

    // One weekly step. `params` is the caller's ParamBinding snapshot: live members (freeze, soil, evap, routing, flood, river,
    // glacier, wetness, basin.evap_rate, basin.ford_depth, the biome maps) take effect at this call; init-only members
    // (basin.depth_scale, basin.min_cells, basin.min_capacity, init.*, spinup.*) are ignored in favour of the Initialise-time
    // copy. When the live members differ from those the tables were built from, RebuildParameterTables runs first. Copies the
    // committed state to the working set, runs the passes on it, then swaps. Allocates nothing. Before a successful Initialise:
    // DIA_ASSERT in Debug, no-op in Release.
    void Step(const HydrologyParameters& params, const WaterInput& input, Dia::ParallelExecutor::IParallelExecutor& executor);

    // Capture / Run / Commit split of Step (Step == Capture(neutral latch) + Run + Commit, bit-identical).
    // Capture: working := committed, applies the latch (live parameters, rebuilding the parameter tables when they changed;
    // biome edits to the working biome only, invalid cells/biomes skipped). Fields(), Basins() and Terrain().biome stay the
    // committed values until Commit. Call only when no step is in flight or to restart a captured one.
    void Capture(const HydrologyLatch& latch);
    // Runs the passes on the working set only (reads the working biome; writes nothing a committed reader sees).
    void Run(const WaterInput& input, Dia::ParallelExecutor::IParallelExecutor& executor);
    // Swaps working <-> committed (fields, basins, biome). No allocation, no copy.
    void Commit();
    // True from Capture until Commit or Initialise.
    bool IsStepInFlight() const { return mStepInFlight; }
    // Valid from Capture to Commit (and after Commit it is the previous committed set). Allocated once at Initialise.
    const HydrologyFields& WorkingFields() const { return mWorkFields; }
    // Week of the last committed step; set by the owner (not touched by Commit). 0 until set.
    void     SetCommittedWeek(uint64_t week) { mCommittedWeek = week; }
    uint64_t CommittedWeek() const           { return mCommittedWeek; }

    // Save restore (hydrology-save plan row 3). Both validate every array length (cells, basins, biome) and return false
    // with no state change on mismatch or before a successful Initialise. Copy in place; no allocation.
    // RestoreCommitted: overwrites the committed stores, basin state, terrain biome and week, then re-derives basin level,
    // openWater, passability, the inundation tables and the storage baseline.
    bool RestoreCommitted(uint64_t week, const HydrologyFields& fields, const BasinState& basins,
                          const Dia::Core::Containers::DynamicArray<BiomeIndex>& biomes);
    // RestoreCompleted: fills the WORKING set (fields, basins, totals) as a completed, uncommitted step (IsStepInFlight()
    // becomes true; working biome := committed biome), re-deriving its level/openWater/passability. A following Commit()
    // swaps it in.
    bool RestoreCompleted(const HydrologyFields& fields, const BasinState& basins, const WaterTotals& totals);
    // Working-set accessors (same semantics as WorkingBasins() / LastTotals(); names for the restore surface).
    const Dia::Core::Containers::DynamicArray<uint32_t>& GetWorkingBasins() const { return mWorkingBasins; }
    const WaterTotals& GetWorkingTotals() const { return mTotals; }
    // Working basin volumes and ice fractions (for the pending save blob). User-approved 2026-12-15.
    const BasinState& GetWorkingBasinState() const { return mWorkBasins; }

    // Totals of the most recent Step (zero after Initialise, except largestTreeNodes, which is structural).
    const WaterTotals& LastTotals() const { return mTotals; }

    // Rebuilds the parameter-derived tables (release rate, flood alpha, effective soil capacity) from `params` (the effective
    // set). Sizes never change; no allocation. Initialise calls it; Step calls it when live keys changed.
    void RebuildParameterTables(const HydrologyParameters& params);

    // Resets the stored-water baseline to the committed state so the next Step's `error` excludes edits made between steps.
    void RebaselineStorage();

    // Preset apply support (between steps only; refused while a step is in flight or before Initialise).
    // ReseedCommitted: resets the committed state IN PLACE (no allocation, addresses stable) to exactly what Initialise
    // built: lakes full, soil / ground at the init fractions, river baseline, everything else zero; re-derives level,
    // openWater, passability and the inundation tables, and rebuilds the parameter tables from the Initialise-time
    // parameters. Does not touch the storage baseline (call RebaselineStorage after) or the committed week.
    bool ReseedCommitted();
    // Writable committed fields / basins for a start-state edit; follow with RederiveCommittedState().
    HydrologyFields& EditCommittedFields() { return mFields; }
    BasinState&      EditCommittedBasins() { return mBasins; }
    // Re-derives basin level, openWater, passability and the inundation tables from the stored committed values.
    void RederiveCommittedState();

    // Per working basin (indexed by working position): the pit cell, lowest bed elevation in the footprint, ties by
    // lowest cell index. Sized at Initialise.
    const Dia::Core::Containers::DynamicArray<uint32_t>& BasinPitCells() const { return mBasinPit; }
    // Registry Lake / Ocean role biomes, resolved at Initialise (kNoBiome when the registry has no such role).
    BiomeIndex LakeBiome() const  { return mLakeBiome; }
    BiomeIndex OceanBiome() const { return mOceanBiome; }
    // Per cell: 1 when the cell is inundated by the committed basin levels (IsInundated), else 0 (including cells with
    // no basin). Sized at Initialise and rebuilt in place, never reallocated.
    // Like EffectiveSoilCapacity(), the committed week's values: the frozen copy while a step is in flight.
    const Dia::Core::Containers::DynamicArray<uint8_t>& Inundated() const
    {
        return mStepInFlight ? mCommittedInundated : mInundated;
    }
    // Per working basin: number of its inundated cells (sum of Inundated() over the footprint); rebuilt with Inundated().
    const Dia::Core::Containers::DynamicArray<uint32_t>& InundatedCounts() const { return mInundatedCount; }

    // Pure query over the working basin set: Lake / Dry for a footprint cell of a working lake / non-lake basin, None for
    // every other cell (including a dropped tiny depression), an out-of-range cell, or before a successful Initialise.
    BasinKind BasinKindOf(uint32_t cell) const;

    // Working position of the basin whose footprint holds `cell`, or 0xFFFFFFFF (no basin, out of range, or before Initialise).
    uint32_t WorkingBasinOfCell(uint32_t cell) const
    {
        return (mInitialised && cell < mBasinOfCell.Size() && mBasinOfCell[cell] < mWorkingBasins.Size()) ? mBasinOfCell[cell] : 0xFFFFFFFFu;
    }
    // Spill volume (capacity) of working basin `w`; 0 when `w` is out of range.
    float WorkingBasinCapacity(uint32_t w) const { return w < mCurves.size() ? mCurves[w].Capacity() : 0.0f; }

private:
    void CaptureImpl(const HydrologyParameters& params, const BiomeEdit* edits, uint32_t editCount);
    // Builds the effective flow directions (see FlowDirection()).
    void BuildFlowDirections(const HydrologyTerrain& terrain, const Dia::Core::Containers::DynamicArray<uint32_t>& working,
                             const Dia::Core::Containers::DynamicArray<uint32_t>& basinOfCell,
                             Dia::Core::Containers::DynamicArray<uint8_t>& out) const;
    // Chooses the working basin set and builds mWorkingBasins, mCurves, mBasinOfCell (tiny non-lake depressions are dropped).
    void BuildWorkingBasins(const HydrologyTerrain& terrain, const HydrologyParameters& params,
                            Dia::Core::Containers::DynamicArray<uint32_t>& working, std::vector<BasinCurve>& curves,
                            Dia::Core::Containers::DynamicArray<uint32_t>& basinOfCell, uint32_t& dropped) const;
    // Rebuilds mInundated from the committed basin levels. No allocation.
    void BuildInundated();
    // Copies mInundated and mEffectiveSoilCapacity (the committed values, when no step is in flight) into the frozen
    // committed copies that Inundated() / EffectiveSoilCapacity() serve during a step. No allocation after Initialise.
    void FreezeCommittedTables();
    // Routing tables: sizes the release-rate table and builds the routing trees.
    void BuildRoutingTables();
    // Seeds riverStore / meanFlow from init.river_baseline (no-op at 0). Initialise and ReseedCommitted.
    void SeedRiverBaseline();

    HydrologyTerrain mTerrain;
    HydrologyFields  mFields;
    BasinState       mBasins;
    Dia::Core::Containers::DynamicArray<uint32_t> mWorkingBasins;
    std::vector<BasinCurve>                       mCurves;
    Dia::Core::Containers::DynamicArray<uint32_t> mBasinOfCell;
    Dia::Core::Containers::DynamicArray<float>    mEffectiveSoilCapacity;
    Dia::Core::Containers::DynamicArray<uint8_t>  mFlowDirection;
    Dia::Core::Containers::DynamicArray<uint32_t> mDownstream;
    Dia::Core::Containers::DynamicArray<uint32_t> mTopoOrder;
    HydrologyParameters mParams;       // copy taken at Initialise (ApplyPhaseSeed); source of the init-only members in Step
    HydrologyParameters mTablesParams; // effective set the parameter tables were last built from
    HydrologyFields  mWorkFields;      // working set for Step, sized at Initialise
    BasinState       mWorkBasins;
    Dia::Core::Containers::DynamicArray<float> mReleaseRate;   // per cell, filled by RebuildParameterTables
    RoutingTrees     mTrees;
    CascadeScratch   mCascade;
    float            mFloodAlpha = 0.0f;
    WaterTotals      mTotals;
    double           mStoragePrev = 0.0;
    uint32_t         mBiomeCount = 0;
    BiomeIndex       mFallbackBiome = kNoBiome;
    Dia::Core::Containers::DynamicArray<uint32_t> mBasinPit;     // per working basin
    Dia::Core::Containers::DynamicArray<uint8_t>  mInundated;    // per cell
    Dia::Core::Containers::DynamicArray<uint32_t> mInundatedCount; // per working basin
    Dia::Core::Containers::DynamicArray<uint8_t>  mCommittedInundated;     // frozen at Capture; served while a step is in flight
    Dia::Core::Containers::DynamicArray<float>    mCommittedSoilCapacity;  // same
    BiomeIndex          mOceanBiome = kNoBiome;
    BiomeIndex          mLakeBiome = kNoBiome;
    uint32_t         mDroppedBasinCount = 0;
    bool             mInitialised = false;
    HydrologyParameters mRunParams;    // effective parameter set latched by Capture, read by Run
    Dia::Core::Containers::DynamicArray<BiomeIndex> mWorkBiome; // working biome; swapped with mTerrain.biome at Commit
    bool             mStepInFlight = false;
    bool             mTablesFromEdits = false; // tables were built from an uncommitted working biome
    uint64_t         mCommittedWeek = 0;
};

} // namespace Draoi::HexWorld::Hydrology
