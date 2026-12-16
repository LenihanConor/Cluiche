// A5 Hydrology-Debug: pure event detectors. Spec: hydrology-debug.md AC 12 (FloodEpisodeDetector).
#include <World/Hydrology/Debug/DryRiverDetector.h>
#include <World/Hydrology/Debug/FreezeUpDetector.h>
#include <World/Hydrology/Debug/FloodEpisodeDetector.h>
#include <World/Hydrology/Debug/HydroEventConfig.h>
#include <World/Hydrology/Debug/LakeRecordTracker.h>
#include <gtest/gtest.h>

#include <cstdint>
#include <vector>
#include <cmath>
#include <limits>
#include <sstream>
#include <string>

namespace
{
using CoW::Hydrology::DryRiverConfig;
using CoW::Hydrology::DryRiverDetector;
using CoW::Hydrology::RiverDry;
using CoW::Hydrology::FloodEnd;
using CoW::Hydrology::FloodEpisodeConfig;
using CoW::Hydrology::FloodEpisodeDetector;
using CoW::Hydrology::FloodStart;
using CoW::Hydrology::FreezeUp;
using CoW::Hydrology::FreezeUpConfig;
using CoW::Hydrology::FreezeUpDetector;
using CoW::Hydrology::LakeRecord;
using CoW::Hydrology::LakeRecordConfig;
using CoW::Hydrology::LakeRecordKind;
using CoW::Hydrology::LakeRecordTracker;

constexpr uint32_t kW = 8;
constexpr uint32_t kH = 6;
constexpr uint32_t kN = kW * kH;

uint32_t Idx(uint32_t x, uint32_t y) { return y * kW + x; }

// Flat-top odd-q hex grid: odd columns sit half a cell lower, so (x,y) touches (x+-1, y-1) and (x+-1, y) when x is even
// and (x+-1, y) and (x+-1, y+1) when x is odd.
class HydrologyFloodEpisode : public ::testing::Test
{
protected:
    HydrologyFloodEpisode() : mDetector(kW, kH), mFlooded(kN, 0), mRatio(kN, 1.0f) { mConfig.minSize = 1; }

    void Flood(std::initializer_list<uint32_t> cells)
    {
        mFlooded.assign(kN, 0);
        for (uint32_t c : cells) mFlooded[c] = 1;
    }

    void Step()
    {
        mDetector.Detect(mStarts, mEnds, mFlooded.data(), mRatio.data(), mConfig);
    }

    FloodEpisodeDetector mDetector;
    FloodEpisodeConfig mConfig;
    std::vector<uint8_t> mFlooded;
    std::vector<float> mRatio;
    Dia::Core::Containers::DynamicArray<FloodStart> mStarts;
    Dia::Core::Containers::DynamicArray<FloodEnd> mEnds;
};

class HydrologyDryRiver : public ::testing::Test
{
protected:
    HydrologyDryRiver() : mDetector(kW, kH), mFlow(kN, 1.0f), mMean(kN, 1.0f), mRegion(kN, 0)
    {
        mConfig.dryMinCells = 3;
        mConfig.lowFlowFraction = 0.1f;
        mConfig.floodMinFlow = 0.5f;
    }

    void Dry(std::initializer_list<uint32_t> cells)
    {
        mFlow.assign(kN, 1.0f);
        for (uint32_t c : cells) mFlow[c] = 0.0f;
    }

    void Step() { mDetector.Detect(mEvents, mFlow.data(), mMean.data(), mRegion.data(), mConfig); }

    DryRiverDetector mDetector;
    DryRiverConfig mConfig;
    std::vector<float> mFlow;
    std::vector<float> mMean;
    std::vector<uint32_t> mRegion;
    Dia::Core::Containers::DynamicArray<RiverDry> mEvents;
};

TEST_F(HydrologyFloodEpisode, PlantedSetEmitsOneStartWithSizeAndAnchor)
{
    Flood({Idx(2, 1), Idx(2, 2), Idx(3, 1)});
    mRatio[Idx(2, 2)] = 2.5f;
    Step();
    ASSERT_EQ(mStarts.Size(), 1u);
    EXPECT_EQ(mStarts[0].id, 1u);
    EXPECT_EQ(mStarts[0].size, 3u);
    EXPECT_EQ(mStarts[0].anchor, Idx(2, 2));
    EXPECT_FLOAT_EQ(mStarts[0].peakRatio, 2.5f);
    EXPECT_EQ(mEnds.Size(), 0u);
}

TEST_F(HydrologyFloodEpisode, AnchorTiesGoToLowestIndex)
{
    Flood({Idx(2, 2), Idx(2, 1), Idx(3, 1)});
    Step();
    ASSERT_EQ(mStarts.Size(), 1u);
    EXPECT_EQ(mStarts[0].anchor, Idx(2, 1));
}

TEST_F(HydrologyFloodEpisode, PersistingFloodDoesNotRefire)
{
    Flood({Idx(2, 1), Idx(2, 2)});
    Step();
    ASSERT_EQ(mStarts.Size(), 1u);
    Step();
    EXPECT_EQ(mStarts.Size(), 0u);
    EXPECT_EQ(mEnds.Size(), 0u);
    Flood({Idx(2, 1), Idx(2, 2), Idx(2, 3)});   // grows, still the same episode
    Step();
    EXPECT_EQ(mStarts.Size(), 0u);
    EXPECT_EQ(mEnds.Size(), 0u);
}

TEST_F(HydrologyFloodEpisode, EndCarriesWeeksAndPeakSize)
{
    Flood({Idx(2, 1), Idx(2, 2)});
    Step();
    Flood({Idx(2, 1), Idx(2, 2), Idx(2, 3)});
    Step();
    Flood({Idx(2, 1)});
    Step();
    EXPECT_EQ(mEnds.Size(), 0u);
    Flood({});
    Step();
    ASSERT_EQ(mEnds.Size(), 1u);
    EXPECT_EQ(mEnds[0].id, 1u);
    EXPECT_EQ(mEnds[0].weeks, 3u);
    EXPECT_EQ(mEnds[0].peakSize, 3u);
    EXPECT_EQ(mStarts.Size(), 0u);
    Step();   // nothing left to end
    EXPECT_EQ(mEnds.Size(), 0u);
}

TEST_F(HydrologyFloodEpisode, MergeKeepsOlderIdAndEndsTheOther)
{
    Flood({Idx(1, 1), Idx(3, 1)});
    Step();
    ASSERT_EQ(mStarts.Size(), 2u);
    EXPECT_EQ(mStarts[0].id, 1u);
    EXPECT_EQ(mStarts[1].id, 2u);
    Flood({Idx(1, 1), Idx(2, 1), Idx(3, 1)});
    Step();
    EXPECT_EQ(mStarts.Size(), 0u);
    ASSERT_EQ(mEnds.Size(), 1u);
    EXPECT_EQ(mEnds[0].id, 2u);
    EXPECT_EQ(mEnds[0].weeks, 1u);
    Flood({});
    Step();
    ASSERT_EQ(mEnds.Size(), 1u);
    EXPECT_EQ(mEnds[0].id, 1u);   // the merged episode is the older one
    EXPECT_EQ(mEnds[0].weeks, 2u);
    EXPECT_EQ(mEnds[0].peakSize, 3u);
}

TEST_F(HydrologyFloodEpisode, SplitKeepsOneIdDeterministically)
{
    Flood({Idx(1, 1), Idx(2, 1), Idx(3, 1)});
    Step();
    ASSERT_EQ(mStarts.Size(), 1u);
    Flood({Idx(1, 1), Idx(3, 1)});   // equal halves: the lower index keeps id 1
    Step();
    ASSERT_EQ(mStarts.Size(), 1u);
    EXPECT_EQ(mStarts[0].id, 2u);
    EXPECT_EQ(mStarts[0].anchor, Idx(3, 1));
    EXPECT_EQ(mEnds.Size(), 0u);
    Flood({Idx(3, 1)});
    Step();
    ASSERT_EQ(mEnds.Size(), 1u);
    EXPECT_EQ(mEnds[0].id, 1u);
}

TEST_F(HydrologyFloodEpisode, SplitLargestOverlapKeepsTheId)
{
    Flood({Idx(1, 1), Idx(2, 1), Idx(3, 1), Idx(3, 2)});
    Step();
    Flood({Idx(1, 1), Idx(3, 1), Idx(3, 2)});   // the right part is larger
    Step();
    ASSERT_EQ(mStarts.Size(), 1u);
    EXPECT_EQ(mStarts[0].id, 2u);
    EXPECT_EQ(mStarts[0].anchor, Idx(1, 1));
}

TEST_F(HydrologyFloodEpisode, HexAdjacencyNotFourNeighbour)
{
    // (0,2) and (1,1) are hex neighbours (even column touches the odd column rows y-1 and y) but diagonal in the grid.
    Flood({Idx(0, 2), Idx(1, 1)});
    Step();
    ASSERT_EQ(mStarts.Size(), 1u);
    EXPECT_EQ(mStarts[0].size, 2u);
}

TEST_F(HydrologyFloodEpisode, CornerTouchingThatIsNotAdjacentStaysSeparate)
{
    // (0,2) does not touch (1,3).
    Flood({Idx(0, 2), Idx(1, 3)});
    Step();
    EXPECT_EQ(mStarts.Size(), 2u);
}

TEST_F(HydrologyFloodEpisode, RegionsBelowMinSizeAreIgnored)
{
    mConfig.minSize = 2;
    Flood({Idx(5, 4), Idx(1, 1), Idx(1, 2)});
    Step();
    ASSERT_EQ(mStarts.Size(), 1u);
    EXPECT_EQ(mStarts[0].size, 2u);
    Flood({Idx(1, 1), Idx(1, 2)});
    Step();
    EXPECT_EQ(mEnds.Size(), 0u);
}

TEST_F(HydrologyFloodEpisode, IdsAreNeverReusedAndResetRestarts)
{
    Flood({Idx(2, 1)});
    Step();
    Flood({});
    Step();
    ASSERT_EQ(mEnds.Size(), 1u);
    Flood({Idx(2, 1)});
    Step();
    ASSERT_EQ(mStarts.Size(), 1u);
    EXPECT_EQ(mStarts[0].id, 2u);
    mDetector.Reset();
    Flood({Idx(2, 1)});
    Step();
    ASSERT_EQ(mStarts.Size(), 1u);
    EXPECT_EQ(mStarts[0].id, 1u);
}

TEST_F(HydrologyFloodEpisode, NullRatioFallsBackToLowestIndexAnchor)
{
    Flood({Idx(2, 2), Idx(2, 1)});
    mDetector.Detect(mStarts, mEnds, mFlooded.data(), nullptr, mConfig);
    ASSERT_EQ(mStarts.Size(), 1u);
    EXPECT_EQ(mStarts[0].anchor, Idx(2, 1));
    EXPECT_FLOAT_EQ(mStarts[0].peakRatio, 0.0f);
}

// A5 Hydrology-Debug AC 13: DryRiverDetector.
TEST_F(HydrologyDryRiver, ReachOfMinCellsFiresOnceWithSizeAnchorRegion)
{
    mRegion[Idx(2, 1)] = 7;
    Dry({Idx(2, 2), Idx(2, 1), Idx(2, 3)});
    Step();
    ASSERT_EQ(mEvents.Size(), 1u);
    EXPECT_EQ(mEvents[0].id, 1u);
    EXPECT_EQ(mEvents[0].size, 3u);
    EXPECT_EQ(mEvents[0].anchor, Idx(2, 1));
    EXPECT_EQ(mEvents[0].region, 7u);
}

TEST_F(HydrologyDryRiver, OneLessThanMinCellsDoesNotFire)
{
    Dry({Idx(2, 1), Idx(2, 2)});
    Step();
    EXPECT_EQ(mEvents.Size(), 0u);
}

TEST_F(HydrologyDryRiver, PersistingEpisodeDoesNotRefire)
{
    Dry({Idx(2, 1), Idx(2, 2), Idx(2, 3)});
    Step();
    ASSERT_EQ(mEvents.Size(), 1u);
    Step();
    EXPECT_EQ(mEvents.Size(), 0u);
    Step();
    EXPECT_EQ(mEvents.Size(), 0u);
}

TEST_F(HydrologyDryRiver, FiresAgainOnlyAfterANonDryWeek)
{
    Dry({Idx(2, 1), Idx(2, 2), Idx(2, 3)});
    Step();
    ASSERT_EQ(mEvents.Size(), 1u);
    Dry({});
    Step();
    EXPECT_EQ(mEvents.Size(), 0u);
    Dry({Idx(2, 1), Idx(2, 2), Idx(2, 3)});
    Step();
    ASSERT_EQ(mEvents.Size(), 1u);
    EXPECT_EQ(mEvents[0].id, 2u);
}

TEST_F(HydrologyDryRiver, MeanFlowAtOrBelowFloodMinFlowIsNeverDry)
{
    mMean[Idx(2, 1)] = 0.5f;   // equal to the threshold: not a river
    mMean[Idx(2, 2)] = 0.2f;
    Dry({Idx(2, 1), Idx(2, 2), Idx(2, 3)});
    Step();
    EXPECT_EQ(mEvents.Size(), 0u);   // only one qualifying dry cell remains
    mMean[Idx(2, 1)] = 0.51f;
    mMean[Idx(2, 2)] = 1.0f;
    Step();
    EXPECT_EQ(mEvents.Size(), 1u);
}

TEST_F(HydrologyDryRiver, DryMeansBelowFractionOfMeanFlow)
{
    mFlow.assign(kN, 1.0f);
    mFlow[Idx(2, 1)] = 0.09f;   // < 0.1 * 1.0
    mFlow[Idx(2, 2)] = 0.10f;   // not below
    mFlow[Idx(2, 3)] = 0.09f;
    Step();
    EXPECT_EQ(mEvents.Size(), 0u);
    mFlow[Idx(2, 2)] = 0.05f;
    Step();
    EXPECT_EQ(mEvents.Size(), 1u);
}

TEST_F(HydrologyDryRiver, HexAdjacencyJoinsColumnNeighbours)
{
    // Same-row neighbours (2,2)-(3,2)-(4,2) are hex-adjacent (x even and odd touch (x+-1, y)).
    Dry({Idx(2, 2), Idx(3, 2), Idx(4, 2)});
    Step();
    ASSERT_EQ(mEvents.Size(), 1u);
    EXPECT_EQ(mEvents[0].size, 3u);
}

TEST_F(HydrologyDryRiver, NonAdjacentCellsAreSeparateSets)
{
    Dry({Idx(0, 0), Idx(2, 0), Idx(4, 0)});
    Step();
    EXPECT_EQ(mEvents.Size(), 0u);
}

TEST_F(HydrologyDryRiver, ResetRestartsIdsAndForgetsLastWeek)
{
    Dry({Idx(2, 1), Idx(2, 2), Idx(2, 3)});
    Step();
    mDetector.Reset();
    Step();
    ASSERT_EQ(mEvents.Size(), 1u);
    EXPECT_EQ(mEvents[0].id, 1u);
}

TEST_F(HydrologyDryRiver, NullRegionReportsZero)
{
    Dry({Idx(2, 1), Idx(2, 2), Idx(2, 3)});
    mDetector.Detect(mEvents, mFlow.data(), mMean.data(), nullptr, mConfig);
    ASSERT_EQ(mEvents.Size(), 1u);
    EXPECT_EQ(mEvents[0].region, 0u);
}

// ---- LakeRecordTracker (AC 14) ----
class HydrologyLakeRecord : public ::testing::Test
{
protected:
    void SetUp() override { mConfig.recordMargin = 0.5f; mConfig.recordWarmupWeeks = 0; }

    void Step(std::vector<float> level, std::vector<float> capacity = {})
    {
        if (capacity.empty()) capacity.assign(level.size(), 10.0f);
        mTracker.Detect(mRecords, level.data(), capacity.data(), static_cast<uint32_t>(level.size()), mConfig);
    }

    LakeRecordTracker mTracker;
    LakeRecordConfig mConfig;
    Dia::Core::Containers::DynamicArray<LakeRecord> mRecords;
};

TEST_F(HydrologyLakeRecord, BaselineWeekEmitsNothing)
{
    Step({5.0f, 7.0f});
    EXPECT_EQ(mRecords.Size(), 0u);
}

TEST_F(HydrologyLakeRecord, NewHighEmitsOnceWithPrevious)
{
    Step({5.0f});
    Step({6.0f});
    ASSERT_EQ(mRecords.Size(), 1u);
    EXPECT_EQ(mRecords[0].basin, 0u);
    EXPECT_EQ(mRecords[0].kind, LakeRecordKind::High);
    EXPECT_FLOAT_EQ(mRecords[0].level, 6.0f);
    EXPECT_FLOAT_EQ(mRecords[0].previous, 5.0f);
    Step({6.0f});   // holding the level is not a new record
    EXPECT_EQ(mRecords.Size(), 0u);
}

TEST_F(HydrologyLakeRecord, NewLowEmitsOnceWithPrevious)
{
    Step({5.0f});
    Step({4.0f});
    ASSERT_EQ(mRecords.Size(), 1u);
    EXPECT_EQ(mRecords[0].kind, LakeRecordKind::Low);
    EXPECT_FLOAT_EQ(mRecords[0].level, 4.0f);
    EXPECT_FLOAT_EQ(mRecords[0].previous, 5.0f);
    Step({4.0f});
    EXPECT_EQ(mRecords.Size(), 0u);
}

TEST_F(HydrologyLakeRecord, MarginNotMetEmitsNothing)
{
    Step({5.0f});
    Step({5.4f});
    EXPECT_EQ(mRecords.Size(), 0u);
    Step({4.6f});
    EXPECT_EQ(mRecords.Size(), 0u);
}

TEST_F(HydrologyLakeRecord, ExactlyMarginEmits)
{
    // Spec table: "by at least record_margin" - the boundary counts.
    Step({5.0f});
    Step({5.5f});
    ASSERT_EQ(mRecords.Size(), 1u);
    EXPECT_EQ(mRecords[0].kind, LakeRecordKind::High);
    Step({5.0f});   // 0.5 below the old high is inside the range, not a low
    EXPECT_EQ(mRecords.Size(), 0u);
}

TEST_F(HydrologyLakeRecord, SubMarginRiseDoesNotMoveTheRecord)
{
    Step({5.0f});
    Step({5.4f});   // not a record, the high stays 5.0
    Step({5.6f});   // 0.6 above the high: record
    ASSERT_EQ(mRecords.Size(), 1u);
    EXPECT_FLOAT_EQ(mRecords[0].previous, 5.0f);
}

TEST_F(HydrologyLakeRecord, ZeroMarginNeedsStrictlyBeyond)
{
    mConfig.recordMargin = 0.0f;
    Step({5.0f});
    Step({5.0f});
    EXPECT_EQ(mRecords.Size(), 0u);
    Step({5.01f});
    EXPECT_EQ(mRecords.Size(), 1u);
}

TEST_F(HydrologyLakeRecord, WarmupWeeksRecordButDoNotEmit)
{
    mConfig.recordWarmupWeeks = 3;
    Step({5.0f});   // week 1 (baseline)
    Step({6.0f});   // week 2
    EXPECT_EQ(mRecords.Size(), 0u);
    Step({7.0f});   // week 3
    EXPECT_EQ(mRecords.Size(), 0u);
    Step({7.2f});   // week 4: past warm-up, but under margin of the 7.0 baseline the warm-up built
    EXPECT_EQ(mRecords.Size(), 0u);
    Step({7.6f});
    ASSERT_EQ(mRecords.Size(), 1u);
    EXPECT_FLOAT_EQ(mRecords[0].previous, 7.0f);
}

TEST_F(HydrologyLakeRecord, ResetForgetsRecordsAndRestartsWarmup)
{
    mConfig.recordWarmupWeeks = 1;
    Step({5.0f});
    Step({6.0f});
    Step({7.0f});
    ASSERT_EQ(mRecords.Size(), 1u);
    mTracker.Reset();
    EXPECT_EQ(mTracker.WeeksSeen(), 0u);
    Step({1.0f});   // new baseline
    Step({9.0f});   // inside warm-up again
    EXPECT_EQ(mRecords.Size(), 0u);
    Step({10.0f});
    ASSERT_EQ(mRecords.Size(), 1u);
    EXPECT_FLOAT_EQ(mRecords[0].previous, 9.0f);
}

TEST_F(HydrologyLakeRecord, BasinCountChangeResets)
{
    Step({5.0f});
    Step({5.0f, 5.0f});   // different world: baseline again
    EXPECT_EQ(mRecords.Size(), 0u);
    Step({9.0f, 5.0f});
    ASSERT_EQ(mRecords.Size(), 1u);
    EXPECT_EQ(mRecords[0].basin, 0u);
}

TEST_F(HydrologyLakeRecord, ZeroCapacityBasinNeverEmitsAndNeverDivides)
{
    Step({5.0f, 5.0f}, {0.0f, 10.0f});
    Step({9.0f, 9.0f}, {0.0f, 10.0f});
    ASSERT_EQ(mRecords.Size(), 1u);
    EXPECT_EQ(mRecords[0].basin, 1u);
    EXPECT_FALSE(mTracker.HasRecord(0));
    Step({0.0f, 9.0f}, {-1.0f, 10.0f});
    EXPECT_EQ(mRecords.Size(), 0u);
}

TEST_F(HydrologyLakeRecord, ZeroBasinsIsHarmless)
{
    mTracker.Detect(mRecords, nullptr, nullptr, 0, mConfig);
    EXPECT_EQ(mRecords.Size(), 0u);
}

TEST_F(HydrologyLakeRecord, BasinsAreIndependentAndReportedInOrder)
{
    Step({5.0f, 5.0f, 5.0f});
    Step({6.0f, 5.2f, 4.0f});
    ASSERT_EQ(mRecords.Size(), 2u);
    EXPECT_EQ(mRecords[0].basin, 0u);
    EXPECT_EQ(mRecords[0].kind, LakeRecordKind::High);
    EXPECT_EQ(mRecords[1].basin, 2u);
    EXPECT_EQ(mRecords[1].kind, LakeRecordKind::Low);
}

TEST_F(HydrologyLakeRecord, PlantedSeriesOnTwoBasinGrid)
{
    // Basin 0 swells then drains; basin 1 only dries. Margin 0.5, warm-up 2.
    mConfig.recordWarmupWeeks = 2;
    const float b0[] = {2.0f, 3.0f, 4.0f, 4.2f, 5.0f, 5.0f, 3.0f, 2.4f, 1.4f, 2.0f, 5.5f};
    const float b1[] = {6.0f, 6.0f, 5.9f, 5.0f, 5.0f, 4.0f, 4.0f, 4.0f, 4.0f, 4.0f, 4.0f};
    struct Exp { uint32_t basin; LakeRecordKind kind; float level, previous; };
    // week index (0-based) -> expected records
    std::vector<std::vector<Exp>> expect(11);
    expect[3] = {{1, LakeRecordKind::Low, 5.0f, 6.0f}};     // b1 5.9 (week 2) is under margin, the low stays 6.0
    expect[4] = {{0, LakeRecordKind::High, 5.0f, 4.0f}};    // b0 4.2 (week 3) is under margin, the high stays 4.0
    expect[5] = {{1, LakeRecordKind::Low, 4.0f, 5.0f}};
    expect[8] = {{0, LakeRecordKind::Low, 1.4f, 2.0f}};
    expect[10] = {{0, LakeRecordKind::High, 5.5f, 5.0f}};
    for (uint32_t w = 0; w < 11; ++w)
    {
        Step({b0[w], b1[w]});
        ASSERT_EQ(mRecords.Size(), static_cast<uint32_t>(expect[w].size())) << "week " << w;
        for (uint32_t i = 0; i < expect[w].size(); ++i)
        {
            EXPECT_EQ(mRecords[i].basin, expect[w][i].basin) << "week " << w;
            EXPECT_EQ(mRecords[i].kind, expect[w][i].kind) << "week " << w;
            EXPECT_FLOAT_EQ(mRecords[i].level, expect[w][i].level) << "week " << w;
            EXPECT_FLOAT_EQ(mRecords[i].previous, expect[w][i].previous) << "week " << w;
        }
    }
}

// Ten river cells (meanFlow 1) plus two non-river cells (meanFlow 0, always iced, must not count). Frozen = ice >= 0.5.
class HydrologyFreezeUp : public ::testing::Test
{
protected:
    HydrologyFreezeUp() : mIce(12, 0.0f), mMean(12, 1.0f)
    {
        mMean[10] = 0.0f;
        mMean[11] = 0.0f;
        mIce[10] = 1.0f;
        mIce[11] = 1.0f;
        mConfig.freezeUpFraction = 0.4f;
        mConfig.iceCrossingMin = 0.5f;
        mConfig.floodMinFlow = 0.0f;
    }

    // Freeze the first `frozen` river cells, then run one week.
    void Step(uint32_t frozen)
    {
        for (uint32_t c = 0; c < 10; ++c) mIce[c] = c < frozen ? 0.5f : 0.49f;
        mDetector.Detect(mEvents, mIce.data(), mMean.data(), static_cast<uint32_t>(mIce.size()), mConfig);
    }

    FreezeUpDetector mDetector;
    FreezeUpConfig mConfig;
    std::vector<float> mIce;
    std::vector<float> mMean;
    Dia::Core::Containers::DynamicArray<FreezeUp> mEvents;
};

TEST_F(HydrologyFreezeUp, UpwardCrossingFiresOnceWithFractionAndWeek)
{
    Step(0);
    EXPECT_EQ(mEvents.Size(), 0u);
    Step(3);
    EXPECT_EQ(mEvents.Size(), 0u);
    Step(5);
    ASSERT_EQ(mEvents.Size(), 1u);
    EXPECT_FLOAT_EQ(mEvents[0].riverFraction, 0.5f);
    EXPECT_EQ(mEvents[0].week, 3u);
}

TEST_F(HydrologyFreezeUp, StaysSilentWhileAboveThreshold)
{
    Step(5);
    ASSERT_EQ(mEvents.Size(), 1u);
    Step(6);
    EXPECT_EQ(mEvents.Size(), 0u);
    Step(10);
    EXPECT_EQ(mEvents.Size(), 0u);
}

TEST_F(HydrologyFreezeUp, FractionExactlyAtThresholdFires)
{
    Step(4);   // 4/10 == 0.4 == freezeUpFraction
    EXPECT_EQ(mEvents.Size(), 1u);
}

TEST_F(HydrologyFreezeUp, JustBelowThresholdDoesNotFire)
{
    Step(3);
    EXPECT_EQ(mEvents.Size(), 0u);
}

TEST_F(HydrologyFreezeUp, ReArmsOnlyBelowHalfThreshold)
{
    Step(5);
    ASSERT_EQ(mEvents.Size(), 1u);
    Step(1);   // 0.1 < 0.2: re-armed
    EXPECT_EQ(mEvents.Size(), 0u);
    Step(5);
    ASSERT_EQ(mEvents.Size(), 1u);
    EXPECT_EQ(mEvents[0].week, 3u);
}

TEST_F(HydrologyFreezeUp, DipToJustAboveHalfDoesNotReArm)
{
    Step(5);
    ASSERT_EQ(mEvents.Size(), 1u);
    Step(3);   // 0.3: under the threshold but above half (0.2)
    EXPECT_EQ(mEvents.Size(), 0u);
    Step(5);
    EXPECT_EQ(mEvents.Size(), 0u);
}

TEST_F(HydrologyFreezeUp, ExactlyHalfDoesNotReArm)
{
    Step(5);
    ASSERT_EQ(mEvents.Size(), 1u);
    Step(2);   // 0.2 == half: not below
    Step(5);
    EXPECT_EQ(mEvents.Size(), 0u);
}

TEST_F(HydrologyFreezeUp, NonRiverCellsDoNotCount)
{
    Step(0);   // cells 10 and 11 are iced but are not rivers
    EXPECT_EQ(mEvents.Size(), 0u);
}

TEST_F(HydrologyFreezeUp, MeanFlowAtFloodMinFlowIsNotARiver)
{
    mConfig.floodMinFlow = 1.0f;   // every cell is now at or below the minimum
    Step(10);
    EXPECT_EQ(mEvents.Size(), 0u);
}

TEST_F(HydrologyFreezeUp, NoRiverCellsGivesZeroFractionAndNoEvent)
{
    std::vector<float> none(12, 0.0f);
    mDetector.Detect(mEvents, mIce.data(), none.data(), 12, mConfig);
    EXPECT_EQ(mEvents.Size(), 0u);
    mDetector.Detect(mEvents, mIce.data(), none.data(), 0, mConfig);
    EXPECT_EQ(mEvents.Size(), 0u);
}

TEST_F(HydrologyFreezeUp, ResetRearmsAndRestartsWeeks)
{
    Step(5);
    ASSERT_EQ(mEvents.Size(), 1u);
    mDetector.Reset();
    EXPECT_EQ(mDetector.WeeksSeen(), 0u);
    Step(5);
    ASSERT_EQ(mEvents.Size(), 1u);
    EXPECT_EQ(mEvents[0].week, 1u);
}

}  // namespace

// ---------------------------------------------------------------- HydroEventConfig (task 13)

namespace
{
using CoW::Hydrology::ApplyEventCaps;
using CoW::Hydrology::EventCapResult;
using CoW::Hydrology::HydroConfigError;
using CoW::Hydrology::HydroEventConfig;
using CoW::Hydrology::HydroOverlayConfig;
using CoW::Hydrology::ValidateHydroEventConfig;
using CoW::Hydrology::ValidateHydroOverlayConfig;

Json::Value ParseJson(const char* json)
{
    Json::Value v;
    if (json != nullptr)
    {
        Json::CharReaderBuilder b;
        std::string errs;
        std::istringstream in(json);
        EXPECT_TRUE(Json::parseFromStream(b, in, &v, &errs)) << errs;
    }
    return v;
}

bool ValidEvents(const char* json, HydroEventConfig& out, HydroConfigError& err)
{
    return ValidateHydroEventConfig(ParseJson(json), out, err);
}

bool ValidOverlay(const char* json, HydroOverlayConfig& out, HydroConfigError& err)
{
    return ValidateHydroOverlayConfig(ParseJson(json), out, err);
}

void ExpectEventDefaults(const HydroEventConfig& c)
{
    EXPECT_EQ(c.floodMinCells, 3u);
    EXPECT_EQ(c.dryMinCells, 3u);
    EXPECT_FLOAT_EQ(c.recordMargin, 0.05f);
    EXPECT_EQ(c.recordWarmupWeeks, 4u);
    EXPECT_FLOAT_EQ(c.freezeUpFraction, 0.5f);
}

void ExpectOverlayDefaults(const HydroOverlayConfig& c)
{
    EXPECT_EQ(c.inundation.maxPrimitives, 4000u);
    EXPECT_EQ(c.basinFullness.maxPrimitives, 4000u);
    EXPECT_EQ(c.flowArrows.maxPrimitives, 4000u);
    EXPECT_FLOAT_EQ(c.flowArrows.scale, 1.0f);
    EXPECT_FLOAT_EQ(c.flowArrows.threshold, 0.05f);
    EXPECT_STREQ(c.basinFullness.ramp.AsCStr(), "basin_fullness");
    EXPECT_STREQ(c.flowArrows.ramp.AsCStr(), "river_flow");
}

// Each case: block JSON, expected key substring.
struct BadCase { const char* json; const char* key; };

TEST(HydroEventConfig, NullAndEmptyBlockAreDefaults)
{
    HydroEventConfig c; HydroConfigError err;
    EXPECT_TRUE(ValidEvents(nullptr, c, err));
    ExpectEventDefaults(c);
    EXPECT_TRUE(ValidEvents("{}", c, err));
    ExpectEventDefaults(c);
    EXPECT_FALSE(err.IsSet());
}

TEST(HydroEventConfig, ValidValuesAreRead)
{
    HydroEventConfig c; HydroConfigError err;
    ASSERT_TRUE(ValidEvents(R"({"flood_min_cells":5,"dry_min_cells":7,"record_margin":0.25,"record_warmup_weeks":0,"freeze_up_fraction":1.0})", c, err));
    EXPECT_EQ(c.floodMinCells, 5u);
    EXPECT_EQ(c.dryMinCells, 7u);
    EXPECT_FLOAT_EQ(c.recordMargin, 0.25f);
    EXPECT_EQ(c.recordWarmupWeeks, 0u);
    EXPECT_FLOAT_EQ(c.freezeUpFraction, 1.0f);
}

TEST(HydroEventConfig, EveryBadEventKeyIsRejectedWithKeyNamedAndDefaultsUsed)
{
    const BadCase cases[] = {
        {R"({"flood_min_cells":0})", "flood_min_cells"},
        {R"({"flood_min_cells":-1})", "flood_min_cells"},
        {R"({"flood_min_cells":2.5})", "flood_min_cells"},
        {R"({"flood_min_cells":1000001})", "flood_min_cells"},
        {R"({"flood_min_cells":"3"})", "flood_min_cells"},
        {R"({"dry_min_cells":0})", "dry_min_cells"},
        {R"({"dry_min_cells":-4})", "dry_min_cells"},
        {R"({"dry_min_cells":1.5})", "dry_min_cells"},
        {R"({"dry_min_cells":1000001})", "dry_min_cells"},
        {R"({"dry_min_cells":true})", "dry_min_cells"},
        {R"({"record_margin":-0.1})", "record_margin"},
        {R"({"record_margin":"x"})", "record_margin"},
        {R"({"record_margin":null})", "record_margin"},
        {R"({"record_warmup_weeks":-1})", "record_warmup_weeks"},
        {R"({"record_warmup_weeks":521})", "record_warmup_weeks"},
        {R"({"record_warmup_weeks":1.5})", "record_warmup_weeks"},
        {R"({"freeze_up_fraction":0})", "freeze_up_fraction"},
        {R"({"freeze_up_fraction":-0.5})", "freeze_up_fraction"},
        {R"({"freeze_up_fraction":1.01})", "freeze_up_fraction"},
        {R"({"freeze_up_fraction":"half"})", "freeze_up_fraction"},
    };
    for (const BadCase& bc : cases)
    {
        HydroEventConfig c; c.dryMinCells = 99;   // must be reset to defaults on rejection
        HydroConfigError err;
        EXPECT_FALSE(ValidEvents(bc.json, c, err)) << bc.json;
        EXPECT_STREQ(err.key.AsCStr(), bc.key) << bc.json;
        EXPECT_FALSE(err.message.IsEmpty()) << bc.json;
        ExpectEventDefaults(c);
    }
}

TEST(HydroEventConfig, NaNAndInfinityAreRejected)
{
    // JSON text cannot carry NaN, so build the values directly.
    const double bad[] = {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()};
    for (double d : bad)
    {
        for (const char* key : {"record_margin", "freeze_up_fraction"})
        {
            Json::Value block(Json::objectValue);
            block[key] = d;
            HydroEventConfig c; HydroConfigError err;
            EXPECT_FALSE(ValidateHydroEventConfig(block, c, err)) << key;
            EXPECT_STREQ(err.key.AsCStr(), key);
            ExpectEventDefaults(c);
        }
    }
}

TEST(HydroEventConfig, NonObjectBlockIsRejectedNamingTheBlock)
{
    HydroEventConfig c; HydroConfigError err;
    EXPECT_FALSE(ValidEvents("[1]", c, err));
    EXPECT_STREQ(err.key.AsCStr(), "hydro_events");
    ExpectEventDefaults(c);
}

TEST(HydroEventConfig, BuildsDetectorConfigs)
{
    HydroEventConfig c; HydroConfigError err;
    ASSERT_TRUE(ValidEvents(R"({"flood_min_cells":5,"dry_min_cells":7,"record_margin":0.25,"record_warmup_weeks":9,"freeze_up_fraction":0.75})", c, err));
    EXPECT_EQ(c.FloodConfig().minSize, 5u);
    const DryRiverConfig d = c.DryConfig(0.1f, 0.3f);
    EXPECT_EQ(d.dryMinCells, 7u);
    EXPECT_FLOAT_EQ(d.lowFlowFraction, 0.1f);
    EXPECT_FLOAT_EQ(d.floodMinFlow, 0.3f);
    EXPECT_FLOAT_EQ(c.LakeConfig().recordMargin, 0.25f);
    EXPECT_EQ(c.LakeConfig().recordWarmupWeeks, 9u);
    const FreezeUpConfig f = c.FreezeConfig(0.6f, 0.3f);
    EXPECT_FLOAT_EQ(f.freezeUpFraction, 0.75f);
    EXPECT_FLOAT_EQ(f.iceCrossingMin, 0.6f);
    EXPECT_FLOAT_EQ(f.floodMinFlow, 0.3f);
}

TEST(HydroEventConfig, OverlayNullAndEmptyAreDefaults)
{
    HydroOverlayConfig c; HydroConfigError err;
    EXPECT_TRUE(ValidOverlay(nullptr, c, err));
    ExpectOverlayDefaults(c);
    EXPECT_TRUE(ValidOverlay(R"({"inundation":{},"flow_arrows":{}})", c, err));
    ExpectOverlayDefaults(c);
}

TEST(HydroEventConfig, OverlayValidValuesAreRead)
{
    HydroOverlayConfig c; HydroConfigError err;
    ASSERT_TRUE(ValidOverlay(R"({"inundation":{"max_primitives":10},
        "basin_fullness":{"max_primitives":20000,"ramp":"blues"},
        "flow_arrows":{"max_primitives":5,"ramp":"flow","scale":2.5,"threshold":0}})", c, err));
    EXPECT_EQ(c.inundation.maxPrimitives, 10u);
    EXPECT_EQ(c.basinFullness.maxPrimitives, 20000u);
    EXPECT_STREQ(c.basinFullness.ramp.AsCStr(), "blues");
    EXPECT_EQ(c.flowArrows.maxPrimitives, 5u);
    EXPECT_STREQ(c.flowArrows.ramp.AsCStr(), "flow");
    EXPECT_FLOAT_EQ(c.flowArrows.scale, 2.5f);
    EXPECT_FLOAT_EQ(c.flowArrows.threshold, 0.0f);
}

TEST(HydroEventConfig, EveryBadOverlayKeyIsRejectedWithKeyNamedAndDefaultsUsed)
{
    const BadCase cases[] = {
        {R"({"inundation":{"max_primitives":0}})", "inundation.max_primitives"},
        {R"({"inundation":{"max_primitives":-3}})", "inundation.max_primitives"},
        {R"({"inundation":{"max_primitives":20001}})", "inundation.max_primitives"},
        {R"({"inundation":{"max_primitives":1.5}})", "inundation.max_primitives"},
        {R"({"inundation":{"max_primitives":"many"}})", "inundation.max_primitives"},
        {R"({"basin_fullness":{"max_primitives":0}})", "basin_fullness.max_primitives"},
        {R"({"basin_fullness":{"max_primitives":20001}})", "basin_fullness.max_primitives"},
        {R"({"basin_fullness":{"ramp":""}})", "basin_fullness.ramp"},
        {R"({"basin_fullness":{"ramp":5}})", "basin_fullness.ramp"},
        {R"({"basin_fullness":{"ramp":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"}})", "basin_fullness.ramp"},
        {R"({"flow_arrows":{"max_primitives":0}})", "flow_arrows.max_primitives"},
        {R"({"flow_arrows":{"max_primitives":99999}})", "flow_arrows.max_primitives"},
        {R"({"flow_arrows":{"ramp":""}})", "flow_arrows.ramp"},
        {R"({"flow_arrows":{"ramp":false}})", "flow_arrows.ramp"},
        {R"({"flow_arrows":{"scale":0}})", "flow_arrows.scale"},
        {R"({"flow_arrows":{"scale":-1}})", "flow_arrows.scale"},
        {R"({"flow_arrows":{"scale":"big"}})", "flow_arrows.scale"},
        {R"({"flow_arrows":{"threshold":-0.01}})", "flow_arrows.threshold"},
        {R"({"flow_arrows":{"threshold":"low"}})", "flow_arrows.threshold"},
        {R"({"flow_arrows":3})", "flow_arrows"},
        {R"({"inundation":[]})", "inundation"},
    };
    for (const BadCase& bc : cases)
    {
        HydroOverlayConfig c; c.flowArrows.scale = 9.0f;   // must be reset to defaults on rejection
        HydroConfigError err;
        EXPECT_FALSE(ValidOverlay(bc.json, c, err)) << bc.json;
        EXPECT_STREQ(err.key.AsCStr(), bc.key) << bc.json;
        EXPECT_FALSE(err.message.IsEmpty()) << bc.json;
        ExpectOverlayDefaults(c);
    }
}

TEST(HydroEventConfig, OverlayNaNAndInfinityAreRejected)
{
    const double bad[] = {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()};
    for (double d : bad)
    {
        for (const char* key : {"scale", "threshold"})
        {
            Json::Value block(Json::objectValue);
            block["flow_arrows"][key] = d;
            HydroOverlayConfig c; HydroConfigError err;
            EXPECT_FALSE(ValidateHydroOverlayConfig(block, c, err)) << key;
            EXPECT_EQ(std::string(err.key.AsCStr()), std::string("flow_arrows.") + key);
            ExpectOverlayDefaults(c);
        }
    }
}

TEST(HydroEventConfig, OverlayNonObjectBlockIsRejected)
{
    HydroOverlayConfig c; HydroConfigError err;
    EXPECT_FALSE(ValidOverlay("5", c, err));
    EXPECT_STREQ(err.key.AsCStr(), "hydro_overlay");
    ExpectOverlayDefaults(c);
}

TEST(HydroEventConfig, CapKeepsFourLargestFirstAndCountsFive)
{
    const float sizes[] = {3, 9, 5, 7, 4};
    const EventCapResult r = ApplyEventCaps(sizes, 5);
    ASSERT_EQ(r.keptCount, 4u);
    EXPECT_EQ(r.kept[0], 1u);
    EXPECT_EQ(r.kept[1], 3u);
    EXPECT_EQ(r.kept[2], 2u);
    EXPECT_EQ(r.kept[3], 4u);
    EXPECT_EQ(r.dropped, 1u);
}

TEST(HydroEventConfig, CapOfExactlyFourDropsNothing)
{
    const float sizes[] = {1, 2, 3, 4};
    const EventCapResult r = ApplyEventCaps(sizes, 4);
    EXPECT_EQ(r.keptCount, 4u);
    EXPECT_EQ(r.dropped, 0u);
    EXPECT_EQ(r.kept[0], 3u);
    EXPECT_EQ(r.kept[3], 0u);
}

TEST(HydroEventConfig, CapOfZeroOrNullIsEmpty)
{
    const EventCapResult r = ApplyEventCaps(nullptr, 0);
    EXPECT_EQ(r.keptCount, 0u);
    EXPECT_EQ(r.dropped, 0u);
}

TEST(HydroEventConfig, CapUnderFourKeepsAllRanked)
{
    const float sizes[] = {2, 8};
    const EventCapResult r = ApplyEventCaps(sizes, 2);
    EXPECT_EQ(r.keptCount, 2u);
    EXPECT_EQ(r.kept[0], 1u);
    EXPECT_EQ(r.kept[1], 0u);
    EXPECT_EQ(r.dropped, 0u);
}

TEST(HydroEventConfig, CapTiesGoToLowestIndexAndOrderIsDeterministic)
{
    const float sizes[] = {5, 5, 5, 5, 5, 5};
    const EventCapResult r = ApplyEventCaps(sizes, 6);
    ASSERT_EQ(r.keptCount, 4u);
    for (uint32_t i = 0; i < 4; ++i) { EXPECT_EQ(r.kept[i], i); }
    EXPECT_EQ(r.dropped, 2u);
}

TEST(HydroEventConfig, CapManyEventsCountsEveryExcess)
{
    std::vector<float> sizes;
    for (int i = 0; i < 100; ++i) { sizes.push_back(static_cast<float>(i)); }
    const EventCapResult r = ApplyEventCaps(sizes.data(), 100);
    EXPECT_EQ(r.keptCount, 4u);
    EXPECT_EQ(r.dropped, 96u);
    EXPECT_EQ(r.kept[0], 99u);
    EXPECT_EQ(r.kept[3], 96u);
}

TEST(HydroEventConfig, CapRanksNaNLast)
{
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float sizes[] = {nan, 1, 2, 3, 4};
    const EventCapResult r = ApplyEventCaps(sizes, 5);
    ASSERT_EQ(r.keptCount, 4u);
    EXPECT_EQ(r.kept[0], 4u);
    EXPECT_EQ(r.kept[3], 1u);
    EXPECT_EQ(r.dropped, 1u);
}

// ---- Task 32 edge tests (exhaustive pass): empty and one-cell grids, merge then split, the cap on a long list ----

// The flood and dry-river detectors build a HexTopology, which requires a grid of at least 1 x 1 (DIA_ASSERT); the history
// events class never builds them for a 0 x 0 commit view (see HydrologyHistoryEvents.AZeroByZeroViewIsSkipped...). The two
// detectors with no topology take zero cells and zero basins.
TEST(HydrologyDetectorEdges, FreezeUpAndLakeRecordWithZeroCellsAndZeroBasinsAreSilentAndRepeatable)
{
    Dia::Core::Containers::DynamicArray<FreezeUp> freeze;
    FreezeUpDetector detector;
    detector.Detect(freeze, nullptr, nullptr, 0, FreezeUpConfig());
    EXPECT_EQ(0u, freeze.Size());   // no river cells: fraction 0, never a division by zero
    EXPECT_EQ(1u, detector.WeeksSeen());

    Dia::Core::Containers::DynamicArray<LakeRecord> records;
    LakeRecordTracker tracker;
    tracker.Detect(records, nullptr, nullptr, 0, LakeRecordConfig());
    EXPECT_EQ(0u, records.Size());
}

TEST(HydrologyDetectorEdges, FloodDetectorOnAOneCellGridStartsPersistsAndEnds)
{
    FloodEpisodeDetector flood(1, 1);
    FloodEpisodeConfig fc;
    Dia::Core::Containers::DynamicArray<FloodStart> starts;
    Dia::Core::Containers::DynamicArray<FloodEnd> ends;
    const uint8_t wet[1] = { 1 };
    const uint8_t dry[1] = { 0 };
    const float ratio[1] = { 3.0f };
    flood.Detect(starts, ends, wet, ratio, fc);
    ASSERT_EQ(1u, starts.Size());
    EXPECT_EQ(1u, starts[0].size);
    EXPECT_EQ(0u, starts[0].anchor);
    EXPECT_FLOAT_EQ(3.0f, starts[0].peakRatio);
    flood.Detect(starts, ends, wet, ratio, fc);
    EXPECT_EQ(0u, starts.Size());
    EXPECT_EQ(0u, ends.Size());
    flood.Detect(starts, ends, dry, ratio, fc);
    ASSERT_EQ(1u, ends.Size());
    EXPECT_EQ(2u, ends[0].weeks);
    EXPECT_EQ(1u, ends[0].peakSize);
}

TEST(HydrologyDetectorEdges, DryRiverDetectorOnAOneCellGridNeedsDryMinCellsOfOne)
{
    const float flow[1] = { 0.0f };
    const float mean[1] = { 1.0f };
    Dia::Core::Containers::DynamicArray<RiverDry> events;
    DryRiverConfig cfg;
    cfg.floodMinFlow = 0.5f;
    cfg.dryMinCells = 2;
    DryRiverDetector tooMany(1, 1);
    tooMany.Detect(events, flow, mean, nullptr, cfg);
    EXPECT_EQ(0u, events.Size());
    cfg.dryMinCells = 1;
    DryRiverDetector exact(1, 1);
    exact.Detect(events, flow, mean, nullptr, cfg);
    ASSERT_EQ(1u, events.Size());
    EXPECT_EQ(1u, events[0].size);
    EXPECT_EQ(0u, events[0].region);
}

TEST(HydrologyDetectorEdges, FreezeUpAndLakeRecordOnOneCellOneBasin)
{
    FreezeUpConfig fc;
    fc.freezeUpFraction = 1.0f;
    fc.iceCrossingMin = 0.5f;
    fc.floodMinFlow = 0.0f;
    FreezeUpDetector freeze;
    Dia::Core::Containers::DynamicArray<FreezeUp> events;
    const float mean[1] = { 1.0f };
    const float thaw[1] = { 0.0f };
    const float ice[1] = { 1.0f };
    freeze.Detect(events, thaw, mean, 1, fc);
    EXPECT_EQ(0u, events.Size());
    freeze.Detect(events, ice, mean, 1, fc);   // 1 of 1 river cells: fraction 1.0 == threshold
    ASSERT_EQ(1u, events.Size());
    EXPECT_FLOAT_EQ(1.0f, events[0].riverFraction);

    LakeRecordConfig lc;
    lc.recordMargin = 0.05f;
    lc.recordWarmupWeeks = 0;
    LakeRecordTracker tracker;
    Dia::Core::Containers::DynamicArray<LakeRecord> records;
    const float cap[1] = { 10.0f };
    const float l1[1] = { 1.0f };
    const float l2[1] = { 1.5f };
    tracker.Detect(records, l1, cap, 1, lc);
    EXPECT_EQ(0u, records.Size());
    tracker.Detect(records, l2, cap, 1, lc);
    ASSERT_EQ(1u, records.Size());
    EXPECT_EQ(0u, records[0].basin);
    EXPECT_EQ(LakeRecordKind::High, records[0].kind);
}

// AC 12: two floods merge (older id keeps), then the merged flood splits (one part gets a fresh id), then every part ends.
TEST_F(HydrologyFloodEpisode, TwoFloodsMergeThenSplitThenEveryEpisodeEndsOnce)
{
    Flood({Idx(1, 1), Idx(3, 1)});
    Step();
    ASSERT_EQ(2u, mStarts.Size());   // ids 1 and 2
    Flood({Idx(1, 1), Idx(2, 1), Idx(3, 1)});
    Step();
    EXPECT_EQ(0u, mStarts.Size());
    ASSERT_EQ(1u, mEnds.Size());     // id 2 absorbed
    EXPECT_EQ(2u, mEnds[0].id);

    Flood({Idx(1, 1), Idx(3, 1)});   // the middle cell dries: two equal parts
    Step();
    ASSERT_EQ(1u, mStarts.Size());   // one part is a new episode with the next id, never a reuse of 2
    EXPECT_EQ(3u, mStarts[0].id);
    EXPECT_EQ(0u, mEnds.Size());
    EXPECT_EQ(2u, mDetector.ActiveCount());

    Flood({});
    Step();
    ASSERT_EQ(2u, mEnds.Size());
    EXPECT_EQ(1u, mEnds[0].id);
    EXPECT_EQ(3u, mEnds[1].id);
    EXPECT_EQ(0u, mDetector.ActiveCount());
    Step();
    EXPECT_EQ(0u, mEnds.Size());     // nothing ends twice
}

// AC 16: more than four dry reaches at once are all detected by the detector; the cap is the caller's (ApplyEventCaps).
TEST(HydrologyDetectorEdges, SixDryReachesAreAllReportedAndTheCapKeepsTheFourLargest)
{
    const uint32_t w = 8, h = 20;
    DryRiverDetector detector(w, h);
    std::vector<float> flow(w * h, 1.0f), mean(w * h, 1.0f);
    DryRiverConfig cfg;
    cfg.dryMinCells = 1;
    cfg.floodMinFlow = 0.5f;
    // Six reaches in column 0, three rows apart (never adjacent). Two of them get a second cell directly below.
    const uint32_t anchors[6] = { 0 * w, 3 * w, 6 * w, 9 * w, 12 * w, 15 * w };
    for (uint32_t a : anchors) { flow[a] = 0.0f; }
    flow[anchors[5] + w] = 0.0f;       // set 5 has two cells (the cell below it is vertically adjacent)
    flow[anchors[4] + w] = 0.0f;       // and so does set 4
    Dia::Core::Containers::DynamicArray<RiverDry> events;
    detector.Detect(events, flow.data(), mean.data(), nullptr, cfg);
    ASSERT_EQ(6u, events.Size());
    std::vector<float> sizes;
    for (uint32_t i = 0; i < events.Size(); ++i) { sizes.push_back(static_cast<float>(events[i].size)); }
    const CoW::Hydrology::EventCapResult capped = CoW::Hydrology::ApplyEventCaps(sizes.data(), 6);
    EXPECT_EQ(4u, capped.keptCount);
    EXPECT_EQ(2u, capped.dropped);
    EXPECT_EQ(2.0f, sizes[capped.kept[0]]);   // the two-cell sets come first
    EXPECT_EQ(2.0f, sizes[capped.kept[1]]);
}

}  // namespace
