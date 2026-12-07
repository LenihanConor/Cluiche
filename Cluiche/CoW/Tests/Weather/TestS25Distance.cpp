// Weather testbed Distance tests (Feature 2).
#include <gtest/gtest.h>

#include <DiaGeometry2D/Grid/HexTopology.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedDistance.h>

#include <algorithm>
#include <cstdint>

using namespace CoW::WeatherTestbed;
namespace HWW = Draoi::HexWorld::Weather;
using Draoi::HexWorld::WaterSource;
using Dia::Core::Containers::DynamicArray;

namespace
{
HWW::WeatherTerrain MakeTerrain(uint32_t w, uint32_t h)
{
    HWW::WeatherTerrain t;
    t.width = w;
    t.height = h;
    const uint32_t n = w * h;
    t.elevation.Reserve(n);
    t.latitude.Reserve(n);
    t.waterSource.Reserve(n);
    t.biome.Reserve(n);
    for (uint32_t i = 0; i < n; ++i)
    {
        t.elevation.Add(0.5f);
        t.latitude.Add(0.5f);
        t.waterSource.Add(WaterSource::None);
        t.biome.Add(Draoi::HexWorld::BiomeIndex());
    }
    return t;
}

void SetWater(HWW::WeatherTerrain& t, uint32_t x, uint32_t y, WaterSource s) { t.waterSource[y * t.width + x] = s; }

uint32_t At(const DynamicArray<uint32_t>& d, uint32_t w, uint32_t x, uint32_t y) { return d[y * w + x]; }

// Independent reference: minimum cube-coordinate distance to any source cell.
uint32_t ReferenceDistance(uint32_t w, uint32_t h, uint32_t cell, const bool* isSource)
{
    Dia::Geometry2D::HexTopology topo(static_cast<int>(w), static_cast<int>(h));
    uint32_t best = kUnreachable;
    for (uint32_t s = 0; s < w * h; ++s)
        if (isSource[s]) best = std::min(best, Dia::Geometry2D::HexTopology::Distance(topo.ToCoord(cell), topo.ToCoord(s)));
    return best;
}
}  // namespace

TEST(WeatherDistance, OddColumnSourceExactDistances)
{
    HWW::WeatherTerrain t = MakeTerrain(7, 6);
    SetWater(t, 3, 2, WaterSource::Ocean);
    DynamicArray<uint32_t> d;
    ASSERT_TRUE(ComputeDistance(t, SourcePredicate::OceanOnly, d));
    ASSERT_EQ(d.Size(), 42u);
    EXPECT_EQ(At(d, 7, 3, 2), 0u);
    // Odd column: neighbours at (2,2),(2,3),(4,2),(4,3),(3,1),(3,3).
    EXPECT_EQ(At(d, 7, 2, 2), 1u);
    EXPECT_EQ(At(d, 7, 2, 3), 1u);
    EXPECT_EQ(At(d, 7, 4, 2), 1u);
    EXPECT_EQ(At(d, 7, 4, 3), 1u);
    EXPECT_EQ(At(d, 7, 3, 1), 1u);
    EXPECT_EQ(At(d, 7, 3, 3), 1u);
    // Not neighbours of an odd-column cell.
    EXPECT_EQ(At(d, 7, 2, 1), 2u);
    EXPECT_EQ(At(d, 7, 4, 1), 2u);
    EXPECT_EQ(At(d, 7, 0, 2), 3u);
}

TEST(WeatherDistance, EvenColumnSourceExactDistances)
{
    HWW::WeatherTerrain t = MakeTerrain(7, 6);
    SetWater(t, 2, 2, WaterSource::Ocean);
    DynamicArray<uint32_t> d;
    ASSERT_TRUE(ComputeDistance(t, SourcePredicate::OceanOnly, d));
    EXPECT_EQ(At(d, 7, 2, 2), 0u);
    // Even column: neighbours at (1,1),(1,2),(3,1),(3,2),(2,1),(2,3).
    EXPECT_EQ(At(d, 7, 1, 1), 1u);
    EXPECT_EQ(At(d, 7, 1, 2), 1u);
    EXPECT_EQ(At(d, 7, 3, 1), 1u);
    EXPECT_EQ(At(d, 7, 3, 2), 1u);
    EXPECT_EQ(At(d, 7, 2, 1), 1u);
    EXPECT_EQ(At(d, 7, 2, 3), 1u);
    EXPECT_EQ(At(d, 7, 3, 3), 2u);
    EXPECT_EQ(At(d, 7, 1, 3), 2u);
    EXPECT_EQ(At(d, 7, 4, 2), 2u);
}

TEST(WeatherDistance, MatchesReferenceOnAllCellsForBothParities)
{
    for (uint32_t srcX = 2; srcX <= 3; ++srcX)
    {
        HWW::WeatherTerrain t = MakeTerrain(8, 7);
        SetWater(t, srcX, 3, WaterSource::Ocean);
        SetWater(t, 6, 5, WaterSource::Ocean);
        bool src[56] = {};
        src[3 * 8 + srcX] = true;
        src[5 * 8 + 6] = true;
        DynamicArray<uint32_t> d;
        ASSERT_TRUE(ComputeDistance(t, SourcePredicate::OceanOnly, d));
        for (uint32_t c = 0; c < 56; ++c)
            EXPECT_EQ(d[c], ReferenceDistance(8, 7, c, src)) << "cell " << c << " srcX " << srcX;
    }
}

TEST(WeatherDistance, LakeAndRiverAreNotOceanSources)
{
    HWW::WeatherTerrain t = MakeTerrain(6, 5);
    SetWater(t, 1, 1, WaterSource::Lake);
    SetWater(t, 4, 3, WaterSource::River);
    DynamicArray<uint32_t> d;
    ASSERT_TRUE(ComputeDistance(t, SourcePredicate::OceanOnly, d));
    for (uint32_t i = 0; i < d.Size(); ++i) EXPECT_EQ(d[i], kUnreachable) << "cell " << i;

    SetWater(t, 5, 0, WaterSource::Ocean);
    ASSERT_TRUE(ComputeDistance(t, SourcePredicate::OceanOnly, d));
    bool src[30] = {};
    src[5] = true;
    EXPECT_EQ(At(d, 6, 1, 1), ReferenceDistance(6, 5, 1 * 6 + 1, src));
    EXPECT_NE(At(d, 6, 1, 1), 0u);
}

TEST(WeatherDistance, AnyWaterIncludesLakesAndRivers)
{
    HWW::WeatherTerrain t = MakeTerrain(6, 5);
    SetWater(t, 1, 1, WaterSource::Lake);
    SetWater(t, 4, 3, WaterSource::River);
    SetWater(t, 5, 0, WaterSource::Ocean);
    DynamicArray<uint32_t> d;
    ASSERT_TRUE(ComputeDistance(t, SourcePredicate::AnyWater, d));
    EXPECT_EQ(At(d, 6, 1, 1), 0u);
    EXPECT_EQ(At(d, 6, 4, 3), 0u);
    EXPECT_EQ(At(d, 6, 5, 0), 0u);
    bool src[30] = {};
    src[1 * 6 + 1] = src[3 * 6 + 4] = src[5] = true;
    for (uint32_t c = 0; c < 30; ++c) EXPECT_EQ(d[c], ReferenceDistance(6, 5, c, src)) << "cell " << c;
}

TEST(WeatherDistance, MapEdgeExactDistancesOnOddAndEvenColumns)
{
    HWW::WeatherTerrain t = MakeTerrain(5, 5);
    DynamicArray<uint32_t> d;
    ASSERT_TRUE(ComputeDistance(t, SourcePredicate::MapEdge, d));
    // Boundary cells are sources.
    for (uint32_t i = 0; i < 5; ++i)
    {
        EXPECT_EQ(At(d, 5, i, 0), 0u);
        EXPECT_EQ(At(d, 5, i, 4), 0u);
        EXPECT_EQ(At(d, 5, 0, i), 0u);
        EXPECT_EQ(At(d, 5, 4, i), 0u);
    }
    EXPECT_EQ(At(d, 5, 2, 2), 2u);   // even column centre: neighbours at x=1,3 are not edge
    EXPECT_EQ(At(d, 5, 1, 1), 1u);
    EXPECT_EQ(At(d, 5, 3, 2), 1u);   // odd column: (4,2) is an edge neighbour
    EXPECT_EQ(At(d, 5, 3, 1), 1u);
    EXPECT_EQ(At(d, 5, 2, 1), 1u);   // (2,0) is directly north
}

TEST(WeatherDistance, NoSourceGivesAllUnreachable)
{
    HWW::WeatherTerrain t = MakeTerrain(5, 4);
    DynamicArray<uint32_t> d;
    ASSERT_TRUE(ComputeDistance(t, SourcePredicate::AnyWater, d));
    ASSERT_EQ(d.Size(), 20u);
    for (uint32_t i = 0; i < d.Size(); ++i) EXPECT_EQ(d[i], kUnreachable);
    ASSERT_TRUE(ComputeDistance(t, SourcePredicate::OceanOnly, d));
    for (uint32_t i = 0; i < d.Size(); ++i) EXPECT_EQ(d[i], kUnreachable);
}

TEST(WeatherDistance, AllSourcesGridIsAllZero)
{
    HWW::WeatherTerrain t = MakeTerrain(4, 3);
    for (uint32_t y = 0; y < 3; ++y)
        for (uint32_t x = 0; x < 4; ++x) SetWater(t, x, y, WaterSource::Ocean);
    DynamicArray<uint32_t> d;
    ASSERT_TRUE(ComputeDistance(t, SourcePredicate::OceanOnly, d));
    ASSERT_EQ(d.Size(), 12u);
    for (uint32_t i = 0; i < d.Size(); ++i) EXPECT_EQ(d[i], 0u);
}

TEST(WeatherDistance, OneByOneGrid)
{
    HWW::WeatherTerrain t = MakeTerrain(1, 1);
    DynamicArray<uint32_t> d;
    ASSERT_TRUE(ComputeDistance(t, SourcePredicate::MapEdge, d));
    ASSERT_EQ(d.Size(), 1u);
    EXPECT_EQ(d[0], 0u);
    ASSERT_TRUE(ComputeDistance(t, SourcePredicate::OceanOnly, d));
    EXPECT_EQ(d[0], kUnreachable);
    SetWater(t, 0, 0, WaterSource::Ocean);
    ASSERT_TRUE(ComputeDistance(t, SourcePredicate::OceanOnly, d));
    EXPECT_EQ(d[0], 0u);
}

TEST(WeatherDistance, SourceCellsAreZeroForEveryPredicate)
{
    HWW::WeatherTerrain t = MakeTerrain(6, 6);
    SetWater(t, 2, 3, WaterSource::Ocean);
    SetWater(t, 3, 2, WaterSource::Lake);
    DynamicArray<uint32_t> d;
    ASSERT_TRUE(ComputeDistance(t, SourcePredicate::OceanOnly, d));
    EXPECT_EQ(At(d, 6, 2, 3), 0u);
    ASSERT_TRUE(ComputeDistance(t, SourcePredicate::AnyWater, d));
    EXPECT_EQ(At(d, 6, 2, 3), 0u);
    EXPECT_EQ(At(d, 6, 3, 2), 0u);
}

TEST(WeatherDistance, InconsistentTerrainReturnsFalseAndClearsOutput)
{
    HWW::WeatherTerrain t = MakeTerrain(3, 3);
    t.width = 4;   // arrays no longer match width*height
    DynamicArray<uint32_t> d;
    d.Reserve(4);
    d.Add(7u);
    EXPECT_FALSE(ComputeDistance(t, SourcePredicate::MapEdge, d));
    EXPECT_EQ(d.Size(), 0u);
}

TEST(WeatherDistance, OutputIsReplacedOnReuse)
{
    HWW::WeatherTerrain big = MakeTerrain(6, 6);
    HWW::WeatherTerrain small = MakeTerrain(2, 2);
    DynamicArray<uint32_t> d;
    ASSERT_TRUE(ComputeDistance(big, SourcePredicate::MapEdge, d));
    ASSERT_EQ(d.Size(), 36u);
    ASSERT_TRUE(ComputeDistance(small, SourcePredicate::MapEdge, d));
    EXPECT_EQ(d.Size(), 4u);
}
