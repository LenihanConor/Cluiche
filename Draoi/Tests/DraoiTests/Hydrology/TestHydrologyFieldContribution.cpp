// Hydrology data Task 14: RegisterHydrologyFields (slot hydro).
// Grid: MakeTwoLakesDryBasinRiver (10x8), lakes at x=1 and x=4 (rows 1..4), dry basin at x=8 (rows 1..4).
// Expected values are written by hand: the test sets known committed values at known cells through the (const_cast) fields.
#include <gtest/gtest.h>
#include <DraoiHexWorld/BiomeFieldContribution.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorld/WorldCellFields.h>
#include <DraoiHexWorldHydrology/HydrologyFieldContribution.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestGrids.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestParams.h>

using namespace Draoi::HexWorld;
using namespace Draoi::HexWorld::Hydrology;
using Dia::Core::StringCRC;
using Dia::Core::Containers::String256;

namespace T = Draoi::HexWorld::Testing;

namespace
{
constexpr uint32_t kCells = 80;
uint32_t CellAt(uint32_t x, uint32_t y) { return y * 10 + x; }
StringCRC Slot() { return StringCRC("hydro"); }

const char* const kFloatFields[] = { "surface_water", "soil_moisture", "ground_water", "river_flow", "open_water",
                                     "ice", "glacier", "passability", "basin_kind", "flooded" };

bool Init(HydrologySimulation& sim, HydrologyTerrain t)
{
    String256 err;
    const BiomeIndex land = T::B("Biome.Grassland");
    for (uint32_t c = 0; c < t.biome.Size(); ++c) t.biome[c] = land;
    return sim.Initialise(t, MakeTestParameters(T::ShippedBiomeRegistry()), T::ShippedBiomeRegistry(), err);
}

HydrologyFields& Mut(HydrologySimulation& sim) { return const_cast<HydrologyFields&>(sim.Fields()); }

void SetKnown(HydrologySimulation& sim)
{
    HydrologyFields& f = Mut(sim);
    f.surfaceWater[CellAt(6, 6)] = 0.25f;
    f.soilMoisture[CellAt(6, 6)] = 0.5f;
    f.groundWater[CellAt(6, 6)]  = 0.75f;
    f.riverFlow[CellAt(6, 6)]    = 12.5f;
    f.openWater[CellAt(6, 6)]    = 0.125f;
    f.ice[CellAt(6, 6)]          = 0.375f;
    f.glacier[CellAt(6, 6)]      = 2.0f;
    f.passability[CellAt(6, 6)]  = static_cast<uint8_t>(Passability::Fordable);   // 2
    f.flooded[CellAt(6, 6)]      = 1;
    f.surfaceWater[CellAt(0, 0)] = 0.0625f;
    f.flooded[CellAt(0, 0)]      = 0;
}
}

TEST(HydrologyFieldsContribution, EveryFieldIsRegistered)
{
    HydrologySimulation sim;
    ASSERT_TRUE(Init(sim, MakeTwoLakesDryBasinRiver()));
    HydrologyFieldSource src(&sim);
    WorldCellFields fields;
    RegisterHydrologyFields(fields, src);
    for (const char* f : kFloatFields) EXPECT_TRUE(fields.Has(Slot(), StringCRC(f))) << f;
    EXPECT_FALSE(fields.Has(Slot(), StringCRC("nonsense")));
}

TEST(HydrologyFieldsContribution, ReadsKnownValuesAtCursor)
{
    HydrologySimulation sim;
    ASSERT_TRUE(Init(sim, MakeTwoLakesDryBasinRiver()));
    SetKnown(sim);
    HydrologyFieldSource src(&sim);
    WorldCellFields fields;
    RegisterHydrologyFields(fields, src);

    fields.SetCell(CellAt(6, 6));
    EXPECT_EQ(fields.GetFloat(Slot(), StringCRC("surface_water")), 0.25f);
    EXPECT_EQ(fields.GetFloat(Slot(), StringCRC("soil_moisture")), 0.5f);
    EXPECT_EQ(fields.GetFloat(Slot(), StringCRC("ground_water")), 0.75f);
    EXPECT_EQ(fields.GetFloat(Slot(), StringCRC("river_flow")), 12.5f);
    EXPECT_EQ(fields.GetFloat(Slot(), StringCRC("open_water")), 0.125f);
    EXPECT_EQ(fields.GetFloat(Slot(), StringCRC("ice")), 0.375f);
    EXPECT_EQ(fields.GetFloat(Slot(), StringCRC("glacier")), 2.0f);
    EXPECT_EQ(fields.GetFloat(Slot(), StringCRC("passability")), 2.0f);
    EXPECT_EQ(fields.GetFloat(Slot(), StringCRC("flooded")), 1.0f);
    EXPECT_TRUE(fields.GetBool(Slot(), StringCRC("flooded")));

    fields.SetCell(CellAt(0, 0));
    EXPECT_EQ(fields.GetFloat(Slot(), StringCRC("surface_water")), 0.0625f);
    EXPECT_EQ(fields.GetFloat(Slot(), StringCRC("flooded")), 0.0f);
    EXPECT_FALSE(fields.GetBool(Slot(), StringCRC("flooded")));
}

TEST(HydrologyFieldsContribution, BasinKindReadsNoneLakeDry)
{
    HydrologySimulation sim;
    ASSERT_TRUE(Init(sim, MakeTwoLakesDryBasinRiver()));
    HydrologyFieldSource src(&sim);
    WorldCellFields fields;
    RegisterHydrologyFields(fields, src);
    fields.SetCell(CellAt(1, 2));  EXPECT_EQ(fields.GetFloat(Slot(), StringCRC("basin_kind")), 1.0f);
    fields.SetCell(CellAt(8, 2));  EXPECT_EQ(fields.GetFloat(Slot(), StringCRC("basin_kind")), 2.0f);
    fields.SetCell(CellAt(0, 0));  EXPECT_EQ(fields.GetFloat(Slot(), StringCRC("basin_kind")), 0.0f);
    EXPECT_TRUE(!fields.GetBool(Slot(), StringCRC("basin_kind")));
}

TEST(HydrologyFieldsContribution, BasinKindDroppedDepressionIsNone)
{
    HydrologySimulation sim;
    ASSERT_TRUE(Init(sim, MakeTinyDepressions()));
    HydrologyFieldSource src(&sim);
    WorldCellFields fields;
    RegisterHydrologyFields(fields, src);
    fields.SetCell(CellAt(1, 1));  EXPECT_EQ(fields.GetFloat(Slot(), StringCRC("basin_kind")), 0.0f);   // dropped
    fields.SetCell(CellAt(5, 2));  EXPECT_EQ(fields.GetFloat(Slot(), StringCRC("basin_kind")), 2.0f);   // kept dry
    fields.SetCell(CellAt(7, 1));  EXPECT_EQ(fields.GetFloat(Slot(), StringCRC("basin_kind")), 1.0f);   // tiny lake
}

TEST(HydrologyFieldsContribution, BasinKindLakesOnlyWorldNeverDry)
{
    HydrologySimulation sim;
    ASSERT_TRUE(Init(sim, MakeLakesOnlyWorld()));
    HydrologyFieldSource src(&sim);
    WorldCellFields fields;
    RegisterHydrologyFields(fields, src);
    uint32_t lakes = 0;
    for (uint32_t c = 0; c < kCells; ++c)
    {
        fields.SetCell(c);
        const float k = fields.GetFloat(Slot(), StringCRC("basin_kind"));
        EXPECT_TRUE(k == 0.0f || k == 1.0f);
        if (k == 1.0f) ++lakes;
    }
    EXPECT_EQ(lakes, 8u);
}

TEST(HydrologyFieldsContribution, ReRegisterAfterClearGivesSameValues)
{
    HydrologySimulation sim;
    ASSERT_TRUE(Init(sim, MakeTwoLakesDryBasinRiver()));
    SetKnown(sim);
    HydrologyFieldSource src(&sim);
    WorldCellFields fields;
    RegisterHydrologyFields(fields, src);
    fields.Clear();
    EXPECT_FALSE(fields.Has(Slot(), StringCRC("river_flow")));
    RegisterHydrologyFields(fields, src);
    fields.SetCell(CellAt(6, 6));
    EXPECT_EQ(fields.GetFloat(Slot(), StringCRC("river_flow")), 12.5f);
    EXPECT_TRUE(fields.GetBool(Slot(), StringCRC("flooded")));
    fields.SetCell(CellAt(1, 2));
    EXPECT_EQ(fields.GetFloat(Slot(), StringCRC("basin_kind")), 1.0f);
}

TEST(HydrologyFieldsContribution, UninitialisedSimReadsZero)
{
    HydrologySimulation sim;
    HydrologyFieldSource src(&sim);
    WorldCellFields fields;
    RegisterHydrologyFields(fields, src);
    for (const char* f : kFloatFields)
    {
        ASSERT_TRUE(fields.Has(Slot(), StringCRC(f))) << f;
        fields.SetCell(3);
        EXPECT_EQ(fields.GetFloat(Slot(), StringCRC(f)), 0.0f) << f;
        EXPECT_FALSE(fields.GetBool(Slot(), StringCRC(f))) << f;
    }
}

TEST(HydrologyFieldsContribution, NullSimAndOutOfRangeCellReadZero)
{
    HydrologyFieldSource nullSrc;
    WorldCellFields a;
    RegisterHydrologyFields(a, nullSrc);
    a.SetCell(0);
    EXPECT_EQ(a.GetFloat(Slot(), StringCRC("river_flow")), 0.0f);

    HydrologySimulation sim;
    ASSERT_TRUE(Init(sim, MakeTwoLakesDryBasinRiver()));
    HydrologyFieldSource src(&sim);
    WorldCellFields b;
    RegisterHydrologyFields(b, src);
    b.SetCell(kCells + 5);
    for (const char* f : kFloatFields) EXPECT_EQ(b.GetFloat(Slot(), StringCRC(f)), 0.0f) << f;
}

TEST(HydrologyFieldsContribution, NoCollisionWithBiomeSlot)
{
    HydrologySimulation sim;
    ASSERT_TRUE(Init(sim, MakeTwoLakesDryBasinRiver()));
    HydrologyFieldSource hsrc(&sim);
    WorldStructure world;
    world.Resize(GridDimensions{10, 8});
    BiomeFieldSource bsrc(T::ShippedBiomeRegistry(), world);
    WorldCellFields fields;
    RegisterBiomeFields(fields, bsrc);
    RegisterHydrologyFields(fields, hsrc);
    EXPECT_TRUE(fields.Has(StringCRC("biome"), StringCRC("index")));
    for (const char* f : kFloatFields) EXPECT_FALSE(fields.Has(StringCRC("biome"), StringCRC(f))) << f;
    EXPECT_FALSE(fields.Has(Slot(), StringCRC("index")));
}
