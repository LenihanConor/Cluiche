// A4 Weather Feature 6 (presets-and-regression.plan.md): weather preset application.
#include <gtest/gtest.h>

#include <DraoiHexWorldWeather/InlandDirection.h>
#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DiaPathfinding/GridSearch.h>
#include <DiaPathfinding/HexNeighbours.h>

#include <vector>

// ---- InlandDirection block (Row 6) ----
namespace
{
    using Dia::Geometry2D::HexTopology;
    using Draoi::HexWorld::Weather::InlandKind;
    using Draoi::HexWorld::Weather::ResolveInlandDirectionFromWater;
    using Draoi::HexWorld::Weather::ResolveInlandDirection;

    // Water at the cell neighbouring `centre` in direction `waterDir`.
    bool ResolveSingleWater(const HexTopology& topo, uint32_t centre, uint32_t waterDir, InlandKind kind, uint8_t& out)
    {
        std::vector<uint8_t> water(topo.CellCount(), 0);
        water[topo.NeighbourAt(centre, waterDir)] = 1;
        return ResolveInlandDirectionFromWater(topo, water.data(), &centre, 1, kind, out);
    }
}

TEST(InlandDirection, SingleWaterNeighbourPointsAwayFromIt)
{
    const HexTopology topo(3, 3);
    const uint32_t centre = topo.ToIndex({ 1, 1 });
    for (uint32_t d = 0; d < 6; ++d)
    {
        uint8_t inland = 99, seaward = 99;
        ASSERT_TRUE(ResolveSingleWater(topo, centre, d, InlandKind::Inland, inland));
        ASSERT_TRUE(ResolveSingleWater(topo, centre, d, InlandKind::Seaward, seaward));
        EXPECT_EQ(inland, (d + 3) % 6) << d;
        EXPECT_EQ(seaward, d) << d;
    }
}

TEST(InlandDirection, SameOnScreenDirectionOnOddAndEvenColumns)
{
    const HexTopology topo(5, 5);
    for (uint32_t d = 0; d < 6; ++d)
    {
        uint8_t odd = 99, even = 99;
        ASSERT_TRUE(ResolveSingleWater(topo, topo.ToIndex({ 1, 2 }), d, InlandKind::Inland, odd));
        ASSERT_TRUE(ResolveSingleWater(topo, topo.ToIndex({ 2, 2 }), d, InlandKind::Inland, even));
        EXPECT_EQ(odd, (d + 3) % 6) << d;
        EXPECT_EQ(even, (d + 3) % 6) << d;
    }
}

TEST(InlandDirection, OceanOnWestColumnGivesEastInlandWestSeaward)
{
    const HexTopology topo(6, 4);
    std::vector<uint8_t> water(topo.CellCount(), 0);
    std::vector<uint32_t> selector;
    for (int y = 0; y < 4; ++y)
    {
        water[topo.ToIndex({ 0, y })] = 1;
        // Interior rows only: top/bottom rows lose NE/SE neighbours off-grid, which would add a vertical component.
        if (y >= 1 && y <= 2) { for (int x = 2; x < 6; ++x) { selector.push_back(topo.ToIndex({ x, y })); } }
    }
    uint8_t inland = 99, seaward = 99;
    ASSERT_TRUE(ResolveInlandDirectionFromWater(topo, water.data(), selector.data(),
                                                static_cast<uint32_t>(selector.size()), InlandKind::Inland, inland));
    ASSERT_TRUE(ResolveInlandDirectionFromWater(topo, water.data(), selector.data(),
                                                static_cast<uint32_t>(selector.size()), InlandKind::Seaward, seaward));
    // Due east / due west is a snap tie; first selector cell is column 2 (even), row 1: east -> 5, west -> 3.
    EXPECT_EQ(inland, 5);
    EXPECT_EQ(seaward, 3);
}

TEST(InlandDirection, OddFirstColumnBreaksEastWestTiesToTheOddValues)
{
    const HexTopology topo(6, 4);
    std::vector<uint8_t> water(topo.CellCount(), 0);
    std::vector<uint32_t> selector;
    for (int y = 0; y < 4; ++y)
    {
        water[topo.ToIndex({ 0, y })] = 1;
        // Interior rows, an even number of columns (1..4), so the odd/even offsets cancel exactly.
        if (y >= 1 && y <= 2) { for (int x = 1; x < 5; ++x) { selector.push_back(topo.ToIndex({ x, y })); } }
    }
    uint8_t inland = 99, seaward = 99;
    ASSERT_TRUE(ResolveInlandDirectionFromWater(topo, water.data(), selector.data(),
                                                static_cast<uint32_t>(selector.size()), InlandKind::Inland, inland));
    ASSERT_TRUE(ResolveInlandDirectionFromWater(topo, water.data(), selector.data(),
                                                static_cast<uint32_t>(selector.size()), InlandKind::Seaward, seaward));
    EXPECT_EQ(inland, 0);
    EXPECT_EQ(seaward, 2);
}

TEST(InlandDirection, OppositeWaterNeighboursCancelToNoDirection)
{
    const HexTopology topo(5, 5);
    const uint32_t centre = topo.ToIndex({ 2, 2 });
    for (uint32_t d = 0; d < 3; ++d)
    {
        std::vector<uint8_t> water(topo.CellCount(), 0);
        water[topo.NeighbourAt(centre, d)] = 1;
        water[topo.NeighbourAt(centre, d + 3)] = 1;
        uint8_t out = 77;
        EXPECT_FALSE(ResolveInlandDirectionFromWater(topo, water.data(), &centre, 1, InlandKind::Inland, out)) << d;
        EXPECT_FALSE(ResolveInlandDirectionFromWater(topo, water.data(), &centre, 1, InlandKind::Seaward, out)) << d;
        EXPECT_EQ(out, 77);
    }
}

TEST(InlandDirection, AllWaterOrNoWaterIsNoDirection)
{
    const HexTopology topo(4, 4);
    std::vector<uint32_t> all;
    for (uint32_t c = 0; c < topo.CellCount(); ++c) { all.push_back(c); }
    uint8_t out = 77;
    std::vector<uint8_t> none(topo.CellCount(), 0), full(topo.CellCount(), 1);
    for (InlandKind kind : { InlandKind::Inland, InlandKind::Seaward })
    {
        EXPECT_FALSE(ResolveInlandDirectionFromWater(topo, none.data(), all.data(), 16, kind, out));
        EXPECT_FALSE(ResolveInlandDirectionFromWater(topo, full.data(), all.data(), 16, kind, out));
    }
}

TEST(InlandDirection, EmptySelectorIsNoDirection)
{
    const HexTopology topo(3, 3);
    std::vector<uint8_t> water(topo.CellCount(), 0);
    water[0] = 1;
    uint8_t out = 77;
    EXPECT_FALSE(ResolveInlandDirectionFromWater(topo, water.data(), nullptr, 0, InlandKind::Inland, out));
}

TEST(InlandDirection, GridEdgeNeighboursContributeNothing)
{
    // Selector cell in the corner: only in-grid neighbours count, no out-of-range reads.
    const HexTopology topo(3, 3);
    std::vector<uint8_t> water(topo.CellCount(), 0);
    water[topo.ToIndex({ 2, 2 })] = 1;
    const uint32_t corner = topo.ToIndex({ 0, 0 });
    uint8_t out = 99;
    EXPECT_TRUE(ResolveInlandDirectionFromWater(topo, water.data(), &corner, 1, InlandKind::Inland, out));
    EXPECT_LT(out, 6);
}

TEST(InlandDirection, UsesMultiSourceStepsDistanceFromCornerWater)
{
    const HexTopology topo(7, 7);
    std::vector<uint8_t> water(topo.CellCount(), 0);
    water[topo.ToIndex({ 0, 0 })] = 1;
    std::vector<uint32_t> selector;
    for (uint32_t c = 0; c < topo.CellCount(); ++c) { selector.push_back(c); }

    // Reference distance field from the shared helper.
    std::vector<Dia::Pathfinding::StepSeed> seeds{ { topo.ToIndex({ 0, 0 }), 0u, 0u } };
    std::vector<uint32_t> steps(topo.CellCount(), Dia::Pathfinding::kUnreached);
    const Dia::Pathfinding::HexNeighbours graph(topo);
    Dia::Pathfinding::GridSearchScratch scratch;
    Dia::Pathfinding::MultiSourceSteps(graph, seeds.data(), 1, [](uint32_t) { return true; },
                                       topo.CellCount(), steps.data(), nullptr, scratch);

    uint8_t viaHelper = 99, viaMask = 98;
    ASSERT_TRUE(ResolveInlandDirection(topo, steps.data(), selector.data(), topo.CellCount(), InlandKind::Inland, viaHelper));
    ASSERT_TRUE(ResolveInlandDirectionFromWater(topo, water.data(), selector.data(), topo.CellCount(), InlandKind::Inland, viaMask));
    EXPECT_EQ(viaHelper, viaMask);
    // Water in the north-west corner: inland is toward the south-east half-plane (SE = 5 or S = 4).
    EXPECT_TRUE(viaMask == 5 || viaMask == 4) << int(viaMask);
}

TEST(InlandDirection, UnreachedCellsContributeNothing)
{
    const HexTopology topo(3, 3);
    std::vector<uint32_t> dist(topo.CellCount(), Dia::Pathfinding::kUnreached);
    const uint32_t centre = topo.ToIndex({ 1, 1 });
    uint8_t out = 77;
    EXPECT_FALSE(ResolveInlandDirection(topo, dist.data(), &centre, 1, InlandKind::Inland, out));
}
// ---- end InlandDirection block ----

// Feature 6 tests added in later tasks
