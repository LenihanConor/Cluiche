#include <DraoiHexWorldHydrology/HydrologyRouting.h>

#include <DiaPathfinding/GridSearch.h>
#include <DraoiHexWorldHydrology/HydrologyDerive.h>

#include <algorithm>
#include <utility>
#include <vector>

namespace Draoi::HexWorld::Hydrology {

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
    out.treeNodes.Reserve(total + 8);
    out.treeOfNode.Reserve(total + 8);
    for (uint32_t i = 0; i < total; ++i) { out.treeNodes.Add(nodes[i]); out.treeOfNode.Add(label[i]); }
}

} // Draoi::HexWorld::Hydrology
