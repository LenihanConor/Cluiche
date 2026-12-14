// Hydrology Feature 1 task 2: data types, Resize, IsConsistent, saved lists.
#include <gtest/gtest.h>
#include <DraoiHexWorldHydrology/HydrologyTypes.h>

#include <cstring>
#include <string>
#include <type_traits>

using namespace Draoi::HexWorld;
using namespace Draoi::HexWorld::Hydrology;

static_assert(static_cast<int>(Passability::Dry) == 0 && static_cast<int>(Passability::Wet) == 1 &&
              static_cast<int>(Passability::Fordable) == 2 && static_cast<int>(Passability::Deep) == 3 &&
              static_cast<int>(Passability::Frozen) == 4, "Passability values");
static_assert(static_cast<int>(RiverState::Dry) == 0 && static_cast<int>(RiverState::Low) == 1 &&
              static_cast<int>(RiverState::Normal) == 2 && static_cast<int>(RiverState::Flood) == 3 &&
              static_cast<int>(RiverState::Frozen) == 4, "RiverState values");

namespace
{
template <class T> void FillOnes(Dia::Core::Containers::DynamicArray<T>& a) { for (uint32_t i = 0; i < a.Size(); ++i) a[i] = T(1); }
template <class T> bool AllZeroOfSize(const Dia::Core::Containers::DynamicArray<T>& a, uint32_t n)
{
    if (a.Size() != n) return false;
    for (uint32_t i = 0; i < n; ++i) if (a[i] != T(0)) return false;
    return true;
}

template <class F> void ForEachFieldArray(HydrologyFields& f, F&& fn)
{
    fn(f.surfaceWater); fn(f.soilMoisture); fn(f.groundWater); fn(f.riverStore); fn(f.riverFlow); fn(f.meanFlow);
    fn(f.ice); fn(f.glacier); fn(f.openWater);
    fn(f.inundatedWeeks); fn(f.exposedWeeks); fn(f.snowYears); fn(f.lowFlowWeeks); fn(f.glacierWeeks); fn(f.glacierFreeWeeks);
    fn(f.glacierEligible); fn(f.flooded); fn(f.passability);
}

struct SizeCheck
{
    uint32_t n; bool ok = true;
    template <class T> void operator()(const Dia::Core::Containers::DynamicArray<T>& a) { ok = ok && AllZeroOfSize(a, n); }
};
struct Filler { template <class T> void operator()(Dia::Core::Containers::DynamicArray<T>& a) { FillOnes(a); } };

template <class T> void Fix(Dia::Core::Containers::DynamicArray<T>& a, uint32_t n) { a.RemoveAll(); a.Reserve(n + 8); for (uint32_t i = 0; i < n; ++i) a.Add(T()); }

constexpr uint32_t kW = 4, kH = 3, kN = kW * kH;

HydrologyTerrain MakeTerrain()
{
    HydrologyTerrain t;
    t.width = kW; t.height = kH;
    Fix(t.elevation, kN); Fix(t.bedElevation, kN); Fix(t.flowDirection, kN); Fix(t.waterSource, kN);
    Fix(t.isRiver, kN); Fix(t.isProtected, kN); Fix(t.terrainType, kN); Fix(t.soilDepthMult, kN); Fix(t.biome, kN); Fix(t.flowAccumulation, kN);
    t.basinCells.Reserve(8); t.basins.Reserve(8);
    t.basinCells.Add(0); t.basinCells.Add(1); t.basinCells.Add(2);
    BasinRecord r{}; r.firstCell = 0; r.cellCount = 3;
    t.basins.Add(r);
    return t;
}
}

TEST(HydrologyTypes, ResizeZeroFillsEveryField)
{
    HydrologyFields f;
    f.Resize(7);
    SizeCheck c{7};
    ForEachFieldArray(f, c);
    EXPECT_TRUE(c.ok);
}

TEST(HydrologyTypes, SmallerSecondResizeLeavesNoStaleValues)
{
    HydrologyFields f;
    f.Resize(9);
    Filler fill;
    ForEachFieldArray(f, fill);
    f.Resize(3);
    SizeCheck c{3};
    ForEachFieldArray(f, c);
    EXPECT_TRUE(c.ok);
    f.Resize(0);
    SizeCheck z{0};
    ForEachFieldArray(f, z);
    EXPECT_TRUE(z.ok);
}

TEST(HydrologyTypes, BasinStateResizeOneEntryPerBasin)
{
    BasinState b;
    b.Resize(5);
    EXPECT_TRUE(AllZeroOfSize(b.volume, 5));
    EXPECT_TRUE(AllZeroOfSize(b.iceFraction, 5));
    EXPECT_TRUE(AllZeroOfSize(b.level, 5));
}

TEST(HydrologyTypes, BasinStateSmallerResizeLeavesNoStaleValues)
{
    BasinState b;
    b.Resize(6);
    FillOnes(b.volume); FillOnes(b.iceFraction); FillOnes(b.level);
    b.Resize(2);
    EXPECT_TRUE(AllZeroOfSize(b.volume, 2));
    EXPECT_TRUE(AllZeroOfSize(b.iceFraction, 2));
    EXPECT_TRUE(AllZeroOfSize(b.level, 2));
}

TEST(HydrologyTypes, ConsistentTerrainIsConsistent)
{
    EXPECT_TRUE(MakeTerrain().IsConsistent());
}

TEST(HydrologyTypes, EmptyBasinsStillConsistent)
{
    HydrologyTerrain t = MakeTerrain();
    t.basins.RemoveAll(); t.basinCells.RemoveAll();
    EXPECT_TRUE(t.IsConsistent());
}

#define WRONG_LENGTH_CASE(NAME, FIELD)                       \
    TEST(HydrologyTypes, WrongLength_##NAME)                 \
    {                                                        \
        HydrologyTerrain t = MakeTerrain();                  \
        t.FIELD.Add(std::decay_t<decltype(t.FIELD[0])>());               \
        EXPECT_FALSE(t.IsConsistent());                      \
        HydrologyTerrain s = MakeTerrain();                  \
        s.FIELD.RemoveAll();                                 \
        EXPECT_FALSE(s.IsConsistent());                      \
    }

WRONG_LENGTH_CASE(Elevation, elevation)
WRONG_LENGTH_CASE(BedElevation, bedElevation)
WRONG_LENGTH_CASE(FlowDirection, flowDirection)
WRONG_LENGTH_CASE(WaterSource, waterSource)
WRONG_LENGTH_CASE(IsRiver, isRiver)
WRONG_LENGTH_CASE(IsProtected, isProtected)
WRONG_LENGTH_CASE(TerrainType, terrainType)
WRONG_LENGTH_CASE(SoilDepthMult, soilDepthMult)
WRONG_LENGTH_CASE(Biome, biome)
WRONG_LENGTH_CASE(FlowAccumulation, flowAccumulation)

TEST(HydrologyTypes, ZeroAreaIsInconsistent)
{
    HydrologyTerrain t = MakeTerrain();
    t.width = 0;
    EXPECT_FALSE(t.IsConsistent());
    HydrologyTerrain u = MakeTerrain();
    u.height = 0;
    EXPECT_FALSE(u.IsConsistent());
    HydrologyTerrain e;
    EXPECT_FALSE(e.IsConsistent());
}

TEST(HydrologyTypes, BasinRangePastBasinCellsIsInconsistent)
{
    HydrologyTerrain t = MakeTerrain();
    t.basins[0].cellCount = 4;   // basinCells holds 3
    EXPECT_FALSE(t.IsConsistent());
    HydrologyTerrain u = MakeTerrain();
    u.basins[0].firstCell = 2; u.basins[0].cellCount = 2;
    EXPECT_FALSE(u.IsConsistent());
    HydrologyTerrain ok = MakeTerrain();
    ok.basins[0].firstCell = 1; ok.basins[0].cellCount = 2;   // ends exactly at the end
    EXPECT_TRUE(ok.IsConsistent());
}

TEST(HydrologyTypes, BasinRangeOverflowIsInconsistent)
{
    HydrologyTerrain t = MakeTerrain();
    t.basins[0].firstCell = 0xFFFFFFFFu; t.basins[0].cellCount = 2;   // wraps in 32-bit
    EXPECT_FALSE(t.IsConsistent());
}

TEST(HydrologyTypes, SavedCellFieldsExactList)
{
    static const char* const expected[] = {
        "surface_water", "soil_moisture", "ground_water", "river_store", "river_flow", "mean_flow", "ice", "glacier",
        "inundated_weeks", "exposed_weeks", "snow_years", "low_flow_weeks", "glacier_weeks", "glacier_free_weeks",
        "glacier_eligible", "flooded" };
    static const SavedKind kinds[] = {
        SavedKind::F32, SavedKind::F32, SavedKind::F32, SavedKind::F32, SavedKind::F32, SavedKind::F32, SavedKind::F32, SavedKind::F32,
        SavedKind::U16, SavedKind::U16, SavedKind::U16, SavedKind::U16, SavedKind::U16, SavedKind::U16,
        SavedKind::U8, SavedKind::U8 };
    ASSERT_EQ(16u, kSavedCellFieldCount);
    for (uint32_t i = 0; i < 16; ++i)
    {
        EXPECT_STREQ(expected[i], kSavedCellFields[i].name) << i;
        EXPECT_EQ(kinds[i], kSavedCellFields[i].kind) << i;
        EXPECT_EQ(SavedScope::PerCell, kSavedCellFields[i].scope) << i;
    }
}

TEST(HydrologyTypes, SavedBasinFieldsExactList)
{
    ASSERT_EQ(2u, kSavedBasinFieldCount);
    EXPECT_STREQ("volume", kSavedBasinFields[0].name);
    EXPECT_STREQ("ice_fraction", kSavedBasinFields[1].name);
    for (uint32_t i = 0; i < 2; ++i)
    {
        EXPECT_EQ(SavedKind::F32, kSavedBasinFields[i].kind);
        EXPECT_EQ(SavedScope::PerBasin, kSavedBasinFields[i].scope);
    }
}

TEST(HydrologyTypes, SavedListsExcludeDerivedAndBiome)
{
    const char* banned[] = { "open_water", "passability", "level", "biome" };
    for (const char* b : banned)
    {
        for (uint32_t i = 0; i < kSavedCellFieldCount; ++i) EXPECT_STRNE(b, kSavedCellFields[i].name);
        for (uint32_t i = 0; i < kSavedBasinFieldCount; ++i) EXPECT_STRNE(b, kSavedBasinFields[i].name);
    }
}
