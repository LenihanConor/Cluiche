// Hydrology pipeline: routing tables (release rate, routing trees). Water-pipeline task 6, AC 10a (first half) and AC 11.
#include <gtest/gtest.h>

#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldHydrology/HydrologyRouting.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestAccess.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestGrids.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestParams.h>

#include <vector>

namespace
{
    using namespace Draoi::HexWorld;
    using namespace Draoi::HexWorld::Hydrology;
    namespace HT = Draoi::HexWorld::Hydrology::Testing;
    namespace T = Draoi::HexWorld::Testing;
    using TestGridDetail::Idx;

    struct RoutingRig
    {
        HydrologySimulation sim;
        HydrologyParameters params = MakeTestParameters(T::ShippedBiomeRegistry());
        Dia::Core::Containers::String256 err;
        bool Init(const HydrologyTerrain& t) { return sim.Initialise(t, params, T::ShippedBiomeRegistry(), err); }
        void SetRouting(float relMin, float slope, float floorK, float ceil, float hillslope)
        {
            params.routingReleaseMin = relMin;       params.routingReleaseSlope = slope;
            params.routingReleaseFloor = floorK;     params.routingReleaseCeil = ceil;
            params.routingHillslopeRelease = hillslope;
        }
    };

    // Independent hand formula for a river cell.
    float HandRiverK(float relMin, float slope, float floorK, float ceil, float drop)
    {
        const float raw = relMin + slope * drop;
        if (raw < floorK) return floorK;
        if (raw > ceil) return ceil;
        return raw;
    }

    // Expected drop of chain cell i from the terrain actually held by the simulation (0 at the last cell).
    float DropOf(const HydrologySimulation& sim, uint32_t cell, uint32_t down)
    {
        if (down == Dia::Geometry2D::kNoCell) return 0.0f;
        const float d = sim.Terrain().elevation[cell] - sim.Terrain().elevation[down];
        return d > 0.0f ? d : 0.0f;
    }

    // Every node in exactly one tree, CSR consistent, and in topological order inside each tree.
    void ExpectPartition(const HydrologySimulation& sim)
    {
        const uint32_t nodes = sim.Terrain().width * sim.Terrain().height + sim.WorkingBasins().Size();
        ASSERT_EQ(sim.TreeOfNode().Size(), nodes);
        ASSERT_EQ(sim.TreeNodes().Size(), nodes);
        ASSERT_GE(sim.TreeFirst().Size(), 2u);
        ASSERT_EQ(sim.TreeFirst().Size(), sim.TreeCount() + 1);
        EXPECT_EQ(sim.TreeFirst()[0], 0u);
        EXPECT_EQ(sim.TreeFirst()[sim.TreeCount()], nodes);
        std::vector<uint32_t> topoPos(nodes, 0);
        ASSERT_EQ(sim.TopologicalOrder().Size(), nodes);
        for (uint32_t i = 0; i < nodes; ++i) topoPos[sim.TopologicalOrder()[i]] = i;
        std::vector<uint8_t> seen(nodes, 0);
        for (uint32_t t = 0; t < sim.TreeCount(); ++t)
        {
            ASSERT_LT(sim.TreeFirst()[t], sim.TreeFirst()[t + 1]) << "empty tree " << t;
            for (uint32_t k = sim.TreeFirst()[t]; k < sim.TreeFirst()[t + 1]; ++k)
            {
                const uint32_t node = sim.TreeNodes()[k];
                ASSERT_LT(node, nodes);
                EXPECT_EQ(seen[node], 0) << "node " << node << " listed twice";
                seen[node] = 1;
                EXPECT_EQ(sim.TreeOfNode()[node], t);
                if (k > sim.TreeFirst()[t]) EXPECT_LT(topoPos[sim.TreeNodes()[k - 1]], topoPos[node]) << "tree " << t << " not in topological order";
            }
        }
        for (uint32_t i = 0; i < nodes; ++i) EXPECT_EQ(seen[i], 1) << "node " << i << " in no tree";
    }

    // Guards the per-node reads below: the tree tables must be sized to the node count before any lookup.
    void RequireTreesBuilt(const HydrologySimulation& sim)
    {
        const uint32_t nodes = sim.Terrain().width * sim.Terrain().height + sim.WorkingBasins().Size();
        ASSERT_EQ(sim.TreeOfNode().Size(), nodes) << "routing trees not built";
    }

    uint32_t BiggestTree(const HydrologySimulation& sim)
    {
        uint32_t best = 0;
        for (uint32_t t = 0; t < sim.TreeCount(); ++t)
            best = std::max(best, sim.TreeFirst()[t + 1] - sim.TreeFirst()[t]);
        return best;
    }

    void ExpectChainK(float relMin, float slope, float floorK, float ceil, uint32_t n, float drop)
    {
        RoutingRig rig;
        rig.SetRouting(relMin, slope, floorK, ceil, 0.07f);
        ASSERT_TRUE(rig.Init(MakeChain(n, drop))) << rig.err.AsCStr();
        const auto& k = HT::SimulationAccess::ReleaseRate(rig.sim);
        ASSERT_EQ(k.Size(), rig.sim.Terrain().width * rig.sim.Terrain().height);
        for (uint32_t i = 0; i < n; ++i)
        {
            const uint32_t c = Idx(rig.sim.Terrain(), 2, i);
            const float hand = HandRiverK(relMin, slope, floorK, ceil, DropOf(rig.sim, c, rig.sim.Downstream()[c]));
            EXPECT_NEAR(k[c], hand, 1e-5f) << "chain cell " << i;
        }
    }
}

TEST(HydrologyPipelineRouting, RiverReleaseBelowFloorClampsToFloor)
{
    // raw = 0.1 + 0.2 * 0.1 = 0.12 < floor 0.15
    ExpectChainK(0.1f, 0.2f, 0.15f, 0.6f, 4, 0.1f);
    RoutingRig rig;
    rig.SetRouting(0.1f, 0.2f, 0.15f, 0.6f, 0.07f);
    ASSERT_TRUE(rig.Init(MakeChain(4, 0.1f)));
    EXPECT_NEAR(HT::SimulationAccess::ReleaseRate(rig.sim)[Idx(rig.sim.Terrain(), 2, 1)], 0.15f, 1e-6f);
}

TEST(HydrologyPipelineRouting, RiverReleaseInRangeFollowsDrop)
{
    // raw = 0.1 + 0.2 * 1 = 0.3, inside [0.05, 0.9]
    ExpectChainK(0.1f, 0.2f, 0.05f, 0.9f, 5, 1.0f);
    RoutingRig rig;
    rig.SetRouting(0.1f, 0.2f, 0.05f, 0.9f, 0.07f);
    ASSERT_TRUE(rig.Init(MakeChain(5, 1.0f)));
    EXPECT_NEAR(HT::SimulationAccess::ReleaseRate(rig.sim)[Idx(rig.sim.Terrain(), 2, 2)], 0.3f, 1e-5f);
}

TEST(HydrologyPipelineRouting, RiverReleaseAboveCeilClampsToCeil)
{
    // raw = 0.1 + 0.2 * 5 = 1.1 > ceil 0.6
    ExpectChainK(0.1f, 0.2f, 0.05f, 0.6f, 3, 5.0f);
    RoutingRig rig;
    rig.SetRouting(0.1f, 0.2f, 0.05f, 0.6f, 0.07f);
    ASSERT_TRUE(rig.Init(MakeChain(3, 5.0f)));
    EXPECT_NEAR(HT::SimulationAccess::ReleaseRate(rig.sim)[Idx(rig.sim.Terrain(), 2, 0)], 0.6f, 1e-6f);
}

TEST(HydrologyPipelineRouting, TerminalDropIsZero)
{
    // Floor 0.05, ceil 0.9: a terminal river cell has drop 0, so k is exactly release_min (a bogus drop would move it).
    RoutingRig rig;
    rig.SetRouting(0.1f, 0.2f, 0.05f, 0.9f, 0.07f);
    ASSERT_TRUE(rig.Init(MakeChain(4, 1.0f)));
    const uint32_t last = Idx(rig.sim.Terrain(), 2, 3);
    ASSERT_EQ(rig.sim.Downstream()[last], Dia::Geometry2D::kNoCell);
    EXPECT_NEAR(HT::SimulationAccess::ReleaseRate(rig.sim)[last], 0.1f, 1e-6f);
}

TEST(HydrologyPipelineRouting, NonRiverReleaseIsHillslopeRelease)
{
    RoutingRig rig;
    rig.SetRouting(0.1f, 0.2f, 0.05f, 0.9f, 0.07f);
    HydrologyTerrain t = MakeChain(4, 1.0f);
    t.isRiver[Idx(t, 2, 1)] = 0;   // a land cell with a real downstream drop
    ASSERT_TRUE(rig.Init(t));
    const auto& k = HT::SimulationAccess::ReleaseRate(rig.sim);
    EXPECT_NEAR(k[Idx(t, 2, 1)], 0.07f, 1e-6f);
    EXPECT_NEAR(k[Idx(t, 5, 5)], 0.07f, 1e-6f);   // an off-chain sink cell
    EXPECT_NEAR(k[Idx(t, 2, 0)], 0.3f, 1e-5f);    // its river neighbour still follows the drop
}

TEST(HydrologyPipelineRouting, LiveRoutingChangeRebuildsReleaseRates)
{
    RoutingRig rig;
    rig.SetRouting(0.1f, 0.2f, 0.05f, 0.9f, 0.07f);
    ASSERT_TRUE(rig.Init(MakeChain(4, 1.0f)));
    HydrologyParameters changed = rig.params;
    changed.routingReleaseMin = 0.2f;
    changed.routingHillslopeRelease = 0.01f;
    rig.sim.RebuildParameterTables(changed);
    const auto& k = HT::SimulationAccess::ReleaseRate(rig.sim);
    EXPECT_NEAR(k[Idx(rig.sim.Terrain(), 2, 0)], 0.4f, 1e-5f);
    EXPECT_NEAR(k[Idx(rig.sim.Terrain(), 5, 5)], 0.01f, 1e-6f);
}

TEST(HydrologyPipelineRouting, ReleaseRateFunctionMatchesHandFormula)
{
    HydrologyParameters p;
    p.routingReleaseMin = 0.1f; p.routingReleaseSlope = 0.2f; p.routingReleaseFloor = 0.15f;
    p.routingReleaseCeil = 0.6f; p.routingHillslopeRelease = 0.07f;
    EXPECT_NEAR(ReleaseRate(p, true, 0.1f), 0.15f, 1e-6f);
    EXPECT_NEAR(ReleaseRate(p, true, 1.0f), 0.3f, 1e-6f);
    EXPECT_NEAR(ReleaseRate(p, true, 5.0f), 0.6f, 1e-6f);
    EXPECT_NEAR(ReleaseRate(p, true, -3.0f), 0.15f, 1e-6f);   // negative drop treated as 0
    EXPECT_NEAR(ReleaseRate(p, false, 5.0f), 0.07f, 1e-6f);
}

TEST(HydrologyPipelineRouting, EveryNodeInExactlyOneTreeInTopologicalOrder)
{
    for (const HydrologyTerrain& t : { MakeChain(6, 0.5f), MakeConfluence(), MakeBasinWithInflowAndOutflow(), MakeTwoLakesDryBasinRiver() })
    {
        RoutingRig rig;
        rig.params = MakeTestParameters(T::ShippedBiomeRegistry());
        ASSERT_TRUE(rig.Init(t)) << rig.err.AsCStr();
        ExpectPartition(rig.sim);
    }
}

TEST(HydrologyPipelineRouting, TwoIndependentChainsAreTwoTrees)
{
    RoutingRig rig;
    ASSERT_TRUE(rig.Init(MakeTwoChains()));
    ASSERT_NO_FATAL_FAILURE(RequireTreesBuilt(rig.sim));
    const HydrologyTerrain& t = rig.sim.Terrain();
    const uint32_t a = rig.sim.TreeOfNode()[Idx(t, 2, 0)], b = rig.sim.TreeOfNode()[Idx(t, 6, 0)];
    EXPECT_NE(a, b);
    for (uint32_t i = 0; i < 4; ++i)
    {
        EXPECT_EQ(rig.sim.TreeOfNode()[Idx(t, 2, i)], a);
        EXPECT_EQ(rig.sim.TreeOfNode()[Idx(t, 6, i)], b);
    }
    EXPECT_EQ(rig.sim.TreeCount(), 80u - 6u);   // 8 chain cells form 2 trees; the other 72 cells are single-node trees
    EXPECT_EQ(rig.sim.LargestTreeNodes(), 4u);
}

TEST(HydrologyPipelineRouting, ConfluenceIsOneTree)
{
    RoutingRig rig;
    const HydrologyTerrain grid = MakeConfluence();
    ASSERT_TRUE(rig.Init(grid));
    ASSERT_NO_FATAL_FAILURE(RequireTreesBuilt(rig.sim));
    const Dia::Geometry2D::HexTopology topo(grid.width, grid.height);
    const uint32_t target = Idx(grid, 4, 4);
    const uint32_t feederN = topo.NeighbourAt(target, 1), feederNW = topo.NeighbourAt(target, 2);
    const uint32_t down = topo.NeighbourAt(target, 4);
    ASSERT_EQ(rig.sim.Downstream()[feederN], target);
    ASSERT_EQ(rig.sim.Downstream()[feederNW], target);
    const uint32_t tree = rig.sim.TreeOfNode()[target];
    EXPECT_EQ(rig.sim.TreeOfNode()[feederN], tree);
    EXPECT_EQ(rig.sim.TreeOfNode()[feederNW], tree);
    EXPECT_EQ(rig.sim.TreeOfNode()[down], tree);
    EXPECT_EQ(rig.sim.TreeCount(), 80u - 3u);   // 4 cells in one tree
    EXPECT_EQ(rig.sim.LargestTreeNodes(), 4u);
}

TEST(HydrologyPipelineRouting, BasinNodeJoinsInflowAndSpillTrees)
{
    RoutingRig rig;
    ASSERT_TRUE(rig.Init(MakeBasinWithInflowAndOutflow()));
    ASSERT_NO_FATAL_FAILURE(RequireTreesBuilt(rig.sim));
    const HydrologyTerrain& t = rig.sim.Terrain();
    ASSERT_EQ(rig.sim.WorkingBasins().Size(), 1u);
    const uint32_t n = t.width * t.height;
    const uint32_t basinNode = n + 0;
    const uint32_t tree = rig.sim.TreeOfNode()[basinNode];
    EXPECT_EQ(rig.sim.TreeOfNode()[Idx(t, 1, 0)], tree) << "river inflow";
    for (uint32_t y = 1; y <= 4; ++y) EXPECT_EQ(rig.sim.TreeOfNode()[Idx(t, 1, y)], tree) << "footprint row " << y;
    EXPECT_EQ(rig.sim.TreeOfNode()[Idx(t, 1, 5)], tree) << "spill cell";
    EXPECT_EQ(rig.sim.TreeOfNode()[Idx(t, 1, 6)], tree) << "spill cell's downstream";
    EXPECT_NE(rig.sim.TreeOfNode()[Idx(t, 5, 5)], tree);
    // 1 inflow + 4 footprint + spill + its downstream + the basin node
    EXPECT_EQ(rig.sim.LargestTreeNodes(), 8u);
    EXPECT_EQ(rig.sim.TreeCount(), 81u - 8u + 1u);
}

TEST(HydrologyPipelineRouting, LargestTreeNodesMatchesBiggestTreeAndTotals)
{
    for (const HydrologyTerrain& t : { MakeChain(7, 0.5f), MakeTwoChains(), MakeBasinWithInflowAndOutflow(), MakeTwoLakesDryBasinRiver() })
    {
        RoutingRig rig;
        ASSERT_TRUE(rig.Init(t)) << rig.err.AsCStr();
        ASSERT_NO_FATAL_FAILURE(RequireTreesBuilt(rig.sim));
        EXPECT_EQ(rig.sim.LargestTreeNodes(), BiggestTree(rig.sim));
        EXPECT_EQ(rig.sim.LastTotals().largestTreeNodes, rig.sim.LargestTreeNodes());
    }
    RoutingRig rig;
    ASSERT_TRUE(rig.Init(MakeChain(7, 0.5f)));
    EXPECT_EQ(rig.sim.LargestTreeNodes(), 7u);
}

TEST(HydrologyPipelineRouting, DryBasinPitSubsumedByBasinNodeStillOneTree)
{
    // The pit steps into its own footprint (no cell edge); footprint cells, pit and basin node must still be one tree.
    RoutingRig rig;
    ASSERT_TRUE(rig.Init(MakeDryBasinCrossedBySpillDirections()));
    ASSERT_NO_FATAL_FAILURE(RequireTreesBuilt(rig.sim));
    const HydrologyTerrain& t = rig.sim.Terrain();
    ASSERT_EQ(rig.sim.WorkingBasins().Size(), 1u);
    const uint32_t tree = rig.sim.TreeOfNode()[t.width * t.height];
    for (uint32_t y = 1; y <= 6; ++y) EXPECT_EQ(rig.sim.TreeOfNode()[Idx(t, 3, y)], tree);
    EXPECT_EQ(rig.sim.TreeOfNode()[Idx(t, 3, 7)], tree) << "spill cell";
    ExpectPartition(rig.sim);
}
