// SimRunner runner core: RecordingTrace.
#include <gtest/gtest.h>

#include <DraoiHexWorldSimRunner/CheckGuards.h>
#include <DraoiHexWorldSimRunner/RecordingTrace.h>
#include <DraoiHexWorldSimRunner/Testing/InMemoryWorldView.h>
#include <DraoiHexWorldSimRunner/Testing/ScriptedCheck.h>

#include <cstring>
#include <vector>

using namespace Draoi::HexWorld::SimRunner;
using namespace Draoi::HexWorld::SimRunner::Testing;
using Dia::Core::StringCRC;

namespace
{
    const LayerId kA("rec.a");
    const LayerId kB("rec.b");

    class TwoRegions final : public IRegionMap
    {
    public:
        uint32_t RegionCount() const override { return 2; }
        uint32_t RegionOf(uint32_t cell) const override { return cell % 2; }
    };
}

TEST(SimRunnerRecordingTrace, StartsEmptyWithSingleRegion)
{
    InMemoryWorldView world(3);
    RecordingTrace t(StringCRC("sim.x"), world);
    EXPECT_EQ(t.WeekCount(), 0u);
    EXPECT_FALSE(t.Has(kA, 1));
    EXPECT_EQ(t.SimKind(), StringCRC("sim.x"));
    EXPECT_EQ(t.Regions().RegionCount(), 1u);
    EXPECT_EQ(t.Regions().RegionOf(2), 0u);
    EXPECT_EQ(&t.World(), &world);
}

TEST(SimRunnerRecordingTrace, AppendedValuesReadBackPerWeekLayerAndCell)
{
    InMemoryWorldView world(3);
    RecordingTrace t(StringCRC("sim.x"), world);
    const float w1a[] = {1, 2, 3};
    const float w1b[] = {10, 20, 30};
    const float w2a[] = {4, 5, 6};
    t.BeginWeek();
    EXPECT_TRUE(t.AppendLayer(kA, "Alpha", w1a, 3));
    EXPECT_TRUE(t.AppendLayer(kB, "Beta", w1b, 3));
    t.BeginWeek();
    EXPECT_TRUE(t.AppendLayer(kA, "Alpha", w2a, 3));
    EXPECT_EQ(t.WeekCount(), 2u);
    EXPECT_FLOAT_EQ(t.Cell(kA, 1, 2), 3.0f);
    EXPECT_FLOAT_EQ(t.Cell(kB, 1, 1), 20.0f);
    EXPECT_FLOAT_EQ(t.Cell(kA, 2, 0), 4.0f);
    EXPECT_TRUE(t.Has(kA, 2));
    EXPECT_TRUE(t.Has(kB, 1));
    EXPECT_FALSE(t.Has(kB, 2));   // not appended in week 2
    EXPECT_STREQ(t.LayerName(kA), "Alpha");
    EXPECT_STREQ(t.LayerName(StringCRC("rec.none")), "?");
}

TEST(SimRunnerRecordingTrace, AppendIsRejectedWithoutAnOpenWeekOrWithWrongCount)
{
    InMemoryWorldView world(3);
    RecordingTrace t(StringCRC("sim.x"), world);
    const float v[] = {1, 2, 3, 4};
    EXPECT_FALSE(t.AppendLayer(kA, "A", v, 3));   // no week open
    t.BeginWeek();
    EXPECT_FALSE(t.AppendLayer(kA, "A", v, 4));   // wrong cell count
    EXPECT_FALSE(t.AppendLayer(kA, "A", nullptr, 3));
    EXPECT_FALSE(t.Has(kA, 1));
    EXPECT_TRUE(t.AppendLayer(kA, "A", v, 3));
    EXPECT_FALSE(t.AppendLayer(kA, "A", v, 3));   // already appended this week
}

TEST(SimRunnerRecordingTrace, OutOfRangeReadsAreSafe)
{
    InMemoryWorldView world(2);
    RecordingTrace t(StringCRC("sim.x"), world);
    const float v[] = {7, 8};
    t.BeginWeek();
    t.AppendLayer(kA, "A", v, 2);
    EXPECT_FALSE(t.Has(kA, 0));
    EXPECT_FALSE(t.Has(kA, 2));
    EXPECT_FLOAT_EQ(t.Cell(kA, 0, 0), 0.0f);
    EXPECT_FLOAT_EQ(t.Cell(kA, 2, 0), 0.0f);
    EXPECT_FLOAT_EQ(t.Cell(kA, 1, 5), 0.0f);
}

TEST(SimRunnerRecordingTrace, SuppliedRegionMapIsUsed)
{
    InMemoryWorldView world(4);
    TwoRegions regions;
    RecordingTrace t(StringCRC("sim.x"), world);
    t.SetRegions(&regions);
    EXPECT_EQ(t.Regions().RegionCount(), 2u);
    EXPECT_EQ(t.Regions().RegionOf(3), 1u);
    t.SetRegions(nullptr);
    EXPECT_EQ(t.Regions().RegionCount(), 1u);
}

TEST(SimRunnerRecordingTrace, WorksWithTheGuardAndChecks)
{
    InMemoryWorldView world(2);
    RecordingTrace t(StringCRC("sim.x"), world);
    const float v[] = {1, 2};
    for (int w = 0; w < 3; ++w)
    {
        t.BeginWeek();
        t.AppendLayer(kA, "A", v, 2);
    }
    ScriptedCheck ok("chk.ok");
    ok.Layer(kA).MinWeeks(3);
    WorldInfo info;
    info.view = &world;
    const CheckInputs inputs{t, nullptr, info};
    EXPECT_EQ(EvaluateWithGuards(ok, inputs).state, CheckState::Pass);
    ScriptedCheck needsB("chk.b");
    needsB.Layer(kB).MinWeeks(3);
    EXPECT_EQ(EvaluateWithGuards(needsB, inputs).state, CheckState::Pending);
}

TEST(SimRunnerRecordingTrace, ZeroCellWorldRecordsWeeksAndHas)
{
    InMemoryWorldView world(0);
    RecordingTrace t(StringCRC("sim.x"), world);
    const float v[1] = {0};
    t.BeginWeek();
    EXPECT_TRUE(t.AppendLayer(kA, "A", v, 0));
    EXPECT_TRUE(t.Has(kA, 1));
    EXPECT_EQ(t.WeekCount(), 1u);
}
