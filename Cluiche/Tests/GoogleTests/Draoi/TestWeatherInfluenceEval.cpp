// A4 Weather Influence Task 6: InfluenceWeight and falloff (7 x 7 flat-top odd-q grid, index = y * 7 + x).
// Expected cells are hand-computed from the odd-q neighbour rule, not from HexTopology::Distance.
#include <gtest/gtest.h>

#include <DraoiHexWorldWeather/InfluenceKindCatalogue.h>
#include <DraoiHexWorldWeather/Testing/InfluenceTestHelpers.h>
#include <DraoiHexWorldWeather/WeatherInfluence.h>

#include <set>

namespace
{
    using namespace Draoi::HexWorld::Weather;
    namespace WT = Draoi::HexWorld::Weather::Testing;

    constexpr uint32_t kW = 7;
    constexpr uint32_t kH = 7;

    std::set<uint32_t> Touched(const InfluenceDesc& d)
    {
        std::set<uint32_t> out;
        for (uint32_t c = 0; c < kW * kH; ++c) { if (InfluenceWeight(d, c, kW, kH) > 0.0f) { out.insert(c); } }
        return out;
    }

    InfluenceDesc Circle(uint32_t centre, uint16_t radius, InfluenceFalloff f, float strength = 0.5f)
    {
        return WT::MakeCircleDesc("storm", centre, radius, strength, 4, f);
    }
}

// Odd column centre (3,3) = 24. Distance 1: N(3,2)=17 S(3,4)=31 NE(4,3)=25 SE(4,4)=32 NW(2,3)=23 SW(2,4)=30.
TEST(WeatherInfluenceWeight, CircleOddColumnCentreRadiusOne)
{
    const std::set<uint32_t> expect = {24, 17, 31, 25, 32, 23, 30};
    EXPECT_EQ(Touched(Circle(24, 1, InfluenceFalloff::None)), expect);
}

// Even column centre (2,3) = 23. Distance 1: N(2,2)=16 S(2,4)=30 NE(3,2)=17 SE(3,3)=24 NW(1,2)=15 SW(1,3)=22.
TEST(WeatherInfluenceWeight, CircleEvenColumnCentreRadiusOne)
{
    const std::set<uint32_t> expect = {23, 16, 30, 17, 24, 15, 22};
    EXPECT_EQ(Touched(Circle(23, 1, InfluenceFalloff::None)), expect);
}

// Hex ball sizes 1, 7, 19, 37 for centre 24 (all in grid); centre 23 radius 2 also 19; (2,1)=9 and (2,5)=37 are at
// distance 2, (2,0)=2 and (2,6)=44 at distance 3.
TEST(WeatherInfluenceWeight, CircleTouchesOnlyCellsWithinRadius)
{
    EXPECT_EQ(Touched(Circle(24, 0, InfluenceFalloff::None)).size(), 1u);
    EXPECT_EQ(Touched(Circle(24, 1, InfluenceFalloff::None)).size(), 7u);
    EXPECT_EQ(Touched(Circle(24, 2, InfluenceFalloff::None)).size(), 19u);
    EXPECT_EQ(Touched(Circle(24, 3, InfluenceFalloff::None)).size(), 37u);
    const std::set<uint32_t> t = Touched(Circle(23, 2, InfluenceFalloff::None));
    EXPECT_EQ(t.size(), 19u);
    EXPECT_EQ(t.count(9), 1u);
    EXPECT_EQ(t.count(37), 1u);
    EXPECT_EQ(t.count(2), 0u);
    EXPECT_EQ(t.count(44), 0u);
}

TEST(WeatherInfluenceWeight, NoneGivesStrengthInRange)
{
    const InfluenceDesc d = Circle(24, 2, InfluenceFalloff::None, 0.4f);
    EXPECT_FLOAT_EQ(InfluenceWeight(d, 24, kW, kH), 0.4f);
    EXPECT_FLOAT_EQ(InfluenceWeight(d, 17, kW, kH), 0.4f);
    EXPECT_FLOAT_EQ(InfluenceWeight(d, 10, kW, kH), 0.4f);   // (3,1): distance 2
    EXPECT_FLOAT_EQ(InfluenceWeight(d, 3, kW, kH), 0.0f);    // (3,0): distance 3
}

// Centre 24, radius 2: 24 d0, 17 d1, 10 d2. t = d / 3. Linear 1, 2/3, 1/3. Smooth 1, 20/27, 7/27.
TEST(WeatherInfluenceWeight, LinearFalloffKnownValues)
{
    const InfluenceDesc d = Circle(24, 2, InfluenceFalloff::Linear, 0.9f);
    EXPECT_NEAR(InfluenceWeight(d, 24, kW, kH), 0.9f, 1e-6f);
    EXPECT_NEAR(InfluenceWeight(d, 17, kW, kH), 0.9f * 2.0f / 3.0f, 1e-6f);
    EXPECT_NEAR(InfluenceWeight(d, 10, kW, kH), 0.9f / 3.0f, 1e-6f);
}

TEST(WeatherInfluenceWeight, SmoothFalloffKnownValues)
{
    const InfluenceDesc d = Circle(24, 2, InfluenceFalloff::Smooth, 0.9f);
    EXPECT_NEAR(InfluenceWeight(d, 24, kW, kH), 0.9f, 1e-6f);
    EXPECT_NEAR(InfluenceWeight(d, 17, kW, kH), 0.9f * 20.0f / 27.0f, 1e-6f);
    EXPECT_NEAR(InfluenceWeight(d, 10, kW, kH), 0.9f * 7.0f / 27.0f, 1e-6f);
}

TEST(WeatherInfluenceWeight, FalloffMonotoneAndPositiveAtRadius)
{
    // Centre 24 radius 3: 24 d0, 17 d1, 10 d2, 3 d3.
    const uint32_t chain[4] = {24, 17, 10, 3};
    for (InfluenceFalloff f : {InfluenceFalloff::Linear, InfluenceFalloff::Smooth})
    {
        const InfluenceDesc d = Circle(24, 3, f, 0.5f);
        EXPECT_FLOAT_EQ(InfluenceWeight(d, chain[0], kW, kH), 0.5f);
        for (int i = 1; i < 4; ++i)
        {
            EXPECT_LT(InfluenceWeight(d, chain[i], kW, kH), InfluenceWeight(d, chain[i - 1], kW, kH));
        }
        EXPECT_GT(InfluenceWeight(d, chain[3], kW, kH), 0.0f);
    }
}

TEST(WeatherInfluenceWeight, RadiusZeroIsCentreOnlyAtFullStrength)
{
    for (InfluenceFalloff f : {InfluenceFalloff::None, InfluenceFalloff::Linear, InfluenceFalloff::Smooth})
    {
        const InfluenceDesc d = Circle(24, 0, f, 0.7f);
        EXPECT_FLOAT_EQ(InfluenceWeight(d, 24, kW, kH), 0.7f);
        EXPECT_EQ(Touched(d).size(), 1u);
    }
}

// Corner (0,0)=0, even column: S(0,1)=7, SE(1,0)=1; N, NE, NW, SW are off the grid. No wrap onto (6,0)=6, (0,6)=42.
TEST(WeatherInfluenceWeight, CircleOverGridEdgeTouchesOnlyInGridCells)
{
    const std::set<uint32_t> expect = {0, 7, 1};
    EXPECT_EQ(Touched(Circle(0, 1, InfluenceFalloff::None)), expect);
    const InfluenceDesc big = Circle(0, 20, InfluenceFalloff::None);
    EXPECT_EQ(Touched(big).size(), static_cast<size_t>(kW * kH));
    EXPECT_FLOAT_EQ(InfluenceWeight(big, kW * kH, kW, kH), 0.0f);
    EXPECT_FLOAT_EQ(InfluenceWeight(big, 1000, kW, kH), 0.0f);
}

TEST(WeatherInfluenceWeight, CellSetGivesStrengthOnMembersOnly)
{
    const InfluenceDesc d = WT::MakeSetDesc("storm", {3, 5, 9}, 0.5f);
    const std::set<uint32_t> expect = {3, 5, 9};
    EXPECT_EQ(Touched(d), expect);
    EXPECT_FLOAT_EQ(InfluenceWeight(d, 5, kW, kH), 0.5f);
    EXPECT_FLOAT_EQ(InfluenceWeight(d, 4, kW, kH), 0.0f);
    EXPECT_FLOAT_EQ(InfluenceWeight(d, 49, kW, kH), 0.0f);
}

TEST(WeatherInfluenceWeight, RepeatedSetCellDoesNotDoubleWeightAndEntryMatchesDesc)
{
    InfluenceBook          book;
    InfluenceKindCatalogue cat;
    ASSERT_TRUE(WT::BuildFixtureCatalogue(cat));
    const InfluenceRules rules = WT::DefaultTestRules();
    ASSERT_TRUE(book.Add(WT::MakeSetDesc("storm", {9, 3, 3, 5}, 0.5f), 1, rules, cat, kW * kH, true).Ok());
    ASSERT_TRUE(book.Add(WT::MakeCircleDesc("storm", 24, 2, 0.8f, 4, InfluenceFalloff::Smooth), 1, rules, cat, kW * kH, true).Ok());
    const InfluenceSnapshot snap = book.Latch();
    ASSERT_EQ(snap.Count(), 2u);
    const InfluenceSnapshotEntry& set = snap.Entry(0);
    EXPECT_EQ(set.cellsCount, 3u);
    for (uint32_t c = 0; c < kW * kH; ++c)
    {
        const float w = InfluenceEntryWeight(set, snap.Cells(set), c, kW, kH);
        EXPECT_FLOAT_EQ(w, (c == 3 || c == 5 || c == 9) ? 0.5f : 0.0f);
    }
    const InfluenceDesc circle = WT::MakeCircleDesc("storm", 24, 2, 0.8f, 4, InfluenceFalloff::Smooth);
    const InfluenceSnapshotEntry& ce = snap.Entry(1);
    for (uint32_t c = 0; c < kW * kH; ++c)
    {
        EXPECT_EQ(InfluenceEntryWeight(ce, snap.Cells(ce), c, kW, kH), InfluenceWeight(circle, c, kW, kH));
    }
}
