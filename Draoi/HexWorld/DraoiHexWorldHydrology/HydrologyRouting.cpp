#include <DraoiHexWorldHydrology/HydrologyRouting.h>

#include <DiaObservation/Profile/DiaProfile.h>
#include <DiaPathfinding/GridSearch.h>
#include <DraoiHexWorldHydrology/HydrologyDerive.h>
#include <DraoiHexWorldHydrology/HydrologyPipeline.h>

#include <algorithm>
#include <utility>
#include <vector>

namespace Draoi::HexWorld::Hydrology {

namespace {
constexpr Dia::Observation::Profile::ProfileCategory kHydrologyCategory = Dia::Observation::Profile::Category::kDiaDeferredStep;
}

float ReleaseRate(const HydrologyParameters& params, bool isRiver, float drop)
{
    if (!isRiver) return params.routingHillslopeRelease;
    const float raw = params.routingReleaseMin + params.routingReleaseSlope * (drop > 0.0f ? drop : 0.0f);
    return std::clamp(raw, params.routingReleaseFloor, params.routingReleaseCeil);
}

namespace {

// Symmetric view of the routing node graph for ConnectedComponents (which follows only forward edges of a directed graph):
// every edge is visible from both ends, neighbours in ascending node order.
struct RoutingGraph
{
    uint32_t count = 0;
    const uint32_t* first = nullptr;   // count + 1 entries
    const uint32_t* adj = nullptr;

    uint32_t CellCount() const { return count; }
    template <class F>
    void ForEachNeighbour(uint32_t node, F&& f) const
    {
        for (uint32_t i = first[node]; i < first[node + 1]; ++i) f(adj[i]);
    }
};

} // namespace

void BuildRoutingTrees(const HydrologyTerrain& terrain, const Dia::Core::Containers::DynamicArray<uint32_t>& working,
                       const Dia::Core::Containers::DynamicArray<uint32_t>& basinOfCell,
                       const Dia::Core::Containers::DynamicArray<uint32_t>& downstream,
                       const Dia::Core::Containers::DynamicArray<uint32_t>& basinPit,
                       const Dia::Core::Containers::DynamicArray<uint32_t>& topoOrder, RoutingTrees& out)
{
    const uint32_t n = static_cast<uint32_t>(terrain.width) * terrain.height;
    const uint32_t wc = working.Size();
    const uint32_t total = n + wc;

    // Same edges as the topological order: a pit stepping into its own footprint has no cell edge.
    std::vector<uint8_t> noOut(n, 0);
    for (uint32_t w = 0; w < wc; ++w)
    {
        const uint32_t pit = basinPit[w];
        const uint32_t d = downstream[pit];
        if (d != Dia::Geometry2D::kNoCell && basinOfCell[d] == w) noOut[pit] = 1;
    }
    std::vector<std::pair<uint32_t, uint32_t>> edges;
    edges.reserve(2 * static_cast<size_t>(n) + wc);
    for (uint32_t c = 0; c < n; ++c)
    {
        if (!noOut[c] && downstream[c] != Dia::Geometry2D::kNoCell) edges.emplace_back(c, downstream[c]);
        if (basinOfCell[c] != kNoBasin) edges.emplace_back(c, n + basinOfCell[c]);
    }
    for (uint32_t w = 0; w < wc; ++w) edges.emplace_back(n + w, terrain.basins[working[w]].spillCell);

    // Symmetric CSR adjacency.
    std::vector<uint32_t> first(total + 1, 0);
    for (const auto& e : edges) { ++first[e.first + 1]; ++first[e.second + 1]; }
    for (uint32_t i = 0; i < total; ++i) first[i + 1] += first[i];
    std::vector<uint32_t> adj(first[total]), cursor(first.begin(), first.end() - 1);
    for (const auto& e : edges) { adj[cursor[e.first]++] = e.second; adj[cursor[e.second]++] = e.first; }
    for (uint32_t i = 0; i < total; ++i) std::sort(adj.begin() + first[i], adj.begin() + first[i + 1]);

    RoutingGraph graph;
    graph.count = total;
    graph.first = first.data();
    graph.adj = adj.data();
    std::vector<uint32_t> label(total), sizes(total);
    Dia::Pathfinding::GridSearchScratch scratch;
    const uint32_t treeCount = Dia::Pathfinding::ConnectedComponents(graph, [](uint32_t) { return true; }, label.data(),
                                                                     sizes.data(), scratch);

    out = RoutingTrees();
    out.treeFirst.Reserve(treeCount + 1 + 8);
    out.treeFirst.Add(0);
    for (uint32_t t = 0; t < treeCount; ++t)
    {
        out.treeFirst.Add(out.treeFirst[t] + sizes[t]);
        out.largestTreeNodes = std::max(out.largestTreeNodes, sizes[t]);
    }
    std::vector<uint32_t> fill(treeCount, 0);
    std::vector<uint32_t> nodes(total, 0);
    for (uint32_t i = 0; i < topoOrder.Size(); ++i)
    {
        const uint32_t node = topoOrder[i];
        nodes[out.treeFirst[label[node]] + fill[label[node]]++] = node;
    }
    // Cascade chunks: whole trees, cut where the node prefix sum crosses each k / kCascadeChunks of the total.
    out.chunkFirst.Reserve(kCascadeChunks + 8);
    out.chunkFirst.Add(0);
    uint64_t prefix = 0;
    uint32_t next = 1;
    for (uint32_t t = 0; t < treeCount; ++t)
    {
        prefix += sizes[t];
        if (prefix * kCascadeChunks >= static_cast<uint64_t>(total) * next)
        {
            out.chunkFirst.Add(t + 1);
            while (next < kCascadeChunks && prefix * kCascadeChunks >= static_cast<uint64_t>(total) * next) ++next;
        }
    }
    if (treeCount && out.chunkFirst[out.chunkFirst.Size() - 1] != treeCount) out.chunkFirst.Add(treeCount);
    out.treeNodes.Reserve(total + 8);
    out.treeOfNode.Reserve(total + 8);
    for (uint32_t i = 0; i < total; ++i) { out.treeNodes.Add(nodes[i]); out.treeOfNode.Add(label[i]); }
}

// P6 Cascade. Chunks of whole trees run in parallel; each tree runs serially in its stored topological order and writes
// only its own nodes (a tree is a connected component, so every routed target is in the same tree).
void RunCascade(StepContext& ctx)
{
    DIA_PROFILE_SCOPE("Hydrology.P6.Cascade", kHydrologyCategory);
    const HydrologyTerrain& terrain = *ctx.terrain;
    const RoutingTrees& trees = *ctx.trees;
    const uint32_t n = static_cast<uint32_t>(terrain.width) * terrain.height;
    const uint32_t chunkCount = trees.ChunkCount();
    if (chunkCount == 0) return;
    HydrologyFields& f = *ctx.fields;
    BasinState& basins = *ctx.basins;
    const BiomeIndex ocean = ctx.oceanBiome;
    const uint32_t* downstream = &(*ctx.downstream)[0];
    const float* release = &(*ctx.releaseRate)[0];
    const uint8_t* inundated = &(*ctx.inundated)[0];
    const uint32_t workingCount = ctx.working->Size();
    const uint32_t* basinOfCell = workingCount ? &(*ctx.basinOfCell)[0] : nullptr;
    const uint32_t* pit = workingCount ? &(*ctx.basinPit)[0] : nullptr;
    const uint32_t* working = workingCount ? &(*ctx.working)[0] : nullptr;
    const uint32_t* openCount = workingCount ? &(*ctx.inundatedCount)[0] : nullptr;
    const float* temperature = ctx.input ? ctx.input->temperature : nullptr;
    const double evapRate = ctx.params->basinEvapRate > 0.0f ? static_cast<double>(ctx.params->basinEvapRate) : 0.0;
    double* inflow = &ctx.cascade->inflow[0];
    double* chunkSea = &ctx.cascade->chunkSeaOut[0];
    double* chunkEvap = &ctx.cascade->chunkEvapOut[0];
    double* chunkMakeup = &ctx.cascade->chunkMakeup[0];
    const bool lakesOnly = terrain.basinsFromLakesOnly;
    double* direct = workingCount ? &ctx.cascade->basinDirect[0] : nullptr;

    ctx.executor->ParallelFor(chunkCount, 1, [&](uint32_t begin, uint32_t end) {
        for (uint32_t g = begin; g < end; ++g)
        {
            double sea = 0.0, evapOut = 0.0, makeup = 0.0;
            // Delivers `amount` to cell `d`: Ocean is the sea; an inundated cell or a basin's pit is that basin's node;
            // anything else is that cell's inflow. `ownBasin` is the basin whose pit cell is delivering (kNoBasin otherwise):
            // a pit stepping into its own footprint has no cell edge, so that water joins the basin node as well.
            auto route = [&](double amount, uint32_t d, uint32_t ownBasin) {
                if (terrain.biome[d] == ocean) { sea += amount; return; }
                const uint32_t bw = basinOfCell ? basinOfCell[d] : kNoBasin;
                if (bw != kNoBasin && (inundated[d] || pit[bw] == d || bw == ownBasin))
                    inflow[n + bw] += amount;
                else
                    inflow[d] += amount;
            };
            for (uint32_t t = trees.chunkFirst[g]; t < trees.chunkFirst[g + 1]; ++t)
            {
                const uint32_t first = trees.treeFirst[t], last = trees.treeFirst[t + 1];
                for (uint32_t i = first; i < last; ++i) inflow[trees.treeNodes[i]] = 0.0;
                for (uint32_t i = first; i < last; ++i)
                {
                    const uint32_t node = trees.treeNodes[i];
                    if (node >= n)
                    {
                        // Basin node: fill, evaporate from the open water, spill the excess the same pass.
                        const uint32_t w = node - n;
                        const BasinRecord& rec = terrain.basins[working[w]];
                        double volume = static_cast<double>(basins.volume[w]) + inflow[node] + direct[w];
                        direct[w] = 0.0;
                        inflow[node] = 0.0;
                        if (evapRate > 0.0 && openCount[w] > 0)
                        {
                            double sumT = 0.0;
                            if (temperature)
                                for (uint32_t j = rec.firstCell; j < rec.firstCell + rec.cellCount; ++j)
                                    if (inundated[terrain.basinCells[j]]) sumT += static_cast<double>(temperature[terrain.basinCells[j]]);
                            const double meanT = sumT / static_cast<double>(openCount[w]);
                            const double openCells = static_cast<double>(openCount[w]) * (1.0 - static_cast<double>(basins.iceFraction[w]));
                            // A lake-only lake evaporates its full share (the shortfall below capacity is made up next); a basin only what it holds.
                            const double want = evapRate * meanT * openCells;
                            const double evap = lakesOnly ? std::max(want, 0.0) : std::min(want, volume);
                            if (evap > 0.0) { volume -= evap; evapOut += evap; }
                        }
                        const double capacity = static_cast<double>(ctx.curves[w].Capacity());
                        if (lakesOnly && volume < capacity)
                        {
                            makeup += capacity - volume;   // refilled from an imaginary source so the level never moves
                            volume = capacity;
                        }
                        if (volume > capacity)
                        {
                            route(volume - capacity, rec.spillCell, kNoBasin);
                            volume = capacity;
                        }
                        basins.volume[w] = static_cast<float>(volume);
                        basins.level[w] = ctx.curves[w].LevelForVolume(basins.volume[w]);
                        continue;
                    }
                    if (terrain.biome[node] == ocean) continue;   // Ocean cells are terminals and never accumulate
                    if (inundated[node]) continue;   // inundated footprint cells belong to their basin (their store is frozen in place)
                    const double total = static_cast<double>(f.riverStore[node]) + inflow[node];
                    const double out = static_cast<double>(release[node]) * total;
                    f.riverStore[node] = static_cast<float>(total - out);
                    f.riverFlow[node] = terrain.isRiver[node] ? static_cast<float>(out) : 0.0f;
                    const uint32_t d = downstream[node];
                    if (d == Dia::Geometry2D::kNoCell)
                        f.surfaceWater[node] += static_cast<float>(out);   // land terminal (flow sink) keeps its water
                    else
                    {
                        const uint32_t own = basinOfCell ? basinOfCell[node] : kNoBasin;
                        route(out, d, own != kNoBasin && pit[own] == node ? own : kNoBasin);
                    }
                }
            }
            chunkSea[g] = sea;
            chunkEvap[g] = evapOut;
            chunkMakeup[g] = makeup;
        }
    });

    double seaOut = 0.0, evap = 0.0, fixedMakeup = 0.0;
    for (uint32_t g = 0; g < chunkCount; ++g) { seaOut += chunkSea[g]; evap += chunkEvap[g]; fixedMakeup += chunkMakeup[g]; }   // range order: bit-identical at any executor split
    ctx.totals->seaOut += seaOut;
    ctx.totals->basinEvapOut += evap;
    ctx.totals->fixedLakeMakeup += fixedMakeup;
    ctx.totals->in += fixedMakeup;   // the imaginary source is new water: the balance closes
}

} // Draoi::HexWorld::Hydrology
