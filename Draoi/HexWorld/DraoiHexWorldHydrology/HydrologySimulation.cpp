#include <DraoiHexWorldHydrology/HydrologySimulation.h>

#include <DiaCore/Core/Assert.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Profile/DiaProfile.h>
#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DiaPathfinding/GridSearch.h>
#include <DiaPathfinding/HexNeighbours.h>
#include <DraoiHexWorldHydrology/HydrologyDerive.h>
#include <DraoiHexWorldHydrology/HydrologyPipeline.h>
#include <DraoiHexWorldHydrology/HydrologyRouting.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>
#include <functional>
#include <vector>

namespace Draoi::HexWorld::Hydrology {

namespace {
constexpr Dia::Observation::Profile::ProfileCategory kHydrologyCategory = Dia::Observation::Profile::Category::kDiaDeferredStep;
}

using Dia::Core::Containers::String256;

namespace {

constexpr uint32_t kUnowned = 0xFFFFFFFFu;

template <class A>
bool CheckLen(const A& a, uint32_t n, const char* name, String256& err)
{
    if (a.Size() == n) return true;
    err.Format("%s has %u entries (expected %u = width*height)", name, a.Size(), n);
    return false;
}

// Validates structure only, in the spec's order; fills err with the first problem.
bool ValidateStructure(const HydrologyTerrain& t, String256& err)
{
    // 1. sizes
    const uint32_t n = static_cast<uint32_t>(t.width) * static_cast<uint32_t>(t.height);
    if (n == 0) { err.Format("terrain is empty (width %u, height %u)", static_cast<uint32_t>(t.width), static_cast<uint32_t>(t.height)); return false; }
    if (!CheckLen(t.elevation, n, "elevation", err) || !CheckLen(t.bedElevation, n, "bedElevation", err) ||
        !CheckLen(t.flowDirection, n, "flowDirection", err) || !CheckLen(t.waterSource, n, "waterSource", err) ||
        !CheckLen(t.isRiver, n, "isRiver", err) || !CheckLen(t.isProtected, n, "isProtected", err) ||
        !CheckLen(t.terrainType, n, "terrainType", err) || !CheckLen(t.soilDepthMult, n, "soilDepthMult", err) ||
        !CheckLen(t.biome, n, "biome", err) || !CheckLen(t.flowAccumulation, n, "flowAccumulation", err))
        return false;
    const uint32_t basinCount = t.basins.Size();
    for (uint32_t b = 0; b < basinCount; ++b)
    {
        const BasinRecord& r = t.basins[b];
        const uint64_t end = static_cast<uint64_t>(r.firstCell) + r.cellCount;
        if (end > t.basinCells.Size())
        {
            err.Format("basin %u range [%u, +%u) lies outside basinCells (%u entries)", b, r.firstCell, r.cellCount, t.basinCells.Size());
            return false;
        }
    }
    if (!t.IsConsistent()) { err.Format("terrain is not consistent"); return false; }

    // 2. flow directions
    for (uint32_t i = 0; i < n; ++i)
        if (t.flowDirection[i] > 6)
        {
            err.Format("flowDirection[%u] = %u (must be 0..6)", i, static_cast<uint32_t>(t.flowDirection[i]));
            return false;
        }

    // 3. basin cells in range, each cell in exactly one basin
    std::vector<uint32_t> owner(n, kUnowned);
    for (uint32_t b = 0; b < basinCount; ++b)
    {
        const BasinRecord& r = t.basins[b];
        for (uint32_t k = 0; k < r.cellCount; ++k)
        {
            const uint32_t c = t.basinCells[r.firstCell + k];
            if (c >= n)
            {
                err.Format("basinCells[%u] = %u in basin %u is out of range (cell count %u)", r.firstCell + k, c, b, n);
                return false;
            }
            if (owner[c] != kUnowned)
            {
                err.Format("cell %u is in two basins (%u and %u)", c, owner[c], b);
                return false;
            }
            owner[c] = b;
        }
    }

    // 4. spill cells
    for (uint32_t b = 0; b < basinCount; ++b)
    {
        const uint32_t s = t.basins[b].spillCell;
        if (s >= n)
        {
            err.Format("basin %u spillCell = %u is out of range (cell count %u)", b, s, n);
            return false;
        }
        if (owner[s] == b)
        {
            err.Format("basin %u spillCell = %u lies inside its own footprint", b, s);
            return false;
        }
    }

    // 5. bed <= surface
    for (uint32_t i = 0; i < n; ++i)
        if (t.bedElevation[i] > t.elevation[i])
        {
            err.Format("bedElevation[%u] = %.4f is above elevation = %.4f", i, t.bedElevation[i], t.elevation[i]);
            return false;
        }

    // 6. lakes-only worlds: every basin is a lake
    if (t.basinsFromLakesOnly)
        for (uint32_t b = 0; b < basinCount; ++b)
            if (!t.basins[b].isLake)
            {
                err.Format("basin %u has isLake = 0 but basinsFromLakesOnly is set", b);
                return false;
            }
    return true;
}

// Pit of a basin: lowest bed, ties by lowest cell index (same rule as the direction override).
uint32_t PitOf(const HydrologyTerrain& t, const BasinRecord& r)
{
    uint32_t pit = t.basinCells[r.firstCell];
    for (uint32_t k = 1; k < r.cellCount; ++k)
    {
        const uint32_t c = t.basinCells[r.firstCell + k];
        if (t.bedElevation[c] < t.bedElevation[pit] || (t.bedElevation[c] == t.bedElevation[pit] && c < pit)) pit = c;
    }
    return pit;
}

// Builds the downstream index and the deterministic topological order over cells (0..n-1) and working basin nodes
// (n + working index). Fails (returns false, err filled) on the EC-14 conditions.
bool BuildRouting(const HydrologyTerrain& terrain, const Dia::Core::Containers::DynamicArray<uint32_t>& working,
                  const Dia::Core::Containers::DynamicArray<uint32_t>& basinOfCell,
                  const Dia::Core::Containers::DynamicArray<uint8_t>& flow,
                  Dia::Core::Containers::DynamicArray<uint32_t>& downstream,
                  Dia::Core::Containers::DynamicArray<uint32_t>& order, String256& err)
{
    const uint32_t n = static_cast<uint32_t>(terrain.width) * terrain.height;
    const uint32_t wc = working.Size();
    const Dia::Geometry2D::HexTopology topo(terrain.width, terrain.height);
    downstream.RemoveAll();
    downstream.Reserve(n + 8);
    for (uint32_t c = 0; c < n; ++c)
        downstream.Add(flow[c] < Dia::Geometry2D::kHexDirections ? topo.NeighbourAt(c, flow[c]) : Dia::Geometry2D::kNoCell);

    // 1. spill cell above spill height
    for (uint32_t w = 0; w < wc; ++w)
    {
        const BasinRecord& r = terrain.basins[working[w]];
        if (terrain.elevation[r.spillCell] > r.spillHeight)
        {
            err.Format("spill cell above spill height: basin %u, cell %u (elevation %.4f > %.4f)", working[w], r.spillCell,
                       terrain.elevation[r.spillCell], r.spillHeight);
            return false;
        }
    }

    // 2. river leaves footprint (judged on World Generation's original directions, before the in-basin override)
    std::vector<uint8_t> noOut(n, 0);
    for (uint32_t w = 0; w < wc; ++w)
    {
        const BasinRecord& r = terrain.basins[working[w]];
        if (r.cellCount == 0) continue;
        const uint32_t pit = PitOf(terrain, r);
        // A pit stepping into its own footprint is subsumed by the basin node; keeping that edge would form a cycle.
        if (downstream[pit] != Dia::Geometry2D::kNoCell && basinOfCell[downstream[pit]] == w) noOut[pit] = 1;
        for (uint32_t k = 0; k < r.cellCount; ++k)
        {
            const uint32_t c = terrain.basinCells[r.firstCell + k];
            if (terrain.isRiver[c] == 0) continue;
            const uint32_t d = terrain.flowDirection[c] < Dia::Geometry2D::kHexDirections
                                   ? topo.NeighbourAt(c, terrain.flowDirection[c]) : Dia::Geometry2D::kNoCell;
            if (d != Dia::Geometry2D::kNoCell && (basinOfCell[d] == w || d == r.spillCell)) continue;
            if (d == Dia::Geometry2D::kNoCell)
                err.Format("river leaves footprint: basin %u, cell %u ends in a sink", working[w], c);
            else
                err.Format("river leaves footprint: basin %u, cell %u flows to cell %u", working[w], c, d);
            return false;
        }
    }

    // 3. topological order
    const uint32_t total = n + wc;
    auto forEachSucc = [&](uint32_t node, auto&& f)
    {
        if (node < n)
        {
            if (!noOut[node] && downstream[node] != Dia::Geometry2D::kNoCell) f(downstream[node]);
            if (basinOfCell[node] != kNoBasin) f(n + basinOfCell[node]);
        }
        else
            f(terrain.basins[working[node - n]].spillCell);
    };
    std::vector<uint32_t> indeg(total, 0);
    for (uint32_t u = 0; u < total; ++u) forEachSucc(u, [&](uint32_t v) { ++indeg[v]; });

    std::vector<uint32_t> heap;
    heap.reserve(total);
    for (uint32_t u = 0; u < total; ++u)
        if (indeg[u] == 0) heap.push_back(u);
    std::make_heap(heap.begin(), heap.end(), std::greater<uint32_t>());
    order.RemoveAll();
    order.Reserve(total + 8);
    while (!heap.empty())
    {
        std::pop_heap(heap.begin(), heap.end(), std::greater<uint32_t>());
        const uint32_t u = heap.back();
        heap.pop_back();
        order.Add(u);
        forEachSucc(u, [&](uint32_t v)
        {
            if (--indeg[v] == 0)
            {
                heap.push_back(v);
                std::push_heap(heap.begin(), heap.end(), std::greater<uint32_t>());
            }
        });
    }
    if (order.Size() == total) return true;

    // Cycle: every unprocessed node has an unprocessed predecessor, so walking predecessors reaches a cycle.
    std::vector<uint8_t> remaining(total, 0);
    for (uint32_t u = 0; u < total; ++u) remaining[u] = indeg[u] != 0 ? 1 : 0;
    uint32_t cur = 0;
    while (!remaining[cur]) ++cur;
    std::vector<uint32_t> pos(total, 0xFFFFFFFFu), path;
    while (pos[cur] == 0xFFFFFFFFu)
    {
        pos[cur] = static_cast<uint32_t>(path.size());
        path.push_back(cur);
        uint32_t pred = 0xFFFFFFFFu;
        for (uint32_t u = 0; u < total && pred == 0xFFFFFFFFu; ++u)
        {
            if (!remaining[u]) continue;
            forEachSucc(u, [&](uint32_t v) { if (v == cur) pred = u; });
        }
        cur = pred;
    }
    uint32_t minCell = 0xFFFFFFFFu, basinNode = 0xFFFFFFFFu;
    for (uint32_t i = pos[cur]; i < path.size(); ++i)
    {
        if (path[i] < n) { if (path[i] < minCell) minCell = path[i]; }
        else if (basinNode == 0xFFFFFFFFu || path[i] < basinNode) basinNode = path[i];
    }
    if (basinNode != 0xFFFFFFFFu)
        err.Format("flow cycle at cell %u through basin %u", minCell, working[basinNode - n]);
    else
        err.Format("flow cycle at cell %u", minCell);
    return false;
}

// LiveKeysEqual below memcmp's the whole struct, so a padding byte would make equal sets compare unequal. Every member is a
// 4-byte float or int32_t (std::has_unique_object_representations is false for floats, so it cannot be used), so the struct
// must be exactly the sum of its members: kScalarParameterCount scalars plus the three per-biome arrays.
static_assert(sizeof(HydrologyParameters) ==
                  sizeof(float) * (HydrologyParameters::kScalarParameterCount + 3u * BiomeRegistry::kMaxBiomes),
              "HydrologyParameters has padding or an uncounted member: LiveKeysEqual (memcmp) is no longer valid");

// Init-only members (basin.depth_scale, basin.min_cells, basin.min_capacity, init.*, spinup.*) of `p` take `init`'s values.
void ApplyInitOnly(HydrologyParameters& p, const HydrologyParameters& init)
{
    p.basinDepthScale = init.basinDepthScale;
    p.basinMinCells = init.basinMinCells;
    p.basinMinCapacity = init.basinMinCapacity;
    p.initSoilFraction = init.initSoilFraction;
    p.initGroundFraction = init.initGroundFraction;
    p.initRiverBaseline = init.initRiverBaseline;
    p.spinupLakeSeedCold = init.spinupLakeSeedCold;
    p.spinupGlacierSeedMax = init.spinupGlacierSeedMax;
}

// True when every live member of `a` equals `b`'s. Both sets carry the same init-only values (Step builds `a` with
// ApplyInitOnly from the Initialise copy the tables were built from), so a whole-struct byte compare is a live-key compare.
// HydrologyParameters is 4-byte members only (no padding).
bool LiveKeysEqual(const HydrologyParameters& a, const HydrologyParameters& b)
{
    return std::memcmp(&a, &b, sizeof(HydrologyParameters)) == 0;
}

template <class T>
void CopyArray(Dia::Core::Containers::DynamicArray<T>& dst, const Dia::Core::Containers::DynamicArray<T>& src)
{
    DIA_ASSERT(dst.Size() == src.Size(), "Hydrology working set size mismatch");
    if (src.Size() > 0) std::memcpy(&dst[0], &src[0], sizeof(T) * src.Size());
}

void CopyFields(HydrologyFields& d, const HydrologyFields& s)
{
    CopyArray(d.surfaceWater, s.surfaceWater); CopyArray(d.soilMoisture, s.soilMoisture); CopyArray(d.groundWater, s.groundWater);
    CopyArray(d.riverStore, s.riverStore);     CopyArray(d.riverFlow, s.riverFlow);       CopyArray(d.meanFlow, s.meanFlow);
    CopyArray(d.ice, s.ice);                   CopyArray(d.glacier, s.glacier);           CopyArray(d.openWater, s.openWater);
    CopyArray(d.inundatedWeeks, s.inundatedWeeks); CopyArray(d.exposedWeeks, s.exposedWeeks); CopyArray(d.snowYears, s.snowYears);
    CopyArray(d.lowFlowWeeks, s.lowFlowWeeks); CopyArray(d.glacierWeeks, s.glacierWeeks); CopyArray(d.glacierFreeWeeks, s.glacierFreeWeeks);
    CopyArray(d.glacierEligible, s.glacierEligible); CopyArray(d.flooded, s.flooded); CopyArray(d.passability, s.passability);
}

// soilCapacity[biome] * soilDepthMult[c] into `out` (resized to n only when empty, so a rebuild never reallocates).
void FillEffectiveSoilCapacity(Dia::Core::Containers::DynamicArray<float>& out, const HydrologyTerrain& t,
                               const HydrologyParameters& p, uint32_t biomeCount, BiomeIndex fallback)
{
    const uint32_t n = static_cast<uint32_t>(t.width) * static_cast<uint32_t>(t.height);
    if (out.Size() != n)
    {
        out.RemoveAll();
        out.Reserve(n + 8);
        for (uint32_t c = 0; c < n; ++c) out.Add(0.0f);
    }
    for (uint32_t c = 0; c < n; ++c)
    {
        BiomeIndex b = t.biome[c];
        if (b == kNoBiome || b >= biomeCount) b = fallback;
        out[c] = p.soilCapacity[b] * t.soilDepthMult[c];
    }
}

} // namespace

void HydrologySimulation::BuildWorkingBasins(const HydrologyTerrain& terrain, const HydrologyParameters& params,
                                             Dia::Core::Containers::DynamicArray<uint32_t>& working,
                                             std::vector<BasinCurve>& curves,
                                             Dia::Core::Containers::DynamicArray<uint32_t>& basinOfCell,
                                             uint32_t& dropped) const
{
    const uint32_t n = static_cast<uint32_t>(terrain.width) * terrain.height;
    working.RemoveAll();
    basinOfCell.RemoveAll();
    basinOfCell.Reserve(n + 8);
    for (uint32_t i = 0; i < n; ++i) basinOfCell.Add(kNoBasin);
    dropped = 0;
    const uint32_t basinCount = terrain.basins.Size();
    working.Reserve(basinCount + 8);
    curves.clear();
    curves.resize(basinCount);
    for (uint32_t b = 0; b < basinCount; ++b)
    {
        const BasinRecord& r = terrain.basins[b];
        const uint32_t w = working.Size();
        curves[w].Build(terrain, r, params.basinDepthScale);
        // Tiny depressions (never lakes) are dropped: their cells stay plain land with World Generation's flow.
        if (!r.isLake && (static_cast<int32_t>(r.cellCount) < params.basinMinCells ||
                          curves[w].Capacity() < params.basinMinCapacity))
        {
            ++dropped;
            continue;
        }
        working.Add(b);
        for (uint32_t k = 0; k < r.cellCount; ++k) basinOfCell[terrain.basinCells[r.firstCell + k]] = w;
    }
}

void HydrologySimulation::BuildFlowDirections(const HydrologyTerrain& terrain,
                                              const Dia::Core::Containers::DynamicArray<uint32_t>& working,
                                              const Dia::Core::Containers::DynamicArray<uint32_t>& basinOfCell,
                                              Dia::Core::Containers::DynamicArray<uint8_t>& out) const
{
    const uint32_t n = static_cast<uint32_t>(terrain.width) * terrain.height;
    out.RemoveAll();
    out.Reserve(n + 8);
    for (uint32_t i = 0; i < n; ++i) out.Add(terrain.flowDirection[i]);
    // Lake-only worlds: lake bed equals surface, nothing to override.
    if (terrain.basinsFromLakesOnly) return;

    const Dia::Geometry2D::HexTopology topo(terrain.width, terrain.height);
    const Dia::Pathfinding::HexNeighbours graph(topo);
    Dia::Pathfinding::GridSearchScratch scratch;
    std::vector<uint32_t> steps(n + 1, Dia::Pathfinding::kUnreached);

    for (uint32_t w = 0; w < working.Size(); ++w)
    {
        const BasinRecord& r = terrain.basins[working[w]];
        if (r.cellCount == 0) continue;
        // Pit: lowest bed, ties by lowest cell index.
        uint32_t pit = terrain.basinCells[r.firstCell];
        for (uint32_t k = 1; k < r.cellCount; ++k)
        {
            const uint32_t c = terrain.basinCells[r.firstCell + k];
            if (terrain.bedElevation[c] < terrain.bedElevation[pit] ||
                (terrain.bedElevation[c] == terrain.bedElevation[pit] && c < pit))
                pit = c;
        }
        const Dia::Pathfinding::StepSeed seed{ pit, 0u, 0u };
        const uint32_t* basinOf = &basinOfCell[0];
        Dia::Pathfinding::MultiSourceSteps(graph, &seed, 1u, [basinOf, w](uint32_t c) { return basinOf[c] == w; },
                                           n, steps.data(), nullptr, scratch);

        for (uint32_t k = 0; k < r.cellCount; ++k)
        {
            const uint32_t c = terrain.basinCells[r.firstCell + k];
            if (c == pit) continue;   // keeps World Generation's direction (routes to the basin node later)
            if (steps[c] == Dia::Pathfinding::kUnreached)
            {
                // OPEN ITEM: disconnected footprint. The spec does not define the direction here; the cell keeps
                // World Generation's.
                continue;
            }
            // Candidates are in-basin neighbours strictly closer to the pit by hop count, so every path strictly
            // decreases steps and cannot cycle. Among them: the lowest bed that is strictly below this cell's bed;
            // otherwise the smallest hop distance (ties: lowest direction index).
            uint32_t bestLow = 6;      // strictly lower bed, lowest bed
            uint32_t bestHop = 6;      // smallest hop distance
            for (uint32_t d = 0; d < Dia::Geometry2D::kHexDirections; ++d)
            {
                const uint32_t nb = topo.NeighbourAt(c, d);
                if (nb == Dia::Geometry2D::kNoCell || basinOfCell[nb] != w) continue;
                if (steps[nb] == Dia::Pathfinding::kUnreached || steps[nb] >= steps[c]) continue;
                if (terrain.bedElevation[nb] < terrain.bedElevation[c] &&
                    (bestLow == 6 || terrain.bedElevation[nb] < terrain.bedElevation[topo.NeighbourAt(c, bestLow)]))
                    bestLow = d;
                if (bestHop == 6 || steps[nb] < steps[topo.NeighbourAt(c, bestHop)])
                    bestHop = d;
            }
            const uint32_t pick = bestLow != 6 ? bestLow : bestHop;
            if (pick != 6) out[c] = static_cast<uint8_t>(pick);
        }
    }
}

void HydrologySimulation::BuildInundated()
{
    const uint32_t n = mInundated.Size();
    for (uint32_t c = 0; c < n; ++c)
        mInundated[c] = IsInundated(mTerrain, mBasins, c, mBasinOfCell[c]) ? 1 : 0;
    for (uint32_t w = 0; w < mInundatedCount.Size(); ++w) mInundatedCount[w] = 0;
    for (uint32_t c = 0; c < n; ++c)
        if (mInundated[c]) ++mInundatedCount[mBasinOfCell[c]];
}

void HydrologySimulation::BuildRoutingTables()
{
    const uint32_t n = static_cast<uint32_t>(mTerrain.width) * mTerrain.height;
    mReleaseRate.RemoveAll();
    mReleaseRate.Reserve(n + 8);
    for (uint32_t c = 0; c < n; ++c) mReleaseRate.Add(0.0f);
    BuildRoutingTrees(mTerrain, mWorkingBasins, mBasinOfCell, mDownstream, mBasinPit, mTopoOrder, mTrees);
    const uint32_t nodes = mTrees.treeOfNode.Size();
    mCascade.inflow.RemoveAll();
    mCascade.inflow.Reserve(nodes + 8);
    for (uint32_t i = 0; i < nodes; ++i) mCascade.inflow.Add(0.0);
    mCascade.chunkSeaOut.RemoveAll();
    mCascade.chunkSeaOut.Reserve(mTrees.ChunkCount() + 8);
    for (uint32_t i = 0; i < mTrees.ChunkCount(); ++i) mCascade.chunkSeaOut.Add(0.0);
    mCascade.chunkEvapOut.RemoveAll();
    mCascade.chunkEvapOut.Reserve(mTrees.ChunkCount() + 8);
    for (uint32_t i = 0; i < mTrees.ChunkCount(); ++i) mCascade.chunkEvapOut.Add(0.0);
    mCascade.chunkMakeup.RemoveAll();
    mCascade.chunkMakeup.Reserve(mTrees.ChunkCount() + 8);
    for (uint32_t i = 0; i < mTrees.ChunkCount(); ++i) mCascade.chunkMakeup.Add(0.0);
    mCascade.basinDirect.RemoveAll();
    mCascade.basinDirect.Reserve(mWorkingBasins.Size() + 8);
    for (uint32_t w = 0; w < mWorkingBasins.Size(); ++w) mCascade.basinDirect.Add(0.0);
    mCascade.cellDirect.RemoveAll();
    mCascade.cellDirect.Reserve(n + 8);
    for (uint32_t c = 0; c < n; ++c) mCascade.cellDirect.Add(0.0);
    const uint32_t localChunks = (n + kLocalChunkCells - 1) / kLocalChunkCells;
    mCascade.chunkAcc.RemoveAll();
    mCascade.chunkAcc.Reserve(kChunkAccStride * localChunks + 8);
    for (uint32_t i = 0; i < kChunkAccStride * localChunks; ++i) mCascade.chunkAcc.Add(0.0);
    mCascade.riverCells.RemoveAll();
    mCascade.riverCells.Reserve(n + 8);
    for (uint32_t c = 0; c < n; ++c)
        if (mTerrain.isRiver[c] != 0 && mTerrain.biome[c] != mOceanBiome) mCascade.riverCells.Add(c);
    mTotals.largestTreeNodes = mTrees.largestTreeNodes;
}

void HydrologySimulation::FreezeCommittedTables()
{
    const uint32_t n = std::min(mInundated.Size(), mCommittedInundated.Size());
    for (uint32_t c = 0; c < n; ++c) mCommittedInundated[c] = mInundated[c];
    const uint32_t m = std::min(mEffectiveSoilCapacity.Size(), mCommittedSoilCapacity.Size());
    for (uint32_t c = 0; c < m; ++c) mCommittedSoilCapacity[c] = mEffectiveSoilCapacity[c];
}

void HydrologySimulation::RebuildParameterTables(const HydrologyParameters& params)
{
    // Per-cell release rate from the live routing.* keys; drop is 0 at a terminal (mReleaseRate is sized at BuildRoutingTables).
    const uint32_t n = mReleaseRate.Size();
    for (uint32_t c = 0; c < n; ++c)
    {
        const uint32_t d = mDownstream[c];
        const float drop = d == Dia::Geometry2D::kNoCell ? 0.0f : std::max(0.0f, mTerrain.elevation[c] - mTerrain.elevation[d]);
        mReleaseRate[c] = ReleaseRate(params, mTerrain.isRiver[c] != 0, drop);
    }
    mFloodAlpha = params.floodMeanWeeks > 0.0f ? 1.0f - std::pow(0.5f, 1.0f / params.floodMeanWeeks) : 1.0f;
    FillEffectiveSoilCapacity(mEffectiveSoilCapacity, mTerrain, params, mBiomeCount, mFallbackBiome);
    mTablesParams = params;
}

void HydrologySimulation::RebaselineStorage()
{
    if (!mInitialised) return;
    WaterTotals baseline;
    SumStores(mTerrain, mOceanBiome, mFields, mBasins, baseline);
    mStoragePrev = baseline.storage;
}

namespace
{
// Puts the working biome into the terrain for the lifetime of the guard (Capture rebuilds and Run read it through
// the terrain); swaps back on exit so committed readers keep the committed biome outside those calls.
struct WorkingBiomeScope
{
    HydrologyTerrain& terrain;
    Dia::Core::Containers::DynamicArray<BiomeIndex>& work;
    WorkingBiomeScope(HydrologyTerrain& t, Dia::Core::Containers::DynamicArray<BiomeIndex>& w) : terrain(t), work(w) { std::swap(terrain.biome, work); }
    ~WorkingBiomeScope() { std::swap(terrain.biome, work); }
    WorkingBiomeScope(const WorkingBiomeScope&) = delete;
    WorkingBiomeScope& operator=(const WorkingBiomeScope&) = delete;
};
} // namespace

void HydrologySimulation::CaptureImpl(const HydrologyParameters& params, const BiomeEdit* edits, uint32_t editCount)
{
    if (!mInitialised)
    {
        DIA_ASSERT(false, "HydrologySimulation::Capture called before a successful Initialise");
        DIA_LOG_WARNING("Hydrology", "Capture ignored: simulation is not initialised");
        return;
    }
    DIA_PROFILE_SCOPE("Hydrology.Capture", kHydrologyCategory);
    if (!mStepInFlight) FreezeCommittedTables();   // before the working rebuild below; a restarted capture keeps its freeze
    mRunParams = params;
    ApplyInitOnly(mRunParams, mParams);

    const uint32_t n = static_cast<uint32_t>(mTerrain.width) * mTerrain.height;
    for (uint32_t c = 0; c < n; ++c) mWorkBiome[c] = mTerrain.biome[c];
    uint32_t applied = 0;
    for (uint32_t i = 0; i < editCount; ++i)
    {
        if (edits[i].cell >= n || edits[i].biome == kNoBiome || edits[i].biome >= mBiomeCount) continue;
        mWorkBiome[edits[i].cell] = edits[i].biome;
        ++applied;
    }

    {
        WorkingBiomeScope scope(mTerrain, mWorkBiome);
        if (!LiveKeysEqual(mRunParams, mTablesParams) || applied > 0 || mTablesFromEdits)
        {
            RebuildParameterTables(mRunParams);
            mTablesFromEdits = applied > 0;
        }
        BuildInundated();
    }
    CopyFields(mWorkFields, mFields);
    CopyArray(mWorkBasins.volume, mBasins.volume);
    CopyArray(mWorkBasins.iceFraction, mBasins.iceFraction);
    CopyArray(mWorkBasins.level, mBasins.level);
    mStepInFlight = true;
}

void HydrologySimulation::Capture(const HydrologyLatch& latch)
{
    CaptureImpl(latch.params, latch.biomeEdits.Size() ? &latch.biomeEdits[0] : nullptr, latch.biomeEdits.Size());
}

void HydrologySimulation::Run(const WaterInput& input, Dia::ParallelExecutor::IParallelExecutor& executor)
{
    if (!mInitialised || !mStepInFlight)
    {
        DIA_ASSERT(false, "HydrologySimulation::Run called without a captured step");
        DIA_LOG_WARNING("Hydrology", "Run ignored: no captured step");
        return;
    }
    DIA_PROFILE_SCOPE("Hydrology.Run", kHydrologyCategory);
    WorkingBiomeScope scope(mTerrain, mWorkBiome);
    mTotals = WaterTotals();
    mTotals.largestTreeNodes = mTrees.largestTreeNodes;

    StepContext ctx;
    ctx.terrain = &mTerrain;
    ctx.oceanBiome = mOceanBiome;
    ctx.lakeBiome = mLakeBiome;
    ctx.params = &mRunParams;
    ctx.soilCapacity = &mEffectiveSoilCapacity;
    ctx.biomeCount = mBiomeCount;
    ctx.fallbackBiome = mFallbackBiome;
    ctx.input = &input;
    ctx.executor = &executor;
    ctx.fields = &mWorkFields;
    ctx.basins = &mWorkBasins;
    ctx.totals = &mTotals;
    ctx.storagePrev = mStoragePrev;
    ctx.downstream = &mDownstream;
    ctx.releaseRate = &mReleaseRate;
    ctx.inundated = &mInundated;
    ctx.basinOfCell = &mBasinOfCell;
    ctx.basinPit = &mBasinPit;
    ctx.working = &mWorkingBasins;
    ctx.inundatedCount = &mInundatedCount;
    ctx.curves = mCurves.data();
    ctx.trees = &mTrees;
    ctx.cascade = &mCascade;
    RunPasses(ctx);
}

void HydrologySimulation::Commit()
{
    if (!mInitialised || !mStepInFlight)
    {
        DIA_ASSERT(false, "HydrologySimulation::Commit called without a captured step");
        DIA_LOG_WARNING("Hydrology", "Commit ignored: no captured step");
        return;
    }
    DIA_PROFILE_SCOPE("Hydrology.Commit", kHydrologyCategory);
    mStoragePrev = mTotals.storage;
    std::swap(mFields, mWorkFields);
    std::swap(mBasins, mWorkBasins);
    std::swap(mTerrain.biome, mWorkBiome);
    mTablesFromEdits = false;
    mStepInFlight = false;
}

void HydrologySimulation::Step(const HydrologyParameters& params, const WaterInput& input,
                               Dia::ParallelExecutor::IParallelExecutor& executor)
{
    if (!mInitialised)
    {
        DIA_ASSERT(false, "HydrologySimulation::Step called before a successful Initialise");
        DIA_LOG_WARNING("Hydrology", "Step ignored: simulation is not initialised");
        return;
    }
    DIA_PROFILE_SCOPE("Hydrology.Step", kHydrologyCategory);
    CaptureImpl(params, nullptr, 0);
    Run(input, executor);
    Commit();
}

void HydrologySimulation::SeedRiverBaseline()
{
    const uint32_t n = static_cast<uint32_t>(mTerrain.width) * mTerrain.height;
    // Neutral start: river cells begin with a running flow proportional to World Generation accumulation. This is initial
    // storage (it is in the baseline below), never an `in` term. Baseline 0 writes nothing, leaving the empty-river seed.
    if (mParams.initRiverBaseline != 0.0f)
    {
        for (uint32_t c = 0; c < n; ++c)
        {
            if (mTerrain.isRiver[c] == 0 || mTerrain.biome[c] == mOceanBiome) continue;
            const float seed = mTerrain.flowAccumulation[c] * mParams.initRiverBaseline;
            mFields.riverStore[c] = seed;
        }
        // meanFlow seeds from the flow those stores produce (the cascade's first-week equilibrium: k x (store + upstream flow),
        // in topological order, no new water), so flood judging starts calm instead of stacking every upstream seed.
        std::vector<double> inflow(n, 0.0);
        for (uint32_t i = 0; i < mTopoOrder.Size(); ++i)
        {
            const uint32_t c = mTopoOrder[i];
            if (c >= n || mTerrain.biome[c] == mOceanBiome || mInundated[c]) continue;
            const double total = static_cast<double>(mFields.riverStore[c]) + inflow[c];
            const double out = static_cast<double>(mReleaseRate[c]) * total;
            if (mTerrain.isRiver[c]) mFields.meanFlow[c] = static_cast<float>(out);
            const uint32_t d = mDownstream[c];
            if (d != Dia::Geometry2D::kNoCell && d < n) inflow[d] += out;
        }
    }
}

namespace {
template <class A>
void ZeroArray(A& a)
{
    if (a.Size() > 0) std::memset(&a[0], 0, a.Size() * sizeof(a[0]));
}
} // namespace

bool HydrologySimulation::ReseedCommitted()
{
    if (!mInitialised || mStepInFlight) return false;
    DIA_PROFILE_SCOPE("Hydrology.ReseedCommitted", kHydrologyCategory);
    const uint32_t n = static_cast<uint32_t>(mTerrain.width) * mTerrain.height;
    ZeroArray(mFields.surfaceWater); ZeroArray(mFields.soilMoisture); ZeroArray(mFields.groundWater);
    ZeroArray(mFields.riverStore);   ZeroArray(mFields.riverFlow);    ZeroArray(mFields.meanFlow);
    ZeroArray(mFields.ice);          ZeroArray(mFields.glacier);      ZeroArray(mFields.openWater);
    ZeroArray(mFields.inundatedWeeks); ZeroArray(mFields.exposedWeeks); ZeroArray(mFields.snowYears);
    ZeroArray(mFields.lowFlowWeeks); ZeroArray(mFields.glacierWeeks); ZeroArray(mFields.glacierFreeWeeks);
    ZeroArray(mFields.glacierEligible); ZeroArray(mFields.flooded);   ZeroArray(mFields.passability);
    ZeroArray(mBasins.volume); ZeroArray(mBasins.iceFraction); ZeroArray(mBasins.level);
    ZeroArray(mWorkBasins.volume); ZeroArray(mWorkBasins.iceFraction); ZeroArray(mWorkBasins.level);

    RebuildParameterTables(mParams);   // capacity from the Initialise-time parameters, as Initialise seeded with

    Dia::Core::Containers::DynamicArray<uint8_t> inLake;
    inLake.Reserve(n + 8);
    for (uint32_t c = 0; c < n; ++c) inLake.Add(0);
    for (uint32_t w = 0; w < mWorkingBasins.Size(); ++w)
    {
        const BasinRecord& r = mTerrain.basins[mWorkingBasins[w]];
        if (!r.isLake) continue;
        for (uint32_t k = 0; k < r.cellCount; ++k) inLake[mTerrain.basinCells[r.firstCell + k]] = 1;
    }
    const float groundSeed = mParams.initGroundFraction * mParams.soilGwCapacity;
    for (uint32_t c = 0; c < n; ++c)
    {
        if (inLake[c] || mTerrain.biome[c] == mOceanBiome) continue;
        mFields.soilMoisture[c] = mParams.initSoilFraction * mEffectiveSoilCapacity[c];
        mFields.groundWater[c]  = groundSeed;
    }
    for (uint32_t w = 0; w < mWorkingBasins.Size(); ++w)
        mBasins.volume[w] = mTerrain.basins[mWorkingBasins[w]].isLake ? mCurves[w].Capacity() : 0.0f;
    mTotals = WaterTotals();
    mTotals.largestTreeNodes = mTrees.largestTreeNodes;
    RederiveCommittedState();   // inundation first: the river seed skips inundated cells (same order as Initialise)
    SeedRiverBaseline();
    return true;
}

void HydrologySimulation::RederiveCommittedState()
{
    if (!mInitialised) return;
    RederiveCommitted(mTerrain, mParams, mOceanBiome, mCurves.data(), mBasinOfCell.Size() ? &mBasinOfCell[0] : nullptr,
                      mWorkingBasins.Size(), mFields, mBasins);
    BuildInundated();
}

bool HydrologySimulation::Initialise(const HydrologyTerrain& terrain, const HydrologyParameters& params,
                                     const Draoi::HexWorld::BiomeRegistry& biomes, String256& err)
{
    err.Clear();
    if (!ValidateStructure(terrain, err))
    {
        DIA_LOG_WARNING("Hydrology", "Initialise rejected: %s", err.AsCStr());
        return false;
    }

    // Build into temporaries; swap in only on success.
    const uint32_t n = static_cast<uint32_t>(terrain.width) * terrain.height;
    HydrologyTerrain newTerrain = terrain;
    HydrologyFields  newFields;
    BasinState       newBasins;
    Dia::Core::Containers::DynamicArray<uint32_t> newWorking, newBasinOfCell;
    std::vector<BasinCurve> newCurves;
    uint32_t newDropped = 0;
    BuildWorkingBasins(newTerrain, params, newWorking, newCurves, newBasinOfCell, newDropped);
    Dia::Core::Containers::DynamicArray<uint8_t> newFlow;
    BuildFlowDirections(newTerrain, newWorking, newBasinOfCell, newFlow);
    Dia::Core::Containers::DynamicArray<uint32_t> newDownstream, newOrder;
    if (!BuildRouting(newTerrain, newWorking, newBasinOfCell, newFlow, newDownstream, newOrder, err))
    {
        DIA_LOG_WARNING("Hydrology", "Initialise rejected: %s", err.AsCStr());
        return false;
    }
    const uint32_t workingCount = newWorking.Size();
    newFields.Resize(n);
    newBasins.Resize(workingCount);

    // Effective soil capacity (same fill RebuildParameterTables uses); unknown biome indices resolve to the registry fallback.
    const BiomeIndex ocean = biomes.Role(BiomeRole::Ocean);
    const BiomeIndex fallback = biomes.Role(BiomeRole::Fallback);
    Dia::Core::Containers::DynamicArray<float> newCapacity;
    FillEffectiveSoilCapacity(newCapacity, newTerrain, params, biomes.Count(), fallback);

    // Lake footprints hold no land stores.
    Dia::Core::Containers::DynamicArray<uint8_t> inLake;
    inLake.Reserve(n + 8);
    for (uint32_t c = 0; c < n; ++c) inLake.Add(0);
    for (uint32_t w = 0; w < workingCount; ++w)
    {
        const BasinRecord& r = newTerrain.basins[newWorking[w]];
        if (!r.isLake) continue;
        for (uint32_t k = 0; k < r.cellCount; ++k) inLake[newTerrain.basinCells[r.firstCell + k]] = 1;
    }
    const float groundSeed = params.initGroundFraction * params.soilGwCapacity;
    for (uint32_t c = 0; c < n; ++c)
    {
        if (inLake[c] || newTerrain.biome[c] == ocean) continue;
        newFields.soilMoisture[c] = params.initSoilFraction * newCapacity[c];
        newFields.groundWater[c]  = groundSeed;
    }

    for (uint32_t w = 0; w < workingCount; ++w)
        newBasins.volume[w] = newTerrain.basins[newWorking[w]].isLake ? newCurves[w].Capacity() : 0.0f;

    RederiveCommitted(newTerrain, params, biomes, newCurves.data(), newBasinOfCell.Size() ? &newBasinOfCell[0] : nullptr,
                      workingCount, newFields, newBasins);

    mTerrain = std::move(newTerrain);
    mFields  = std::move(newFields);
    mBasins  = std::move(newBasins);
    mWorkingBasins = std::move(newWorking);
    mCurves = std::move(newCurves);
    mBasinOfCell = std::move(newBasinOfCell);
    mEffectiveSoilCapacity = std::move(newCapacity);
    mFlowDirection = std::move(newFlow);
    mDownstream = std::move(newDownstream);
    mTopoOrder = std::move(newOrder);
    mDroppedBasinCount = newDropped;
    mParams = params;
    mOceanBiome = ocean;
    mLakeBiome = biomes.Role(BiomeRole::Lake);
    mBasinPit.RemoveAll();
    mBasinPit.Reserve(workingCount + 8);
    for (uint32_t w = 0; w < workingCount; ++w) mBasinPit.Add(PitOf(mTerrain, mTerrain.basins[mWorkingBasins[w]]));
    mInundated.RemoveAll();
    mInundated.Reserve(n + 8);
    for (uint32_t c = 0; c < n; ++c) mInundated.Add(0);
    mInundatedCount.RemoveAll();
    mInundatedCount.Reserve(workingCount + 8);
    for (uint32_t w = 0; w < workingCount; ++w) mInundatedCount.Add(0);
    BuildInundated();
    DIA_LOG_INFO("Hydrology", "Initialise: %u basins dropped as tiny depressions", newDropped);
    mBiomeCount = biomes.Count();
    mFallbackBiome = fallback;
    mWorkFields.Resize(n);
    mWorkBasins.Resize(workingCount);
    mWorkBiome.RemoveAll();
    mWorkBiome.Reserve(n + 8);
    for (uint32_t c = 0; c < n; ++c) mWorkBiome.Add(mTerrain.biome[c]);
    mStepInFlight = false;
    mTablesFromEdits = false;
    mTotals = WaterTotals();
    BuildRoutingTables();
    RebuildParameterTables(mParams);
    SeedRiverBaseline();
    mCommittedInundated.RemoveAll();
    mCommittedInundated.Reserve(n + 8);
    for (uint32_t c = 0; c < n; ++c) mCommittedInundated.Add(0);
    mCommittedSoilCapacity.RemoveAll();
    mCommittedSoilCapacity.Reserve(n + 8);
    for (uint32_t c = 0; c < n; ++c) mCommittedSoilCapacity.Add(0.0f);
    FreezeCommittedTables();
    mInitialised = true;
    {
        WaterTotals baseline;
        SumStores(mTerrain, mOceanBiome, mFields, mBasins, baseline);
        mStoragePrev = baseline.storage;
    }
    return true;
}

namespace {

template <class A>
void CopyInPlace(A& dst, const A& src)
{
    if (src.Size() > 0) std::memcpy(&dst[0], &src[0], src.Size() * sizeof(src[0]));
}

bool FieldsSized(const HydrologyFields& f, uint32_t n)
{
    return f.surfaceWater.Size() == n && f.soilMoisture.Size() == n && f.groundWater.Size() == n &&
           f.riverStore.Size() == n && f.riverFlow.Size() == n && f.meanFlow.Size() == n && f.ice.Size() == n &&
           f.glacier.Size() == n && f.openWater.Size() == n && f.inundatedWeeks.Size() == n &&
           f.exposedWeeks.Size() == n && f.snowYears.Size() == n && f.lowFlowWeeks.Size() == n &&
           f.glacierWeeks.Size() == n && f.glacierFreeWeeks.Size() == n && f.glacierEligible.Size() == n &&
           f.flooded.Size() == n && f.passability.Size() == n;
}

bool BasinsSized(const BasinState& b, uint32_t n)
{
    return b.volume.Size() == n && b.iceFraction.Size() == n && b.level.Size() == n;
}

void CopyBasins(BasinState& d, const BasinState& s)
{
    CopyInPlace(d.volume, s.volume); CopyInPlace(d.iceFraction, s.iceFraction); CopyInPlace(d.level, s.level);
}

} // namespace

bool HydrologySimulation::RestoreCommitted(uint64_t week, const HydrologyFields& fields, const BasinState& basins,
                                           const Dia::Core::Containers::DynamicArray<BiomeIndex>& biomes)
{
    DIA_PROFILE_SCOPE("Hydrology.RestoreCommitted", kHydrologyCategory);
    if (!mInitialised || mStepInFlight) { DIA_LOG_WARNING("Hydrology", "RestoreCommitted rejected: not initialised or step in flight"); return false; }
    const uint32_t n = mFields.CellCount();
    if (!FieldsSized(fields, n) || !BasinsSized(basins, mWorkingBasins.Size()) || biomes.Size() != n)
    {
        DIA_LOG_WARNING("Hydrology", "RestoreCommitted rejected: size mismatch");
        return false;
    }
    CopyFields(mFields, fields);
    CopyBasins(mBasins, basins);
    CopyInPlace(mTerrain.biome, biomes);
    CopyInPlace(mWorkBiome, biomes);
    mTablesFromEdits = true; // per-biome tables were built from the world's biome, not the record's; rebuild at next Capture
    mCommittedWeek = week;
    RederiveCommitted(mTerrain, mParams, mOceanBiome, mCurves.data(), mBasinOfCell.Size() ? &mBasinOfCell[0] : nullptr,
                      mWorkingBasins.Size(), mFields, mBasins);
    BuildInundated();
    RebaselineStorage();
    return true;
}

bool HydrologySimulation::RestoreCompleted(const HydrologyFields& fields, const BasinState& basins, const WaterTotals& totals)
{
    DIA_PROFILE_SCOPE("Hydrology.RestoreCompleted", kHydrologyCategory);
    if (!mInitialised) { DIA_LOG_WARNING("Hydrology", "RestoreCompleted rejected: not initialised"); return false; }
    const uint32_t n = mFields.CellCount();
    if (!FieldsSized(fields, n) || !BasinsSized(basins, mWorkingBasins.Size()))
    {
        DIA_LOG_WARNING("Hydrology", "RestoreCompleted rejected: size mismatch");
        return false;
    }
    CopyFields(mWorkFields, fields);
    CopyBasins(mWorkBasins, basins);
    CopyInPlace(mWorkBiome, mTerrain.biome);
    mTotals = totals;
    RederiveCommitted(mTerrain, mParams, mOceanBiome, mCurves.data(), mBasinOfCell.Size() ? &mBasinOfCell[0] : nullptr,
                      mWorkingBasins.Size(), mWorkFields, mWorkBasins);
    if (!mStepInFlight) FreezeCommittedTables();
    mStepInFlight = true;
    return true;
}

BasinKind HydrologySimulation::BasinKindOf(uint32_t cell) const
{
    if (!mInitialised || cell >= mBasinOfCell.Size()) return BasinKind::None;
    const uint32_t w = mBasinOfCell[cell];
    if (w >= mWorkingBasins.Size()) return BasinKind::None;
    return mTerrain.basins[mWorkingBasins[w]].isLake ? BasinKind::Lake : BasinKind::Dry;
}

void HydrologySimulation::ApplyPhaseSeed(const float* coldness, const uint8_t* snowSurvivesSummer)
{
    if (!mInitialised)
    {
        DIA_LOG_WARNING("Hydrology", "ApplyPhaseSeed ignored: simulation is not initialised");
        return;
    }
    const uint32_t n = static_cast<uint32_t>(mTerrain.width) * mTerrain.height;
    auto cold = [coldness](uint32_t c) { return coldness ? std::clamp(coldness[c], 0.0f, 1.0f) : 0.0f; };

    for (uint32_t w = 0; w < mWorkingBasins.Size(); ++w)
    {
        const BasinRecord& r = mTerrain.basins[mWorkingBasins[w]];
        if (!r.isLake || r.cellCount == 0) continue;
        // Footprint cells summed in ascending cell order (float determinism).
        std::vector<uint32_t> cells;
        cells.reserve(r.cellCount);
        for (uint32_t k = 0; k < r.cellCount; ++k) cells.push_back(mTerrain.basinCells[r.firstCell + k]);
        std::sort(cells.begin(), cells.end());
        float sum = 0.0f;
        for (uint32_t c : cells) sum += cold(c);
        const float basinCold = sum / static_cast<float>(cells.size());
        mBasins.volume[w] = mCurves[w].Capacity() * (1.0f + (mParams.spinupLakeSeedCold - 1.0f) * basinCold);
    }

    if (snowSurvivesSummer)
    {
        for (uint32_t c = 0; c < n; ++c)
        {
            if (snowSurvivesSummer[c] == 0) continue;
            mFields.glacier[c] = mParams.spinupGlacierSeedMax * cold(c);
            mFields.snowYears[c] = static_cast<uint16_t>(std::clamp(mParams.glacierOnsetYears, 0, 65535));
            mFields.glacierEligible[c] = 1;
        }
    }

    RederiveCommitted(mTerrain, mParams, mOceanBiome, mCurves.data(), mBasinOfCell.Size() ? &mBasinOfCell[0] : nullptr,
                      mWorkingBasins.Size(), mFields, mBasins);
    BuildInundated();   // levels were re-derived
}

} // namespace Draoi::HexWorld::Hydrology
