// Weather testbed helpers tests (Feature 2): the ScriptedTrace builder and the foundation types.
#include <gtest/gtest.h>

#include <Shared/Weather/WeatherTestbed/CheckTypes.h>
#include <Shared/Weather/WeatherTestbed/Testing/ScriptedTrace.h>

#include <cmath>
#include <cstdint>
#include <cstring>

using namespace CoW::WeatherTestbed;

namespace
{
constexpr WeatherLayer kM = WeatherLayer::Moisture;

uint32_t Bits(float f) { uint32_t u; std::memcpy(&u, &f, sizeof u); return u; }
}

TEST(WeatherTestbedHelpers, SetValueReadsBackExactly)
{
    ScriptedTrace t(4, 3);
    t.DefineCells("ocean", {0, 1}).Set(kM, "ocean", 2, 0.83f);
    EXPECT_EQ(t.Cell(kM, 2, 0), 0.83f);
    EXPECT_EQ(t.Cell(kM, 2, 1), 0.83f);
}

TEST(WeatherTestbedHelpers, UnscriptedCellsReadDocumentedDefault)
{
    ScriptedTrace t(4, 3);
    t.DefineCells("a", {0}).Set(kM, "a", 1, 0.5f);
    EXPECT_EQ(t.Cell(kM, 1, 3), ScriptedTrace::kDefaultValue);
    EXPECT_EQ(t.Cell(kM, 2, 0), ScriptedTrace::kDefaultValue);
    EXPECT_EQ(t.Cell(WeatherLayer::SnowPack, 1, 0), ScriptedTrace::kDefaultValue);
    EXPECT_EQ(ScriptedTrace::kDefaultValue, 0.0f);
}

TEST(WeatherTestbedHelpers, SetDoesNotTouchOtherCellsWeeksOrLayers)
{
    ScriptedTrace t(4, 3);
    t.DefineCells("a", {1}).Set(kM, "a", 2, 0.7f);
    EXPECT_EQ(t.Cell(kM, 2, 0), 0.0f);
    EXPECT_EQ(t.Cell(kM, 1, 1), 0.0f);
    EXPECT_EQ(t.Cell(kM, 3, 1), 0.0f);
    EXPECT_EQ(t.Cell(WeatherLayer::Temperature, 2, 1), 0.0f);
}

TEST(WeatherTestbedHelpers, SetRangeCoversInclusiveWeeksOnly)
{
    ScriptedTrace t(2, 6);
    t.DefineCells("a", {0}).SetRange(kM, "a", 2, 4, 0.4f);
    EXPECT_EQ(t.Cell(kM, 1, 0), 0.0f);
    EXPECT_EQ(t.Cell(kM, 2, 0), 0.4f);
    EXPECT_EQ(t.Cell(kM, 3, 0), 0.4f);
    EXPECT_EQ(t.Cell(kM, 4, 0), 0.4f);
    EXPECT_EQ(t.Cell(kM, 5, 0), 0.0f);
}

TEST(WeatherTestbedHelpers, RampHitsEndpointsAndIsLinear)
{
    ScriptedTrace t(1, 5);
    t.DefineCells("a", {0}).Ramp(kM, "a", 1, 5, 0.0f, 1.0f);
    EXPECT_EQ(t.Cell(kM, 1, 0), 0.0f);
    EXPECT_FLOAT_EQ(t.Cell(kM, 2, 0), 0.25f);
    EXPECT_FLOAT_EQ(t.Cell(kM, 3, 0), 0.5f);
    EXPECT_EQ(t.Cell(kM, 5, 0), 1.0f);
}

TEST(WeatherTestbedHelpers, RampDescendsAndSingleWeekRampIsTheEndValue)
{
    ScriptedTrace t(1, 4);
    t.DefineCells("a", {0}).Ramp(kM, "a", 1, 3, 0.9f, 0.3f).Ramp(kM, "a", 4, 4, 0.1f, 0.6f);
    EXPECT_EQ(t.Cell(kM, 1, 0), 0.9f);
    EXPECT_NEAR(t.Cell(kM, 2, 0), 0.6f, 1e-6);
    EXPECT_NEAR(t.Cell(kM, 3, 0), 0.3f, 1e-6);
    EXPECT_EQ(t.Cell(kM, 4, 0), 0.6f);
}

TEST(WeatherTestbedHelpers, NamedCellSetsAreIndependent)
{
    ScriptedTrace t(6, 2);
    t.DefineCells("ocean", {0, 1}).DefineCellRange("inland", 4, 2);
    t.Set(kM, "ocean", 1, 0.8f).Set(kM, "inland", 1, 0.3f);
    EXPECT_EQ(t.Cell(kM, 1, 1), 0.8f);
    EXPECT_EQ(t.Cell(kM, 1, 2), 0.0f);
    EXPECT_EQ(t.Cell(kM, 1, 4), 0.3f);
    EXPECT_EQ(t.Cell(kM, 1, 5), 0.3f);
    EXPECT_EQ(t.Cells("inland").size(), 2u);
}

TEST(WeatherTestbedHelpers, HasIsTrueForEveryCoveredWeekEvenIfUnscripted)
{
    ScriptedTrace t(2, 4);
    for (uint32_t l = 0; l < kWeatherLayerCount; ++l)
        for (uint32_t w = 1; w <= 4; ++w)
            EXPECT_TRUE(t.Has(static_cast<WeatherLayer>(l), w));
    EXPECT_EQ(t.WeekCount(), 4u);
}

TEST(WeatherTestbedHelpers, HasIsFalseOutsideWeekRange)
{
    ScriptedTrace t(2, 4);
    EXPECT_FALSE(t.Has(kM, 0));
    EXPECT_FALSE(t.Has(kM, 5));
}

TEST(WeatherTestbedHelpers, RemoveLayerClearsOnlyThatLayer)
{
    ScriptedTrace t(2, 3);
    t.RemoveLayer(WeatherLayer::SnowPack);
    for (uint32_t w = 1; w <= 3; ++w)
    {
        EXPECT_FALSE(t.Has(WeatherLayer::SnowPack, w));
        EXPECT_TRUE(t.Has(kM, w));
    }
}

TEST(WeatherTestbedHelpers, RemoveWeekClearsOnlyThatLayerWeek)
{
    ScriptedTrace t(2, 3);
    t.RemoveWeek(kM, 2);
    EXPECT_TRUE(t.Has(kM, 1));
    EXPECT_FALSE(t.Has(kM, 2));
    EXPECT_TRUE(t.Has(kM, 3));
    EXPECT_TRUE(t.Has(WeatherLayer::Temperature, 2));
}

TEST(WeatherTestbedHelpers, TruncateDropsLaterWeeksAndKeepsEarlierValues)
{
    ScriptedTrace t(2, 6);
    t.DefineCells("a", {0, 1}).SetRange(kM, "a", 1, 6, 0.5f);
    t.Truncate(2);
    EXPECT_EQ(t.WeekCount(), 2u);
    EXPECT_TRUE(t.Has(kM, 2));
    EXPECT_FALSE(t.Has(kM, 3));
    EXPECT_EQ(t.Cell(kM, 2, 1), 0.5f);
}

TEST(WeatherTestbedHelpers, TruncateBeyondLengthIsANoOp)
{
    ScriptedTrace t(2, 3);
    t.Truncate(10);
    EXPECT_EQ(t.WeekCount(), 3u);
}

TEST(WeatherTestbedHelpers, PerturbMovesExactlyOneUlp)
{
    ScriptedTrace t(2, 2);
    t.DefineCells("a", {0, 1}).SetRange(kM, "a", 1, 2, 0.5f);
    t.Perturb(kM, 2, 1);
    EXPECT_EQ(Bits(t.Cell(kM, 2, 1)), Bits(0.5f) + 1u);
    EXPECT_EQ(Bits(t.Cell(kM, 2, 0)), Bits(0.5f));
    EXPECT_EQ(Bits(t.Cell(kM, 1, 1)), Bits(0.5f));
}

TEST(WeatherTestbedHelpers, PerturbOfZeroGivesSmallestDenormal)
{
    ScriptedTrace t(1, 1);
    t.Perturb(kM, 1, 0);
    EXPECT_EQ(Bits(t.Cell(kM, 1, 0)), 1u);
}

TEST(WeatherTestbedHelpers, OutOfRangeReadsReturnDefaultNotGarbage)
{
    ScriptedTrace t(2, 2);
    EXPECT_EQ(t.Cell(kM, 3, 0), 0.0f);
    EXPECT_EQ(t.Cell(kM, 1, 9), 0.0f);
    EXPECT_EQ(t.Cell(kM, 0, 0), 0.0f);
}

TEST(WeatherTestbedHelpers, RegionsDefaultToOneRegionAndCanBeAssigned)
{
    ScriptedTrace t(4, 1);
    EXPECT_EQ(t.Regions().RegionCount(), 1u);
    EXPECT_EQ(t.Regions().RegionOf(3), 0u);
    t.SetRegion(3, 2);
    EXPECT_EQ(t.Regions().RegionCount(), 3u);
    EXPECT_EQ(t.Regions().RegionOf(3), 2u);
}

TEST(WeatherTestbedHelpers, TerrainIsConsistentWithCellCount)
{
    ScriptedTrace t(5, 1);
    EXPECT_TRUE(t.Terrain().IsConsistent());
    EXPECT_EQ(t.Terrain().width * t.Terrain().height, 5u);
}

TEST(WeatherTestbedHelpers, CheckResultAndRequirementsDefaults)
{
    CheckResult r;
    EXPECT_EQ(r.state, CheckState::Pending);
    CheckRequirements req;
    EXPECT_FALSE(req.needsComparison);
    EXPECT_EQ(req.firstWeek, 1u);
    EXPECT_EQ(LayerBit(WeatherLayer::Moisture), 1u);
    EXPECT_EQ(LayerBit(WeatherLayer::PressureAnomaly), 1u << 9);
}

TEST(WeatherTestbedHelpers, CheckInputsBindsPrimaryComparisonAndWorld)
{
    ScriptedTrace a(1, 1), b(1, 1);
    WorldInfo w;
    CheckInputs in{a, &b, w};
    EXPECT_EQ(&in.primary, &a);
    EXPECT_EQ(in.comparison, &b);
    EXPECT_EQ(w.stormReleaseWeek, 0u);
    EXPECT_EQ(w.holdWeeks, 0u);
}
