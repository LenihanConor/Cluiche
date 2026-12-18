// Hydrology data Task 13: HydrologySimulation::BasinKindOf.
// MakeTwoLakesDryBasinRiver (10x8): lakes at columns x=1 and x=4 (rows 1..4), dry basin at x=8 (rows 1..4).
// MakeTinyDepressions (10x8): basins 0..2 are tiny dry depressions (dropped), basin 3 is a tiny lake (column 7, rows 1..2, kept).
#include <gtest/gtest.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestGrids.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestParams.h>

using namespace Draoi::HexWorld;
using namespace Draoi::HexWorld::Hydrology;
using Dia::Core::Containers::String256;

namespace T = Draoi::HexWorld::Testing;

namespace
{
uint32_t Cell(uint32_t x, uint32_t y) { return y * 10 + x; }

bool Init(HydrologySimulation& sim, HydrologyTerrain t)
{
    String256 err;
    const BiomeIndex land = T::B("Biome.Grassland");
    for (uint32_t c = 0; c < t.biome.Size(); ++c) t.biome[c] = land;
    return sim.Initialise(t, MakeTestParameters(T::ShippedBiomeRegistry()), T::ShippedBiomeRegistry(), err);
}
}

TEST(HydrologyFieldsBasinKind, LakeFootprintCellsAreLake)
{
    HydrologySimulation sim;
    ASSERT_TRUE(Init(sim, MakeTwoLakesDryBasinRiver()));
    for (uint32_t y = 1; y <= 4; ++y)
    {
        EXPECT_EQ(sim.BasinKindOf(Cell(1, y)), BasinKind::Lake);
        EXPECT_EQ(sim.BasinKindOf(Cell(4, y)), BasinKind::Lake);
    }
}

TEST(HydrologyFieldsBasinKind, DryBasinFootprintCellsAreDry)
{
    HydrologySimulation sim;
    ASSERT_TRUE(Init(sim, MakeTwoLakesDryBasinRiver()));
    for (uint32_t y = 1; y <= 4; ++y) EXPECT_EQ(sim.BasinKindOf(Cell(8, y)), BasinKind::Dry);
}

TEST(HydrologyFieldsBasinKind, NonBasinCellsAreNone)
{
    HydrologySimulation sim;
    ASSERT_TRUE(Init(sim, MakeTwoLakesDryBasinRiver()));
    EXPECT_EQ(sim.BasinKindOf(Cell(0, 0)), BasinKind::None);
    EXPECT_EQ(sim.BasinKindOf(Cell(1, 5)), BasinKind::None);   // spill cell of lake 0, outside the footprint
    EXPECT_EQ(sim.BasinKindOf(Cell(8, 5)), BasinKind::None);   // spill cell of the dry basin
    EXPECT_EQ(sim.BasinKindOf(Cell(6, 6)), BasinKind::None);
}

TEST(HydrologyFieldsBasinKind, DroppedTinyDepressionCellsAreNoneButTinyLakeIsLake)
{
    HydrologySimulation sim;
    ASSERT_TRUE(Init(sim, MakeTinyDepressions()));
    ASSERT_EQ(sim.DroppedBasinCount(), 2u);
    EXPECT_EQ(sim.BasinKindOf(Cell(1, 1)), BasinKind::None);   // dropped (basin 0)
    EXPECT_EQ(sim.BasinKindOf(Cell(3, 3)), BasinKind::None);   // dropped (basin 1)
    EXPECT_EQ(sim.BasinKindOf(Cell(5, 2)), BasinKind::Dry);    // kept real dry basin (basin 2)
    EXPECT_EQ(sim.BasinKindOf(Cell(7, 1)), BasinKind::Lake);   // tiny lake is never dropped
}

TEST(HydrologyFieldsBasinKind, LakesOnlyWorldGivesLakeOrNone)
{
    HydrologySimulation sim;
    ASSERT_TRUE(Init(sim, MakeLakesOnlyWorld()));
    uint32_t lakes = 0;
    for (uint32_t c = 0; c < 80; ++c)
    {
        const BasinKind k = sim.BasinKindOf(c);
        EXPECT_NE(k, BasinKind::Dry);
        if (k == BasinKind::Lake) ++lakes;
    }
    EXPECT_EQ(lakes, 8u);
}

TEST(HydrologyFieldsBasinKind, OutOfRangeAndUninitialisedAreNone)
{
    HydrologySimulation fresh;
    EXPECT_EQ(fresh.BasinKindOf(0), BasinKind::None);
    EXPECT_EQ(fresh.BasinKindOf(0xFFFFFFFFu), BasinKind::None);

    HydrologySimulation sim;
    ASSERT_TRUE(Init(sim, MakeTwoLakesDryBasinRiver()));
    EXPECT_EQ(sim.BasinKindOf(80), BasinKind::None);
    EXPECT_EQ(sim.BasinKindOf(0xFFFFFFFFu), BasinKind::None);
}
