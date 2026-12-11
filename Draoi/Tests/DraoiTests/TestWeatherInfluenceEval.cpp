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

// ---------------------------------------------------------------------------------------------------------------
// Task 7: EvaluateInfluenceCell (sum in id order, then clamp each sum)
// ---------------------------------------------------------------------------------------------------------------
namespace
{
    struct EvalFixture
    {
        InfluenceBook          book;
        InfluenceKindCatalogue cat;
        InfluenceRules         rules = WT::DefaultTestRules();

        EvalFixture() { EXPECT_TRUE(WT::BuildFixtureCatalogue(cat)); }

        // Circle with no falloff, so weight == strength inside the region.
        void Add(const char* kind, uint32_t centre = 24, uint16_t radius = 2, float strength = 1.0f)
        {
            const InfluenceResult r = book.Add(WT::MakeCircleDesc(kind, centre, radius, strength, 4, InfluenceFalloff::None),
                                               10, rules, cat, kW * kH, true);
            EXPECT_TRUE(r.Ok()) << kind;
        }

        InfluenceCellDelta Eval(uint32_t cell = 24)
        {
            const InfluenceSnapshot s = book.Latch();
            return EvaluateInfluenceCell(s, cell, kW, kH, rules);
        }
    };
}

TEST(WeatherInfluenceEval, EmptySnapshotIsAllZero)
{
    EvalFixture f;
    const InfluenceCellDelta d = f.Eval();
    EXPECT_FLOAT_EQ(d.dPressure, 0.0f);
    EXPECT_FLOAT_EQ(d.dTemperature, 0.0f);
    EXPECT_FLOAT_EQ(d.dMoisture, 0.0f);
    EXPECT_FLOAT_EQ(d.waterWeight, 0.0f);
}

TEST(WeatherInfluenceEval, WarmerAddsPointOneTimesWeight)
{
    EvalFixture f;
    f.Add("warmer", 24, 2, 0.6f);
    const InfluenceCellDelta d = f.Eval();
    EXPECT_FLOAT_EQ(d.dTemperature, 0.1f * 0.6f);
    EXPECT_FLOAT_EQ(d.dPressure, 0.0f);
    EXPECT_FLOAT_EQ(d.dMoisture, 0.0f);
}

TEST(WeatherInfluenceEval, CoolerSubtractsPointOneTimesWeight)
{
    EvalFixture f;
    f.Add("cooler", 24, 2, 0.6f);
    EXPECT_FLOAT_EQ(f.Eval().dTemperature, -0.1f * 0.6f);
}

TEST(WeatherInfluenceEval, WetterAndDrierMoistureValues)
{
    EvalFixture w;
    w.Add("wetter", 24, 2, 0.4f);
    EXPECT_FLOAT_EQ(w.Eval().dMoisture, 0.15f * 0.4f);
    EvalFixture d;
    d.Add("drier", 24, 2, 0.4f);
    EXPECT_FLOAT_EQ(d.Eval().dMoisture, -0.15f * 0.4f);
}

TEST(WeatherInfluenceEval, TwoSameKindSumPerCell)
{
    EvalFixture f;
    f.Add("warmer", 24, 2, 0.2f);
    f.Add("warmer", 24, 2, 0.3f);
    EXPECT_NEAR(f.Eval().dTemperature, 0.1f * 0.2f + 0.1f * 0.3f, 1e-6f);
}

TEST(WeatherInfluenceEval, OppositeKindsHaveOppositeSignsAndSum)
{
    EvalFixture f;
    f.Add("warmer", 24, 2, 0.5f);
    f.Add("cooler", 24, 2, 0.2f);
    f.Add("wetter", 24, 2, 0.5f);
    f.Add("drier", 24, 2, 0.2f);
    const InfluenceCellDelta d = f.Eval();
    EXPECT_NEAR(d.dTemperature, 0.1f * 0.5f - 0.1f * 0.2f, 1e-6f);
    EXPECT_NEAR(d.dMoisture, 0.15f * 0.5f - 0.15f * 0.2f, 1e-6f);
}

TEST(WeatherInfluenceEval, EqualOppositeKindsGiveZero)
{
    EvalFixture f;
    f.Add("warmer", 24, 2, 0.5f);
    f.Add("cooler", 24, 2, 0.5f);
    EXPECT_NEAR(f.Eval().dTemperature, 0.0f, 1e-7f);
}

TEST(WeatherInfluenceEval, AddOrderDoesNotChangeTheResult)
{
    EvalFixture a;
    a.Add("warmer", 24, 2, 0.5f);
    a.Add("cooler", 25, 2, 0.3f);
    a.Add("wetter", 24, 1, 0.7f);
    a.Add("drier", 23, 2, 0.4f);
    EvalFixture b;
    b.Add("drier", 23, 2, 0.4f);
    b.Add("wetter", 24, 1, 0.7f);
    b.Add("cooler", 25, 2, 0.3f);
    b.Add("warmer", 24, 2, 0.5f);
    for (uint32_t c = 0; c < kW * kH; ++c)
    {
        const InfluenceCellDelta x = a.Eval(c);
        const InfluenceCellDelta y = b.Eval(c);
        EXPECT_NEAR(x.dTemperature, y.dTemperature, 1e-6f) << c;
        EXPECT_NEAR(x.dMoisture, y.dMoisture, 1e-6f) << c;
        EXPECT_NEAR(x.waterWeight, y.waterWeight, 1e-6f) << c;
    }
}

TEST(WeatherInfluenceEval, ExtraFixtureKindEvaluatesFromItsOwnRowWithNoCodeChange)
{
    EvalFixture f;
    f.Add("heat_wave", 24, 2, 0.5f);
    const InfluenceCellDelta d = f.Eval();
    EXPECT_FLOAT_EQ(d.dTemperature, 0.2f * 0.5f);
    EXPECT_FLOAT_EQ(d.dMoisture, -0.1f * 0.5f);
}

TEST(WeatherInfluenceEval, StormFiresImpulseAtFullStrengthGivesPressureAndMoisture)
{
    EvalFixture f;
    f.Add("storm", 24, 2, 1.0f);
    const InfluenceCellDelta d = f.Eval();   // first latch: weeksApplied == 0, so it fires
    EXPECT_FLOAT_EQ(d.dPressure, -0.3f);
    EXPECT_FLOAT_EQ(d.dMoisture, 0.2f);
    EXPECT_FLOAT_EQ(d.dTemperature, 0.0f);
    EXPECT_FLOAT_EQ(d.waterWeight, 0.0f);
}

TEST(WeatherInfluenceEval, StormImpulseScalesWithWeight)
{
    EvalFixture f;
    f.Add("storm", 24, 2, 0.5f);
    const InfluenceCellDelta d = f.Eval();
    EXPECT_FLOAT_EQ(d.dPressure, -0.3f * 0.5f);
    EXPECT_FLOAT_EQ(d.dMoisture, 0.2f * 0.5f);
}

TEST(WeatherInfluenceEval, StormWithoutFiresImpulseContributesNothing)
{
    EvalFixture f;
    f.Add("storm", 24, 2, 1.0f);
    InfluenceSnapshot s = f.book.Latch();
    ASSERT_EQ(s.Count(), 1u);
    f.book.Age(11);
    s = f.book.Latch();   // second week: still in the book, no longer fires
    ASSERT_EQ(s.Count(), 1u);
    ASSERT_FALSE(s.Entry(0).firesImpulse);
    const InfluenceCellDelta d = EvaluateInfluenceCell(s, 24, kW, kH, f.rules);
    EXPECT_FLOAT_EQ(d.dPressure, 0.0f);
    EXPECT_FLOAT_EQ(d.dMoisture, 0.0f);
}

TEST(WeatherInfluenceEval, CellOutsideEveryRegionIsZero)
{
    EvalFixture f;
    f.Add("storm", 24, 0, 1.0f);
    f.Add("warmer", 24, 0, 1.0f);
    const InfluenceCellDelta d = f.Eval(0);
    EXPECT_FLOAT_EQ(d.dPressure, 0.0f);
    EXPECT_FLOAT_EQ(d.dTemperature, 0.0f);
}

TEST(WeatherInfluenceEval, SixtyFourStackedInfluencesNeverExceedTheCaps)
{
    EvalFixture f;
    for (int i = 0; i < 16; ++i)
    {
        f.Add("warmer");
        f.Add("wetter");
        f.Add("storm");
        f.Add("heat_wave");
    }
    const InfluenceCellDelta d = f.Eval();
    EXPECT_FLOAT_EQ(d.dTemperature, 0.15f);
    EXPECT_FLOAT_EQ(d.dMoisture, 0.3f);
    EXPECT_FLOAT_EQ(d.dPressure, -0.3f);
    EXPECT_FLOAT_EQ(d.waterWeight, 1.0f);

    EvalFixture g;
    for (int i = 0; i < 16; ++i)
    {
        g.Add("cooler");
        g.Add("drier");
        g.Add("drier");
        g.Add("cooler");
    }
    const InfluenceCellDelta n = g.Eval();
    EXPECT_FLOAT_EQ(n.dTemperature, -0.15f);
    EXPECT_FLOAT_EQ(n.dMoisture, -0.3f);
    EXPECT_FLOAT_EQ(n.waterWeight, -1.0f);
}

TEST(WeatherInfluenceEval, CapsApplyToTheSumNotPerEntry)
{
    EvalFixture f;
    // Each warmer adds 0.1 (under the 0.15 cap); three sum to 0.3, which clamps to 0.15.
    f.Add("warmer");
    f.Add("warmer");
    f.Add("warmer");
    EXPECT_FLOAT_EQ(f.Eval().dTemperature, 0.15f);
}

TEST(WeatherInfluenceEval, WaterWeightSignFollowsWetterAndDrier)
{
    EvalFixture w;
    w.Add("wetter", 24, 2, 0.4f);
    EXPECT_FLOAT_EQ(w.Eval().waterWeight, 0.4f);
    EvalFixture d;
    d.Add("drier", 24, 2, 0.4f);
    EXPECT_FLOAT_EQ(d.Eval().waterWeight, -0.4f);
    EvalFixture o;
    o.Add("wetter", 24, 2, 0.7f);
    o.Add("drier", 24, 2, 0.2f);
    EXPECT_NEAR(o.Eval().waterWeight, 0.5f, 1e-6f);
    EvalFixture none;
    none.Add("warmer");
    EXPECT_FLOAT_EQ(none.Eval().waterWeight, 0.0f);
}

TEST(WeatherInfluenceEval, WaterWeightCappedAtOne)
{
    EvalFixture f;
    f.Add("wetter");
    f.Add("wetter");
    EXPECT_FLOAT_EQ(f.Eval().waterWeight, 1.0f);
}

// ---------------------------------------------------------------------------------------------------------------
// Task 21: edge cases (AC 7, 9, 10, 11, 23)
// ---------------------------------------------------------------------------------------------------------------

// AC 10: radius 0 on each of the four corners touches exactly that corner.
TEST(WeatherInfluenceWeight, RadiusZeroOnEachCornerTouchesOnlyThatCorner)
{
    const uint32_t corners[] = { 0, kW - 1, (kH - 1) * kW, kW * kH - 1 };
    for (uint32_t corner : corners)
    {
        for (InfluenceFalloff f : { InfluenceFalloff::None, InfluenceFalloff::Linear, InfluenceFalloff::Smooth })
        {
            const InfluenceDesc d = Circle(corner, 0, f, 0.4f);
            const std::set<uint32_t> expect = { corner };
            EXPECT_EQ(Touched(d), expect) << corner;
            EXPECT_FLOAT_EQ(InfluenceWeight(d, corner, kW, kH), 0.4f);
        }
    }
}

// AC 7, 9: radius 64 (the sidecar maximum) covers every in-grid cell of a small world with a positive weight and nothing outside.
TEST(WeatherInfluenceWeight, RadiusSixtyFourCoversTheWholeSmallWorldWithPositiveWeight)
{
    for (InfluenceFalloff f : { InfluenceFalloff::None, InfluenceFalloff::Linear, InfluenceFalloff::Smooth })
    {
        const InfluenceDesc d = Circle(24, 64, f, 0.5f);
        EXPECT_EQ(Touched(d).size(), static_cast<size_t>(kW * kH));
        EXPECT_FLOAT_EQ(InfluenceWeight(d, 24, kW, kH), 0.5f);
        EXPECT_FLOAT_EQ(InfluenceWeight(d, kW * kH, kW, kH), 0.0f);
    }
}

// AC 11: a cell set holding every cell weighs the strength everywhere.
TEST(WeatherInfluenceWeight, CellSetOfEveryCellWeighsStrengthEverywhere)
{
    InfluenceDesc d;
    d.kind = WT::KindId("storm");
    d.region.isCircle = false;
    d.region.cells.Reserve(kW * kH);
    for (uint32_t c = 0; c < kW * kH; ++c) { d.region.cells.Add(c); }
    d.strength = 0.6f;
    d.lifetimeWeeks = 4;
    d.falloff = InfluenceFalloff::None;
    for (uint32_t c = 0; c < kW * kH; ++c) { EXPECT_FLOAT_EQ(InfluenceWeight(d, c, kW, kH), 0.6f) << c; }
    EXPECT_EQ(Touched(d).size(), static_cast<size_t>(kW * kH));
}

// AC 7, 10: a one-cell world (1 x 1): the centre weighs the strength, any radius touches nothing else, and the evaluation sums.
TEST(WeatherInfluenceWeight, OneCellWorldWeighsOnlyCellZero)
{
    for (uint16_t radius : { uint16_t(0), uint16_t(1), uint16_t(32) })
    {
        const InfluenceDesc d = WT::MakeCircleDesc("storm", 0, radius, 0.5f, 4, InfluenceFalloff::None);
        EXPECT_FLOAT_EQ(InfluenceWeight(d, 0, 1, 1), 0.5f) << radius;
        EXPECT_FLOAT_EQ(InfluenceWeight(d, 1, 1, 1), 0.0f) << radius;
    }
    InfluenceBook          book;
    InfluenceKindCatalogue cat;
    ASSERT_TRUE(WT::BuildFixtureCatalogue(cat));
    const InfluenceRules rules = WT::DefaultTestRules();
    ASSERT_TRUE(book.Add(WT::MakeCircleDesc("warmer", 0, 3, 0.5f, 4, InfluenceFalloff::Smooth), 1, rules, cat, 1, true).Ok());
    const InfluenceSnapshot snap = book.Latch();
    EXPECT_NEAR(EvaluateInfluenceCell(snap, 0, 1, 1, rules).dTemperature, 0.1f * 0.5f, 1e-6f);
}

// AC 23: 64 stacked influences on one cell with a strength so small that the sum stays under the caps: no cap distortion.
TEST(WeatherInfluenceEval, SixtyFourSmallStackedInfluencesSumExactlyBelowTheCap)
{
    EvalFixture f;
    for (int i = 0; i < 64; ++i) { f.Add("warmer", 24, 0, 0.01f); }
    const InfluenceCellDelta d = f.Eval();
    EXPECT_NEAR(d.dTemperature, 64 * 0.01f * 0.1f, 1e-5f);   // 0.064, under the 0.15 cap
}
