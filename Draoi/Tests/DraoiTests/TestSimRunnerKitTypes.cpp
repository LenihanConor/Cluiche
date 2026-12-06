// SimRunner check kit tests: the ScriptedTrace builder and the foundation types.
#include <gtest/gtest.h>

#include <DraoiHexWorldSimRunner/CheckTypes.h>
#include <DraoiHexWorldSimRunner/Testing/InMemoryWorldView.h>
#include <DraoiHexWorldSimRunner/Testing/ScriptedTrace.h>

#include <cmath>
#include <cstdint>
#include <cstring>

using namespace Draoi::HexWorld::SimRunner;
using namespace Draoi::HexWorld::SimRunner::Testing;

namespace
{
const LayerId kM("test.a");
const LayerId kT("test.b");
const LayerId kS("test.c");

uint32_t Bits(float f) { uint32_t u; std::memcpy(&u, &f, sizeof u); return u; }
}

TEST(SimRunnerKitTypes, SetValueReadsBackExactly)
{
    ScriptedTrace t(4, 3);
    t.DefineCells("ocean", {0, 1}).Set(kM, "ocean", 2, 0.83f);
    EXPECT_EQ(t.Cell(kM, 2, 0), 0.83f);
    EXPECT_EQ(t.Cell(kM, 2, 1), 0.83f);
}

TEST(SimRunnerKitTypes, UnscriptedCellsReadDocumentedDefault)
{
    ScriptedTrace t(4, 3);
    t.DefineCells("a", {0}).Set(kM, "a", 1, 0.5f);
    EXPECT_EQ(t.Cell(kM, 1, 3), ScriptedTrace::kDefaultValue);
    EXPECT_EQ(t.Cell(kM, 2, 0), ScriptedTrace::kDefaultValue);
    EXPECT_EQ(t.Cell(kS, 1, 0), ScriptedTrace::kDefaultValue);
    EXPECT_EQ(ScriptedTrace::kDefaultValue, 0.0f);
}

TEST(SimRunnerKitTypes, SetDoesNotTouchOtherCellsWeeksOrLayers)
{
    ScriptedTrace t(4, 3);
    t.DefineCells("a", {1}).Set(kM, "a", 2, 0.7f);
    EXPECT_EQ(t.Cell(kM, 2, 0), 0.0f);
    EXPECT_EQ(t.Cell(kM, 1, 1), 0.0f);
    EXPECT_EQ(t.Cell(kM, 3, 1), 0.0f);
    EXPECT_EQ(t.Cell(kT, 2, 1), 0.0f);
}

TEST(SimRunnerKitTypes, SetRangeCoversInclusiveWeeksOnly)
{
    ScriptedTrace t(2, 6);
    t.DefineCells("a", {0}).SetRange(kM, "a", 2, 4, 0.4f);
    EXPECT_EQ(t.Cell(kM, 1, 0), 0.0f);
    EXPECT_EQ(t.Cell(kM, 2, 0), 0.4f);
    EXPECT_EQ(t.Cell(kM, 3, 0), 0.4f);
    EXPECT_EQ(t.Cell(kM, 4, 0), 0.4f);
    EXPECT_EQ(t.Cell(kM, 5, 0), 0.0f);
}

TEST(SimRunnerKitTypes, RampHitsEndpointsAndIsLinear)
{
    ScriptedTrace t(1, 5);
    t.DefineCells("a", {0}).Ramp(kM, "a", 1, 5, 0.0f, 1.0f);
    EXPECT_EQ(t.Cell(kM, 1, 0), 0.0f);
    EXPECT_FLOAT_EQ(t.Cell(kM, 2, 0), 0.25f);
    EXPECT_FLOAT_EQ(t.Cell(kM, 3, 0), 0.5f);
    EXPECT_EQ(t.Cell(kM, 5, 0), 1.0f);
}

TEST(SimRunnerKitTypes, RampDescendsAndSingleWeekRampIsTheEndValue)
{
    ScriptedTrace t(1, 4);
    t.DefineCells("a", {0}).Ramp(kM, "a", 1, 3, 0.9f, 0.3f).Ramp(kM, "a", 4, 4, 0.1f, 0.6f);
    EXPECT_EQ(t.Cell(kM, 1, 0), 0.9f);
    EXPECT_NEAR(t.Cell(kM, 2, 0), 0.6f, 1e-6);
    EXPECT_NEAR(t.Cell(kM, 3, 0), 0.3f, 1e-6);
    EXPECT_EQ(t.Cell(kM, 4, 0), 0.6f);
}

TEST(SimRunnerKitTypes, NamedCellSetsAreIndependent)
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

TEST(SimRunnerKitTypes, HasIsTrueForEveryCoveredWeekEvenIfUnscripted)
{
    ScriptedTrace t(2, 4);
    for (const LayerId& l : {kM, kT, kS})
        for (uint32_t w = 1; w <= 4; ++w)
            EXPECT_TRUE(t.Has(l, w));
    EXPECT_EQ(t.WeekCount(), 4u);
}

TEST(SimRunnerKitTypes, HasIsFalseOutsideWeekRange)
{
    ScriptedTrace t(2, 4);
    EXPECT_FALSE(t.Has(kM, 0));
    EXPECT_FALSE(t.Has(kM, 5));
}

TEST(SimRunnerKitTypes, RemoveLayerClearsOnlyThatLayer)
{
    ScriptedTrace t(2, 3);
    t.RemoveLayer(kS);
    for (uint32_t w = 1; w <= 3; ++w)
    {
        EXPECT_FALSE(t.Has(kS, w));
        EXPECT_TRUE(t.Has(kM, w));
    }
}

TEST(SimRunnerKitTypes, RemoveWeekClearsOnlyThatLayerWeek)
{
    ScriptedTrace t(2, 3);
    t.RemoveWeek(kM, 2);
    EXPECT_TRUE(t.Has(kM, 1));
    EXPECT_FALSE(t.Has(kM, 2));
    EXPECT_TRUE(t.Has(kM, 3));
    EXPECT_TRUE(t.Has(kT, 2));
}

TEST(SimRunnerKitTypes, TruncateDropsLaterWeeksAndKeepsEarlierValues)
{
    ScriptedTrace t(2, 6);
    t.DefineCells("a", {0, 1}).SetRange(kM, "a", 1, 6, 0.5f);
    t.Truncate(2);
    EXPECT_EQ(t.WeekCount(), 2u);
    EXPECT_TRUE(t.Has(kM, 2));
    EXPECT_FALSE(t.Has(kM, 3));
    EXPECT_EQ(t.Cell(kM, 2, 1), 0.5f);
}

TEST(SimRunnerKitTypes, TruncateBeyondLengthIsANoOp)
{
    ScriptedTrace t(2, 3);
    t.Truncate(10);
    EXPECT_EQ(t.WeekCount(), 3u);
}

TEST(SimRunnerKitTypes, PerturbMovesExactlyOneUlp)
{
    ScriptedTrace t(2, 2);
    t.DefineCells("a", {0, 1}).SetRange(kM, "a", 1, 2, 0.5f);
    t.Perturb(kM, 2, 1);
    EXPECT_EQ(Bits(t.Cell(kM, 2, 1)), Bits(0.5f) + 1u);
    EXPECT_EQ(Bits(t.Cell(kM, 2, 0)), Bits(0.5f));
    EXPECT_EQ(Bits(t.Cell(kM, 1, 1)), Bits(0.5f));
}

TEST(SimRunnerKitTypes, PerturbOfZeroGivesSmallestDenormal)
{
    ScriptedTrace t(1, 1);
    t.Perturb(kM, 1, 0);
    EXPECT_EQ(Bits(t.Cell(kM, 1, 0)), 1u);
}

TEST(SimRunnerKitTypes, OutOfRangeReadsReturnDefaultNotGarbage)
{
    ScriptedTrace t(2, 2);
    EXPECT_EQ(t.Cell(kM, 3, 0), 0.0f);
    EXPECT_EQ(t.Cell(kM, 1, 9), 0.0f);
    EXPECT_EQ(t.Cell(kM, 0, 0), 0.0f);
}

TEST(SimRunnerKitTypes, RegionsDefaultToOneRegionAndCanBeAssigned)
{
    ScriptedTrace t(4, 1);
    EXPECT_EQ(t.Regions().RegionCount(), 1u);
    EXPECT_EQ(t.Regions().RegionOf(3), 0u);
    t.SetRegion(3, 2);
    EXPECT_EQ(t.Regions().RegionCount(), 3u);
    EXPECT_EQ(t.Regions().RegionOf(3), 2u);
}

TEST(SimRunnerKitTypes, WorldViewCellCountMatchesTheTrace)
{
    ScriptedTrace t(5, 1);
    EXPECT_EQ(t.World().CellCount(), 5u);
    t.MutableWorld().SetCellCount(9);
    EXPECT_EQ(t.World().CellCount(), 9u);
}

TEST(SimRunnerKitTypes, CheckResultAndRequirementsDefaults)
{
    CheckResult r;
    EXPECT_EQ(r.state, CheckState::Pending);
    CheckRequirements req;
    EXPECT_FALSE(req.needsComparison);
    EXPECT_EQ(req.firstWeek, 1u);
    EXPECT_EQ(req.minWeeks, 0u);
    EXPECT_TRUE(req.layers.IsEmpty());
}

TEST(SimRunnerKitTypes, CheckInputsBindsPrimaryComparisonAndWorld)
{
    ScriptedTrace a(1, 1), b(1, 1);
    WorldInfo w;
    CheckInputs in{a, &b, w};
    EXPECT_EQ(&in.primary, &a);
    EXPECT_EQ(in.comparison, &b);
    EXPECT_EQ(in.world.view, nullptr);
}

TEST(SimRunnerKitTypes, UnknownLayerIdHasIsFalseAndReadsDefault)
{
    ScriptedTrace t(2, 3);
    const LayerId unknown("test.unknown");
    for (uint32_t w = 1; w <= 3; ++w) EXPECT_FALSE(t.Has(unknown, w));
    EXPECT_EQ(t.Cell(unknown, 1, 0), 0.0f);
}

TEST(SimRunnerKitTypes, LayerNameReturnsTheRegisteredName)
{
    ScriptedTrace t(2, 3, {"weather.temperature"});
    EXPECT_STREQ(t.LayerName(LayerId("weather.temperature")), "weather.temperature");
}
