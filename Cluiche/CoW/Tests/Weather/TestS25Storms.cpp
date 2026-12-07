// Weather testbed Storms tests (Feature 2): storm tracker (AC 4) and dry spells.
#include <gtest/gtest.h>

#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DraoiHexWorldSimRunner/Testing/ScriptedTrace.h>
#include <Shared/Weather/WeatherTestbed/WeatherLayerIds.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedStorms.h>

#include <cmath>
#include <vector>

namespace
{
using namespace CoW::WeatherTestbed;
using Draoi::HexWorld::SimRunner::Testing::ScriptedTrace;
using Dia::Geometry2D::HexTopology;

constexpr uint32_t kW = 12;
constexpr uint32_t kH = 12;
constexpr float kCalm = 0.9f;

uint32_t Cell(uint32_t col, uint32_t row) { return row * kW + col; }

uint32_t Steps(uint32_t a, uint32_t b)
{
    HexTopology topo(static_cast<int>(kW), static_cast<int>(kH));
    return HexTopology::Distance(topo.ToCoord(a), topo.ToCoord(b));
}

std::vector<float> Calm() { return std::vector<float>(kW * kH, kCalm); }

// A one-cell cluster (pressure 0.1) at each listed cell.
std::vector<float> Storms(std::initializer_list<uint32_t> cells, float pressure = 0.1f)
{
    std::vector<float> p = Calm();
    for (uint32_t c : cells) { p[c] = pressure; }
    return p;
}

void Feed(StormTracker& t, uint32_t week, const std::vector<float>& p) { t.AddWeek(week, p.data()); }

TEST(WeatherStorms, SingleClusterMovingIsOneTrackOverEightWeeks)
{
    StormTracker t(kW, kH);
    for (uint32_t w = 1; w <= 8; ++w) { Feed(t, w, Storms({Cell(1 + w, 5)})); }
    ASSERT_EQ(t.TrackCount(), 1u);
    EXPECT_EQ(t.TrackId(0), 1u);
    ASSERT_EQ(t.PointCount(0), 8u);
    for (uint32_t w = 1; w <= 8; ++w)
    {
        EXPECT_EQ(t.Point(0, w - 1).week, w);
        EXPECT_EQ(t.Point(0, w - 1).cell, Cell(1 + w, 5));
    }
}

TEST(WeatherStorms, TwoClustersAreTwoTracks)
{
    StormTracker t(kW, kH);
    for (uint32_t w = 1; w <= 4; ++w) { Feed(t, w, Storms({Cell(1, 1 + (w % 2)), Cell(10, 10)})); }
    ASSERT_EQ(t.TrackCount(), 2u);
    EXPECT_EQ(t.PointCount(0), 4u);
    EXPECT_EQ(t.PointCount(1), 4u);
    EXPECT_EQ(t.Point(0, 0).cell, Cell(1, 2));
    EXPECT_EQ(t.Point(1, 0).cell, Cell(10, 10));
}

TEST(WeatherStorms, CentroidTieGoesToLowestIndex)
{
    // Two stacked cells with equal pressure: the centroid is exactly between them.
    std::vector<float> p = Storms({Cell(3, 5), Cell(3, 6)});
    const uint32_t cells[] = {Cell(3, 6), Cell(3, 5)};   // order given must not matter
    EXPECT_EQ(StormCentroidCell(cells, 2, p.data(), kW, kH), Cell(3, 5));
    StormTracker t(kW, kH);
    Feed(t, 1, p);
    ASSERT_EQ(t.TrackCount(), 1u);
    EXPECT_EQ(t.Point(0, 0).cell, Cell(3, 5));
}

TEST(WeatherStorms, CentroidIsDepthWeighted)
{
    // Depth = threshold - pressure, so the deep end (0.01) outweighs the shallow end (0.29).
    // Depth weights 0.29, 0.29, 0.01: mean row = 4.53, snaps to row 5 (raw pressure weights would give row 6).
    std::vector<float> p = Calm();
    p[Cell(3, 4)] = 0.01f; p[Cell(3, 5)] = 0.01f; p[Cell(3, 6)] = 0.29f;
    const uint32_t cells[] = {Cell(3, 4), Cell(3, 5), Cell(3, 6)};
    EXPECT_EQ(StormCentroidCell(cells, 3, p.data(), kW, kH), Cell(3, 5));
}

TEST(WeatherStorms, DeepCoreDominatesAShallowRing)
{
    // One deep core (row 6) and three shallow cells above it. Depth weights put the centre on the core (row 5.82);
    // raw pressure weights would give the core zero weight and land on row 4.
    std::vector<float> p = Calm();
    p[Cell(3, 3)] = 0.29f; p[Cell(3, 4)] = 0.29f; p[Cell(3, 5)] = 0.29f; p[Cell(3, 6)] = 0.0f;
    const uint32_t cells[] = {Cell(3, 3), Cell(3, 4), Cell(3, 5), Cell(3, 6)};
    EXPECT_EQ(StormCentroidCell(cells, 4, p.data(), kW, kH), Cell(3, 6));
    StormTracker t(kW, kH);
    Feed(t, 1, p);
    ASSERT_EQ(t.TrackCount(), 1u);
    EXPECT_EQ(t.Point(0, 0).cell, Cell(3, 6));
}

TEST(WeatherStorms, EqualDepthClusterIsAnUnweightedCentroid)
{
    // Rows 4, 5, 6 and 9 at the same depth: the plain mean row is 6.
    std::vector<float> p = Storms({Cell(3, 4), Cell(3, 5), Cell(3, 6), Cell(3, 9)}, 0.12f);
    const uint32_t cells[] = {Cell(3, 4), Cell(3, 5), Cell(3, 6), Cell(3, 9)};
    EXPECT_EQ(StormCentroidCell(cells, 4, p.data(), kW, kH), Cell(3, 6));
}

TEST(WeatherStorms, ClusterAtTheThresholdUsesEqualWeights)
{
    // Every depth is zero (pressure == threshold): equal weights, mean row 6 rather than a division by zero.
    std::vector<float> p = Storms({Cell(3, 4), Cell(3, 5), Cell(3, 6), Cell(3, 9)}, kStormPressure);
    const uint32_t cells[] = {Cell(3, 4), Cell(3, 5), Cell(3, 6), Cell(3, 9)};
    EXPECT_EQ(StormCentroidCell(cells, 4, p.data(), kW, kH), Cell(3, 6));
}

TEST(WeatherStorms, ZeroPressureClusterUsesEqualWeights)
{
    std::vector<float> p = Storms({Cell(3, 5), Cell(3, 6)}, 0.0f);
    const uint32_t cells[] = {Cell(3, 5), Cell(3, 6)};
    EXPECT_EQ(StormCentroidCell(cells, 2, p.data(), kW, kH), Cell(3, 5));
}

TEST(WeatherStorms, SingleCellClusterCentroidIsItself)
{
    std::vector<float> p = Storms({Cell(7, 9)});
    const uint32_t cells[] = {Cell(7, 9)};
    EXPECT_EQ(StormCentroidCell(cells, 1, p.data(), kW, kH), Cell(7, 9));
    EXPECT_EQ(StormCentroidCell(cells, 0, p.data(), kW, kH), 0xFFFFFFFFu);
}

TEST(WeatherStorms, OneWeekGapKeepsTheTrack)
{
    StormTracker t(kW, kH);
    for (uint32_t w = 1; w <= 3; ++w) { Feed(t, w, Storms({Cell(w, 5)})); }
    Feed(t, 4, Calm());
    Feed(t, 5, Storms({Cell(5, 5)}));
    ASSERT_EQ(t.TrackCount(), 1u);
    ASSERT_EQ(t.PointCount(0), 4u);
    EXPECT_EQ(t.Point(0, 3).week, 5u);
}

TEST(WeatherStorms, ThreeWeekGapStartsANewTrack)
{
    StormTracker t(kW, kH);
    for (uint32_t w = 1; w <= 3; ++w) { Feed(t, w, Storms({Cell(w, 5)})); }
    Feed(t, 4, Calm());
    Feed(t, 5, Calm());
    Feed(t, 6, Calm());
    Feed(t, 7, Storms({Cell(4, 5)}));
    ASSERT_EQ(t.TrackCount(), 2u);
    EXPECT_EQ(t.PointCount(0), 3u);
    ASSERT_EQ(t.PointCount(1), 1u);
    EXPECT_EQ(t.TrackId(1), 2u);
    EXPECT_EQ(t.Point(1, 0).week, 7u);
}

TEST(WeatherStorms, TwoWeekGapIsAlsoANewTrack)
{
    // Found again within 2 weeks of the last sighting (one missing week) keeps the track; two missing weeks do not.
    StormTracker t(kW, kH);
    Feed(t, 1, Storms({Cell(3, 5)}));
    Feed(t, 2, Calm());
    Feed(t, 3, Calm());
    Feed(t, 4, Storms({Cell(3, 5)}));
    EXPECT_EQ(t.TrackCount(), 2u);
}

TEST(WeatherStorms, LinkAtSixStepsHoldsAndSevenStartsANewTrack)
{
    ASSERT_EQ(Steps(Cell(1, 5), Cell(7, 5)), 6u);
    ASSERT_EQ(Steps(Cell(1, 5), Cell(8, 5)), 7u);
    {
        StormTracker t(kW, kH);
        Feed(t, 1, Storms({Cell(1, 5)}));
        Feed(t, 2, Storms({Cell(7, 5)}));
        EXPECT_EQ(t.TrackCount(), 1u);
    }
    {
        StormTracker t(kW, kH);
        Feed(t, 1, Storms({Cell(1, 5)}));
        Feed(t, 2, Storms({Cell(8, 5)}));
        ASSERT_EQ(t.TrackCount(), 2u);
        EXPECT_EQ(t.PointCount(0), 1u);
        EXPECT_EQ(t.PointCount(1), 1u);
    }
}

TEST(WeatherStorms, NearestClusterTakesTheTrackAndTheOtherStartsOne)
{
    StormTracker t(kW, kH);
    Feed(t, 1, Storms({Cell(5, 5)}));
    Feed(t, 2, Storms({Cell(3, 5), Cell(6, 5)}));   // 1 step vs 2 steps from the track
    ASSERT_EQ(t.TrackCount(), 2u);
    ASSERT_EQ(t.PointCount(0), 2u);
    EXPECT_EQ(t.Point(0, 1).cell, Cell(6, 5));
    ASSERT_EQ(t.PointCount(1), 1u);
    EXPECT_EQ(t.Point(1, 0).cell, Cell(3, 5));
}

TEST(WeatherStorms, NoClusterEverMeansNoTracks)
{
    StormTracker t(kW, kH);
    for (uint32_t w = 1; w <= 5; ++w) { Feed(t, w, Calm()); }
    EXPECT_EQ(t.TrackCount(), 0u);
}

TEST(WeatherStorms, PressureExactlyAtThresholdIsNotAStorm)
{
    StormTracker t(kW, kH);
    Feed(t, 1, Storms({Cell(4, 4)}, 0.3f));
    EXPECT_EQ(t.TrackCount(), 0u);
}

TEST(WeatherStorms, TrackStormsReadsThePressureLayerOfATrace)
{
    ScriptedTrace trace(kW * kH, 8, {"weather.pressure"});
    trace.DefineCellRange("all", 0, kW * kH);
    const auto layer = IdOf(WeatherLayer::Pressure);
    trace.SetRange(layer, "all", 1, 8, kCalm);
    for (uint32_t w = 1; w <= 8; ++w)
    {
        trace.DefineCells("s" + std::to_string(w), {Cell(w, 5)});
        trace.Set(layer, "s" + std::to_string(w), w, 0.1f);
    }
    StormTracker tracks(kW, kH);
    ASSERT_TRUE(TrackStorms(trace, kW, kH, tracks));
    ASSERT_EQ(tracks.TrackCount(), 1u);
    EXPECT_EQ(tracks.PointCount(0), 8u);
    EXPECT_EQ(tracks.Point(0, 7).cell, Cell(8, 5));
}

TEST(WeatherStorms, TrackStormsFailsWithoutThePressureLayerOrOnSizeMismatch)
{
    ScriptedTrace trace(kW * kH, 3, {"weather.pressure"});
    StormTracker tracks(kW, kH);
    EXPECT_FALSE(TrackStorms(trace, kW + 1, kH, tracks));
    trace.RemoveWeek(IdOf(WeatherLayer::Pressure), 2);
    EXPECT_FALSE(TrackStorms(trace, kW, kH, tracks));
    EXPECT_EQ(tracks.TrackCount(), 0u);
    ScriptedTrace other(kW * kH, 3, {"test.a"});
    EXPECT_FALSE(TrackStorms(other, kW, kH, tracks));
}

// ---- Dry spells ----

constexpr uint32_t kDryCells = 12;
constexpr uint32_t kDryWeeks = 10;

ScriptedTrace WetTrace()
{
    ScriptedTrace t(kDryCells, kDryWeeks, {"weather.precipitation"});
    t.DefineCellRange("all", 0, kDryCells);
    t.SetRange(IdOf(WeatherLayer::Precipitation), "all", 1, kDryWeeks, 0.5f);
    return t;
}

void SetCellRange(ScriptedTrace& t, const char* set, uint32_t cell, uint32_t w0, uint32_t w1, float v)
{
    t.DefineCells(set, {cell});
    t.SetRange(IdOf(WeatherLayer::Precipitation), set, w0, w1, v);
}

TEST(WeatherStorms, TraceHistoryMapsWeeksAgoToWeeks)
{
    ScriptedTrace t = WetTrace();
    SetCellRange(t, "c", 3, 7, 7, 0.25f);
    TracePrecipitationHistory h(t, 8);
    EXPECT_TRUE(h.IsTracked());
    EXPECT_EQ(h.RetainedWeeks(), 8u);
    EXPECT_EQ(h.CellCount(), kDryCells);
    float v[kDryCells];
    ASSERT_TRUE(h.ReadWeek(1, v, kDryCells));   // week 7
    EXPECT_FLOAT_EQ(v[3], 0.25f);
    ASSERT_TRUE(h.ReadWeek(7, v, kDryCells));   // week 1
    EXPECT_FLOAT_EQ(v[3], 0.5f);
    EXPECT_FALSE(h.ReadWeek(8, v, kDryCells));
    EXPECT_FALSE(h.ReadWeek(0, v, kDryCells - 1));
}

TEST(WeatherStorms, TraceHistoryIsUntrackedWhenALayerWeekIsMissing)
{
    ScriptedTrace t = WetTrace();
    t.RemoveWeek(IdOf(WeatherLayer::Precipitation), 3);
    EXPECT_FALSE(TracePrecipitationHistory(t, 5).IsTracked());
    EXPECT_EQ(TracePrecipitationHistory(t, 5).RetainedWeeks(), 0u);
    EXPECT_TRUE(TracePrecipitationHistory(t, 2).IsTracked());
}

TEST(WeatherStorms, DrySpellCountsPerRegionIncludingAnEmptyBand)
{
    ScriptedTrace t = WetTrace();
    for (uint32_t c = 0; c < 4; ++c) { t.SetRegion(c, 0); }
    for (uint32_t c = 4; c < 12; ++c) { t.SetRegion(c, 1); }
    t.SetRegion(11, 2);   // raises the region count to 3 ...
    t.SetRegion(11, 1);   // ... and leaves region 2 with no cells
    SetCellRange(t, "r0", 0, 3, 6, 0.0f);          // region 0: dry weeks 3-6
    SetCellRange(t, "r0b", 1, 7, 7, 0.0f);         // another cell dry in week 7 only
    SetCellRange(t, "r1", 4, 1, kDryWeeks, 0.0f);  // region 1: dry throughout

    Dia::Core::Containers::DynamicArray<DrySpellRegion> out;
    ASSERT_EQ(ComputeDrySpells(t, out), DrySpellStatus::Ok);
    ASSERT_EQ(out.Size(), 3u);
    EXPECT_EQ(out[0].region, 0u);
    EXPECT_EQ(out[0].cellCount, 4u);
    EXPECT_EQ(out[0].longestWeeks, 4u);
    EXPECT_EQ(out[0].longestEndWeek, 6u);
    EXPECT_EQ(out[0].currentWeeks, 0u);
    EXPECT_EQ(out[1].cellCount, 8u);
    EXPECT_EQ(out[1].longestWeeks, kDryWeeks);
    EXPECT_EQ(out[1].currentWeeks, kDryWeeks);
    EXPECT_EQ(out[1].longestEndWeek, kDryWeeks);
    EXPECT_EQ(out[2].region, 2u);
    EXPECT_EQ(out[2].cellCount, 0u);
    EXPECT_EQ(out[2].longestWeeks, 0u);
    EXPECT_EQ(out[2].currentWeeks, 0u);
}

TEST(WeatherStorms, DifferentCellsDryInSuccessiveWeeksDoNotChain)
{
    ScriptedTrace t = WetTrace();
    SetCellRange(t, "a", 0, 1, 2, 0.0f);
    SetCellRange(t, "b", 1, 3, 4, 0.0f);
    Dia::Core::Containers::DynamicArray<DrySpellRegion> out;
    ASSERT_EQ(ComputeDrySpells(t, out), DrySpellStatus::Ok);
    ASSERT_EQ(out.Size(), 1u);
    EXPECT_EQ(out[0].region, 0u);
    EXPECT_EQ(out[0].cellCount, kDryCells);
    EXPECT_EQ(out[0].longestWeeks, 2u);
    EXPECT_EQ(out[0].longestEndWeek, 2u);
}

TEST(WeatherStorms, ASpellRunningToTheLastWeekIsCurrent)
{
    ScriptedTrace t = WetTrace();
    SetCellRange(t, "a", 2, 6, kDryWeeks, 0.0f);
    Dia::Core::Containers::DynamicArray<DrySpellRegion> out;
    ASSERT_EQ(ComputeDrySpells(t, out), DrySpellStatus::Ok);
    EXPECT_EQ(out[0].currentWeeks, 5u);
    EXPECT_EQ(out[0].longestWeeks, 5u);
    EXPECT_EQ(out[0].longestEndWeek, kDryWeeks);
}

TEST(WeatherStorms, PrecipitationExactlyAtThresholdIsNotDry)
{
    {
        ScriptedTrace t = WetTrace();
        SetCellRange(t, "a", 2, 1, kDryWeeks, kDryThreshold);
        Dia::Core::Containers::DynamicArray<DrySpellRegion> out;
        ASSERT_EQ(ComputeDrySpells(t, out), DrySpellStatus::Ok);
        EXPECT_EQ(out[0].longestWeeks, 0u);
    }
    {
        ScriptedTrace t = WetTrace();
        SetCellRange(t, "a", 2, 1, kDryWeeks, std::nextafter(kDryThreshold, 0.0f));
        Dia::Core::Containers::DynamicArray<DrySpellRegion> out;
        ASSERT_EQ(ComputeDrySpells(t, out), DrySpellStatus::Ok);
        EXPECT_EQ(out[0].longestWeeks, kDryWeeks);
    }
}

TEST(WeatherStorms, ACustomDryThresholdIsUsed)
{
    ScriptedTrace t = WetTrace();
    SetCellRange(t, "a", 2, 1, 3, 0.1f);
    Dia::Core::Containers::DynamicArray<DrySpellRegion> out;
    ASSERT_EQ(ComputeDrySpells(t, out), DrySpellStatus::Ok);
    EXPECT_EQ(out[0].longestWeeks, 0u);
    ASSERT_EQ(ComputeDrySpells(t, out, 0.2f), DrySpellStatus::Ok);
    EXPECT_EQ(out[0].longestWeeks, 3u);
}

TEST(WeatherStorms, DrySpellsReportAMissingLayerAndAnEmptyTrace)
{
    Dia::Core::Containers::DynamicArray<DrySpellRegion> out;
    ScriptedTrace noLayer(kDryCells, kDryWeeks, {"test.a"});
    EXPECT_EQ(ComputeDrySpells(noLayer, out), DrySpellStatus::NoPrecipitation);
    EXPECT_EQ(out.Size(), 0u);
    ScriptedTrace noWeeks(kDryCells, 0, {"weather.precipitation"});
    EXPECT_EQ(ComputeDrySpells(noWeeks, out), DrySpellStatus::NoWeeks);
    ScriptedTrace holed = WetTrace();
    holed.RemoveWeek(IdOf(WeatherLayer::Precipitation), 4);
    EXPECT_EQ(ComputeDrySpells(holed, out), DrySpellStatus::NoPrecipitation);
}
}  // namespace
