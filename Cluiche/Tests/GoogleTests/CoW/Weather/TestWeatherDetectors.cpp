// A4 Weather-Debug: precipitation history adapter and weather detectors.
#include <gtest/gtest.h>

#include <Shared/Weather/Debug/IPrecipitationHistory.h>
#include <Shared/Weather/Debug/PrecipitationHistoryAdapter.h>
#include <Shared/Weather/Debug/StormDetector.h>
#include <Shared/Weather/Debug/DroughtDetector.h>
#include <Shared/World/WorldSimNames.h>

#include <DiaCellHistory/CellHistoryRecorder.h>
#include <DiaCellHistory/Testing/StubGrid.h>
#include <DiaCellLayers/CellLayerRegistry.h>
#include <DiaValueSchema/ValueSchemaService.h>
#include <DiaValueSchema/ValueInfo.h>
#include <DiaGeometry2D/Grid/HexTopology.h>

#include <cstring>
#include <vector>

namespace
{
using CoW::Weather::IPrecipitationHistory;
using CoW::Weather::PrecipitationHistoryAdapter;
using Dia::CellHistory::CellHistoryRecorder;
using Dia::CellHistory::HistoryConfig;
using Dia::CellHistory::SampleInfo;
using Dia::CellHistory::Testing::StubGrid;
using Dia::CellLayers::CellLayerRegistry;
using Dia::Core::StringCRC;
using Dia::ValueSchema::ValueSchemaService;

constexpr uint32_t kCellCount = 48;  // 8x6 grid

class WeatherDetectorHistory : public ::testing::Test
{
protected:
	void SetUp() override
	{
		mGrid = std::make_unique<StubGrid>(8, 6, "hex.flat.oddq");
		// Use category layer for testing since it doesn't need schema min/max
		mGrid->AddCategoryLayer("weather.precipitation", 0, "weather");
		mGrid->AddFloatLayer("other.layer", 0.0f, "test");

		mRegistry = std::make_unique<CellLayerRegistry>();
		mGrid->RegisterAll(*mRegistry);

		HistoryConfig config;
		config.mGrid.SetText("test.stubgrid");
		config.mMaxAggregateLayers = 64;
		config.mCellBudgetMB = 10;
		config.mAggregateBudgetMB = 10;
		config.mEventBudgetMB = 10;

		mRecorder = std::make_unique<CellHistoryRecorder>(*mRegistry, nullptr, config, 12345);

		// Sample once to aggregate layers, track the precipitation layer, then sample again
		// so tracked data is available from sample 1 onwards
		SampleInfo info;
		info.tick = 0;
		info.label = "init";
		info.band = 0;
		mRecorder->Sample(info);

		StringCRC precipId = StringCRC(CoW::World::LayerId("weather", "precipitation").c_str());
		Dia::CellHistory::CellHistoryRecorder::TrackResult result;
		mRecorder->Track(&precipId, 1, result);

		// Sample again so we have one tracked sample
		info.tick = 1;
		mRecorder->Sample(info);
	}

	void SampleWeek(uint64_t week, const std::vector<float>& precipValues)
	{
		// Set the precipitation values in the grid
		for (uint32_t i = 0; i < precipValues.size() && i < kCellCount; ++i)
		{
			mGrid->Set("weather.precipitation", i, precipValues[i]);
		}
		mGrid->BumpVersion("weather.precipitation");

		// Sample into the recorder
		SampleInfo info;
		info.tick = week;
		info.label = "week";
		info.band = 0;
		mRecorder->Sample(info);
	}

	std::unique_ptr<StubGrid> mGrid;
	std::unique_ptr<CellLayerRegistry> mRegistry;
	std::unique_ptr<CellHistoryRecorder> mRecorder;
};

TEST_F(WeatherDetectorHistory, UntrackedLayerReportsNotTracked)
{
	StringCRC untrackedId = StringCRC("not.tracked");
	PrecipitationHistoryAdapter adapter(*mRecorder, untrackedId);

	EXPECT_FALSE(adapter.IsTracked());
	EXPECT_EQ(0u, adapter.RetainedWeeks());
}

TEST_F(WeatherDetectorHistory, TrackedLayerReportsTracked)
{
	StringCRC precipId = StringCRC(CoW::World::LayerId("weather", "precipitation").c_str());
	PrecipitationHistoryAdapter adapter(*mRecorder, precipId);

	EXPECT_TRUE(adapter.IsTracked());
}

TEST_F(WeatherDetectorHistory, RetainedWeeksMatchesRecordedSamples)
{
	StringCRC precipId = StringCRC(CoW::World::LayerId("weather", "precipitation").c_str());
	PrecipitationHistoryAdapter adapter(*mRecorder, precipId);

	// SetUp() tracked and sampled once
	EXPECT_EQ(1u, adapter.RetainedWeeks());

	// Sample 3 more weeks
	SampleWeek(2, std::vector<float>(kCellCount, 1.0f));
	EXPECT_EQ(2u, adapter.RetainedWeeks());

	SampleWeek(3, std::vector<float>(kCellCount, 2.0f));
	EXPECT_EQ(3u, adapter.RetainedWeeks());

	SampleWeek(4, std::vector<float>(kCellCount, 3.0f));
	EXPECT_EQ(4u, adapter.RetainedWeeks());
}

TEST_F(WeatherDetectorHistory, ReadWeekReturnsPlantedValuesNewestLast)
{
	StringCRC precipId = StringCRC(CoW::World::LayerId("weather", "precipitation").c_str());
	PrecipitationHistoryAdapter adapter(*mRecorder, precipId);

	// Plant 3 weeks with distinct values (SetUp already sampled init)
	std::vector<float> week1(kCellCount, 10.0f);
	std::vector<float> week2(kCellCount, 20.0f);
	std::vector<float> week3(kCellCount, 30.0f);

	SampleWeek(2, week1);
	SampleWeek(3, week2);
	SampleWeek(4, week3);

	ASSERT_EQ(4u, adapter.RetainedWeeks());  // init + 3 planted weeks

	// weeksAgo 0 = newest (week 3)
	std::vector<float> read(kCellCount);
	ASSERT_TRUE(adapter.ReadWeek(0, read.data(), kCellCount));
	EXPECT_FLOAT_EQ(30.0f, read[0]);

	// weeksAgo 1 = middle (week 2)
	ASSERT_TRUE(adapter.ReadWeek(1, read.data(), kCellCount));
	EXPECT_FLOAT_EQ(20.0f, read[0]);

	// weeksAgo 2 = older (week 1)
	ASSERT_TRUE(adapter.ReadWeek(2, read.data(), kCellCount));
	EXPECT_FLOAT_EQ(10.0f, read[0]);

	// weeksAgo 3 = oldest (init week with 0.0)
	ASSERT_TRUE(adapter.ReadWeek(3, read.data(), kCellCount));
	EXPECT_FLOAT_EQ(0.0f, read[0]);

	// weeksAgo 4 = out of range
	EXPECT_FALSE(adapter.ReadWeek(4, read.data(), kCellCount));
}

TEST_F(WeatherDetectorHistory, PendingWeekAppendsAsNewest)
{
	StringCRC precipId = StringCRC(CoW::World::LayerId("weather", "precipitation").c_str());
	PrecipitationHistoryAdapter adapter(*mRecorder, precipId);

	// Sample 2 more weeks (SetUp already sampled init)
	SampleWeek(2, std::vector<float>(kCellCount, 10.0f));
	SampleWeek(3, std::vector<float>(kCellCount, 20.0f));
	ASSERT_EQ(3u, adapter.RetainedWeeks());  // init + 2 sampled

	// Set a pending week (not yet sampled)
	std::vector<float> pending(kCellCount, 99.0f);
	adapter.SetPendingWeek(pending.data(), kCellCount);

	// Now we have 4 weeks total (init + 2 sampled + 1 pending)
	EXPECT_EQ(4u, adapter.RetainedWeeks());

	std::vector<float> read(kCellCount);

	// weeksAgo 0 = pending week (newest)
	ASSERT_TRUE(adapter.ReadWeek(0, read.data(), kCellCount));
	EXPECT_FLOAT_EQ(99.0f, read[0]);

	// weeksAgo 1 = sampled week 3
	ASSERT_TRUE(adapter.ReadWeek(1, read.data(), kCellCount));
	EXPECT_FLOAT_EQ(20.0f, read[0]);

	// weeksAgo 2 = sampled week 2
	ASSERT_TRUE(adapter.ReadWeek(2, read.data(), kCellCount));
	EXPECT_FLOAT_EQ(10.0f, read[0]);

	// Clear pending
	adapter.ClearPendingWeek();
	EXPECT_EQ(3u, adapter.RetainedWeeks());
}

TEST_F(WeatherDetectorHistory, CellCountMatchesGrid)
{
	StringCRC precipId = StringCRC(CoW::World::LayerId("weather", "precipitation").c_str());
	PrecipitationHistoryAdapter adapter(*mRecorder, precipId);

	EXPECT_EQ(kCellCount, adapter.CellCount());
}

TEST_F(WeatherDetectorHistory, ReadWeekFailsWithWrongCellCount)
{
	StringCRC precipId = StringCRC(CoW::World::LayerId("weather", "precipitation").c_str());
	PrecipitationHistoryAdapter adapter(*mRecorder, precipId);

	SampleWeek(1, std::vector<float>(kCellCount, 10.0f));

	std::vector<float> read(kCellCount);
	EXPECT_FALSE(adapter.ReadWeek(0, read.data(), kCellCount + 1));
	EXPECT_FALSE(adapter.ReadWeek(0, read.data(), kCellCount - 1));
}

}  // namespace

// ========================================
// Storm Detector Tests (AC 18, 27, 28)
// ========================================

namespace
{
class WeatherDetectorStorm : public ::testing::Test
{
protected:
	// 8 x 6 hex grid. Storm shapes are laid along row 2 (cells 16..23): same-row cells are always hex neighbours and,
	// with every other cell at high pressure, a row segment is exactly one connected region.
	static constexpr uint32_t kWidth = 8;
	static constexpr uint32_t kHeight = 6;
	static constexpr uint32_t kCells = kWidth * kHeight;
	static constexpr uint32_t kRow2 = 2 * kWidth;

	void SetUp() override
	{
		mNeighbours.Reserve(kCells * 6);
		mPressure.Reserve(kCells);
		Dia::Geometry2D::HexTopology topo(static_cast<int>(kWidth), static_cast<int>(kHeight));
		for (uint32_t c = 0; c < kCells; ++c)
		{
			for (uint32_t d = 0; d < 6; ++d) { mNeighbours.Add(topo.NeighbourAt(c, d)); }
		}
		for (uint32_t i = 0; i < kCells; ++i) { mPressure.Add(1.0f); }
	}

	void Calm() { for (uint32_t i = 0; i < kCells; ++i) { mPressure[i] = 1.0f; } }
	// Low pressure on row-2 columns [first, last].
	void Low(uint32_t first, uint32_t last, float p = 0.2f) { for (uint32_t c = first; c <= last; ++c) { mPressure[kRow2 + c] = p; } }
	void Detect(Dia::Core::Containers::DynamicArray<CoW::Weather::StormInfo>& out) { mDetector.Detect(out, &mPressure[0], &mNeighbours[0], 0.3f); }
	static const CoW::Weather::StormInfo* WithSize(const Dia::Core::Containers::DynamicArray<CoW::Weather::StormInfo>& s, uint32_t size)
	{
		for (uint32_t i = 0; i < s.Size(); ++i) { if (s[i].size == size) { return &s[i]; } }
		return nullptr;
	}

	Dia::Core::Containers::DynamicArray<uint32_t> mNeighbours;
	Dia::Core::Containers::DynamicArray<float> mPressure;
	CoW::Weather::StormDetector mDetector{ kCells, kWidth, kHeight };
};

TEST_F(WeatherDetectorStorm, DetectsConnectedLowPressureRegionWithSizeAnchorAndCentroid)
{
	Low(1, 3, 0.25f);
	mPressure[kRow2 + 2] = 0.10f;   // anchor
	Dia::Core::Containers::DynamicArray<CoW::Weather::StormInfo> storms;
	Detect(storms);
	ASSERT_EQ(1u, storms.Size());
	EXPECT_EQ(3u, storms[0].size);
	EXPECT_EQ(kRow2 + 2, storms[0].anchor);
	EXPECT_FLOAT_EQ(0.10f, storms[0].minPressure);
	EXPECT_FLOAT_EQ(2.0f, storms[0].centroidCol);
	EXPECT_FLOAT_EQ(2.0f, storms[0].centroidRow);
	EXPECT_EQ(1u, storms[0].id);
	EXPECT_TRUE(storms[0].isNew);
}

TEST_F(WeatherDetectorStorm, AnchorTiesGoToTheLowestIndex)
{
	Low(4, 6, 0.2f);
	Dia::Core::Containers::DynamicArray<CoW::Weather::StormInfo> storms;
	Detect(storms);
	ASSERT_EQ(1u, storms.Size());
	EXPECT_EQ(kRow2 + 4, storms[0].anchor);
}

TEST_F(WeatherDetectorStorm, PressureAtTheThresholdIsNotAStorm)
{
	Low(1, 3, 0.3f);
	Dia::Core::Containers::DynamicArray<CoW::Weather::StormInfo> storms;
	Detect(storms);
	EXPECT_EQ(0u, storms.Size());
}

TEST_F(WeatherDetectorStorm, PersistingStormKeepsOneIdAndTheCentroidFollowsIt)
{
	Dia::Core::Containers::DynamicArray<CoW::Weather::StormInfo> storms;
	uint32_t id = 0;
	for (uint32_t week = 0; week < 4; ++week)   // moves one column east per week, always overlapping last week
	{
		Calm();
		Low(week, week + 2);
		Detect(storms);
		ASSERT_EQ(1u, storms.Size()) << "week " << week;
		if (week == 0) { id = storms[0].id; EXPECT_TRUE(storms[0].isNew); }
		else           { EXPECT_EQ(id, storms[0].id) << "week " << week; EXPECT_FALSE(storms[0].isNew); }
		EXPECT_FLOAT_EQ(static_cast<float>(week + 1), storms[0].centroidCol) << "week " << week;
	}
}

TEST_F(WeatherDetectorStorm, SplitKeepsTheIdOnTheLargerPartAndGivesTheSmallerANewId)
{
	Dia::Core::Containers::DynamicArray<CoW::Weather::StormInfo> storms;
	Low(0, 6);
	Detect(storms);
	ASSERT_EQ(1u, storms.Size());
	const uint32_t id = storms[0].id;

	Calm();
	Low(0, 3);   // 4 cells
	Low(5, 6);   // 2 cells
	Detect(storms);
	ASSERT_EQ(2u, storms.Size());
	const CoW::Weather::StormInfo* larger = WithSize(storms, 4);
	const CoW::Weather::StormInfo* smaller = WithSize(storms, 2);
	ASSERT_NE(nullptr, larger);
	ASSERT_NE(nullptr, smaller);
	EXPECT_EQ(id, larger->id);
	EXPECT_FALSE(larger->isNew);
	EXPECT_NE(id, smaller->id);
	EXPECT_GT(smaller->id, id);
	EXPECT_TRUE(smaller->isNew);
}

TEST_F(WeatherDetectorStorm, MergeKeepsTheOlderId)
{
	Dia::Core::Containers::DynamicArray<CoW::Weather::StormInfo> storms;
	Low(5, 6);
	Detect(storms);
	ASSERT_EQ(1u, storms.Size());
	const uint32_t older = storms[0].id;

	Low(0, 1);   // a second, younger storm appears to the west
	Detect(storms);
	ASSERT_EQ(2u, storms.Size());
	const uint32_t younger = storms[0].id == older ? storms[1].id : storms[0].id;
	EXPECT_GT(younger, older);

	Calm();
	Low(0, 7);   // one region covers both (equal overlap with each); the older id wins
	Detect(storms);
	ASSERT_EQ(1u, storms.Size());
	EXPECT_EQ(older, storms[0].id);
	EXPECT_FALSE(storms[0].isNew);
}

TEST_F(WeatherDetectorStorm, IdsAreNeverReusedWithinAWorld)
{
	Dia::Core::Containers::DynamicArray<CoW::Weather::StormInfo> storms;
	Low(1, 3);
	Detect(storms);
	ASSERT_EQ(1u, storms.Size());
	const uint32_t first = storms[0].id;

	Calm();
	Detect(storms);   // the storm is over
	EXPECT_EQ(0u, storms.Size());

	Low(1, 3);        // a new storm in the same place is a new storm
	Detect(storms);
	ASSERT_EQ(1u, storms.Size());
	EXPECT_NE(first, storms[0].id);
	EXPECT_TRUE(storms[0].isNew);
}

TEST_F(WeatherDetectorStorm, ResetRestartsIdsAndForgetsLastWeek)
{
	Dia::Core::Containers::DynamicArray<CoW::Weather::StormInfo> storms;
	Low(1, 2);
	Detect(storms);
	Low(5, 6);   // two separate storms now (column 4 stays high), ids 1 and 2
	Detect(storms);
	ASSERT_EQ(2u, storms.Size());
	mDetector.Reset();
	Detect(storms);
	ASSERT_EQ(2u, storms.Size());
	EXPECT_EQ(1u, storms[0].id);   // ids restart from 1 in region order
	EXPECT_EQ(2u, storms[1].id);
	EXPECT_TRUE(storms[0].isNew);  // after a world change or import, live storms re-announce
	EXPECT_TRUE(storms[1].isNew);
}

TEST_F(WeatherDetectorStorm, DetectionIsDeterministic)
{
	CoW::Weather::StormDetector a(kCells, kWidth, kHeight);
	CoW::Weather::StormDetector b(kCells, kWidth, kHeight);
	Dia::Core::Containers::DynamicArray<CoW::Weather::StormInfo> sa;
	Dia::Core::Containers::DynamicArray<CoW::Weather::StormInfo> sb;
	for (uint32_t i = 0; i < kCells; ++i) { mPressure[i] = (i * 37u % 11u) < 4u ? 0.1f : 0.9f; }
	a.Detect(sa, &mPressure[0], &mNeighbours[0], 0.3f);
	b.Detect(sb, &mPressure[0], &mNeighbours[0], 0.3f);
	ASSERT_EQ(sa.Size(), sb.Size());
	ASSERT_GT(sa.Size(), 1u);
	for (uint32_t i = 0; i < sa.Size(); ++i)
	{
		EXPECT_EQ(sa[i].id, sb[i].id);
		EXPECT_EQ(sa[i].anchor, sb[i].anchor);
		EXPECT_EQ(sa[i].size, sb[i].size);
	}
}

}  // namespace

// ========================================
// Drought Detector Tests (AC 20)
// ========================================

namespace
{
class FakePrecipHistory : public CoW::Weather::IPrecipitationHistory
{
public:
	FakePrecipHistory(uint32_t cellCount, uint32_t weeks, bool tracked)
		: mCellCount(cellCount), mWeeks(weeks), mTracked(tracked)
	{
		mData.Reserve(cellCount * weeks > 0 ? cellCount * weeks : 1);
		for (uint32_t i = 0; i < cellCount * weeks; ++i)
		{
			mData.Add(0.5f);   // wet unless a test sets a cell dry
		}
	}

	void Set(uint32_t cell, uint32_t weeksAgo, float value)
	{
		uint32_t idx = weeksAgo * mCellCount + cell;
		if (idx < mData.Size()) mData[idx] = value;
	}

	bool IsTracked() const override { return mTracked; }
	uint32_t RetainedWeeks() const override { return mTracked ? mWeeks : 0; }
	uint32_t CellCount() const override { return mCellCount; }

	bool ReadWeek(uint32_t weeksAgo, float* out, uint32_t n) const override
	{
		if (!mTracked || weeksAgo >= mWeeks || n != mCellCount) return false;
		for (uint32_t i = 0; i < mCellCount; ++i)
		{
			out[i] = mData[weeksAgo * mCellCount + i];
		}
		return true;
	}

private:
	uint32_t mCellCount;
	uint32_t mWeeks;
	bool mTracked;
	Dia::Core::Containers::DynamicArray<float> mData;
};

class WeatherDetectorDrought : public ::testing::Test
{
protected:
	static constexpr uint32_t kCells = 48;
	using RegionId = Draoi::HexWorld::RegionId;

	void SetUp() override
	{
		mRegions.Reserve(kCells);
		for (uint32_t i = 0; i < kCells; ++i) { mRegions.Add(static_cast<RegionId>(1)); }
	}
	static void Dry(FakePrecipHistory& h, uint32_t cell, uint32_t weeks) { for (uint32_t w = 0; w < weeks; ++w) { h.Set(cell, w, 0.01f); } }

	Dia::Core::Containers::DynamicArray<RegionId> mRegions;
	CoW::Weather::DroughtDetector mDetector{ kCells };
};

TEST_F(WeatherDetectorDrought, FlagsExactlyTheCellsDryInEveryWeekOfTheWindow)
{
	FakePrecipHistory history(kCells, 4, true);   // every cell wet unless set
	Dry(history, 0, 3);
	Dry(history, 1, 3);
	Dry(history, 2, 3);
	history.Set(3, 0, 0.01f);   // cell 3: dry, WET, dry -> excluded
	history.Set(3, 1, 0.05f);
	history.Set(3, 2, 0.01f);
	Dry(history, 4, 2);         // cell 4: dry only for the newest 2 of 3 -> excluded
	history.Set(5, 0, 0.02f);   // exactly the threshold is not dry
	history.Set(5, 1, 0.01f);
	history.Set(5, 2, 0.01f);

	ASSERT_EQ(CoW::Weather::DroughtError::None, mDetector.Detect(history, &mRegions[0], 3, 0.02f));
	ASSERT_EQ(1u, mDetector.RegionCount());
	EXPECT_EQ(1u, mDetector.Region(0).region);
	ASSERT_EQ(3u, mDetector.Region(0).count);
	EXPECT_EQ(0u, mDetector.RegionCells(0)[0]);
	EXPECT_EQ(1u, mDetector.RegionCells(0)[1]);
	EXPECT_EQ(2u, mDetector.RegionCells(0)[2]);
}

TEST_F(WeatherDetectorDrought, OnlyTheLastWeeksCountAnOlderWetWeekDoesNotMatter)
{
	FakePrecipHistory history(kCells, 4, true);
	Dry(history, 7, 2);   // weeks 0, 1 dry; week 2 and 3 wet
	ASSERT_EQ(CoW::Weather::DroughtError::None, mDetector.Detect(history, &mRegions[0], 2, 0.02f));
	ASSERT_EQ(1u, mDetector.DryCellCount());
	EXPECT_EQ(7u, mDetector.DryCells()[0]);
}

TEST_F(WeatherDetectorDrought, GroupsByRegionAscendingAndSkipsCellsWithNoRegion)
{
	FakePrecipHistory history(kCells, 2, true);
	for (uint32_t c : { 0u, 1u, 2u, 10u, 11u, 12u, 20u }) { Dry(history, c, 2); }
	for (uint32_t i = 0; i < kCells; ++i) { mRegions[i] = static_cast<RegionId>(i < 10 ? 3 : 2); }
	mRegions[20] = Draoi::HexWorld::kNoRegion;   // ocean

	ASSERT_EQ(CoW::Weather::DroughtError::None, mDetector.Detect(history, &mRegions[0], 2, 0.02f));
	ASSERT_EQ(2u, mDetector.RegionCount());
	EXPECT_EQ(2u, mDetector.Region(0).region);   // ascending region id
	ASSERT_EQ(3u, mDetector.Region(0).count);
	EXPECT_EQ(10u, mDetector.RegionCells(0)[0]);
	EXPECT_EQ(3u, mDetector.Region(1).region);
	ASSERT_EQ(3u, mDetector.Region(1).count);
	EXPECT_EQ(0u, mDetector.RegionCells(1)[0]);
	EXPECT_EQ(6u, mDetector.DryCellCount());
}

TEST_F(WeatherDetectorDrought, NothingDryGivesNoRegions)
{
	FakePrecipHistory history(kCells, 3, true);
	ASSERT_EQ(CoW::Weather::DroughtError::None, mDetector.Detect(history, &mRegions[0], 3, 0.02f));
	EXPECT_EQ(0u, mDetector.RegionCount());
	EXPECT_EQ(0u, mDetector.DryCellCount());
}

TEST_F(WeatherDetectorDrought, ErrorWhenNotTracked)
{
	FakePrecipHistory history(kCells, 0, false);
	EXPECT_EQ(CoW::Weather::DroughtError::NotTracked, mDetector.Detect(history, &mRegions[0], 2, 0.02f));
	EXPECT_EQ(0u, mDetector.RegionCount());
	EXPECT_NE(nullptr, strstr(CoW::Weather::DroughtDetector::ErrorText(CoW::Weather::DroughtError::NotTracked), "not tracked"));
}

TEST_F(WeatherDetectorDrought, ErrorWhenTheWindowIsShorterNamesTheRetainedWeeks)
{
	FakePrecipHistory history(kCells, 2, true);
	EXPECT_EQ(CoW::Weather::DroughtError::WindowTooShort, mDetector.Detect(history, &mRegions[0], 5, 0.02f));
	EXPECT_EQ(2u, mDetector.RetainedWeeks());
}

TEST_F(WeatherDetectorDrought, AWindowExactlyEqualToTheRetainedWeeksIsAllowed)
{
	FakePrecipHistory history(kCells, 3, true);
	Dry(history, 9, 3);
	ASSERT_EQ(CoW::Weather::DroughtError::None, mDetector.Detect(history, &mRegions[0], 3, 0.02f));
	EXPECT_EQ(1u, mDetector.DryCellCount());
}

TEST_F(WeatherDetectorDrought, ZeroWeeksIsRejected)
{
	FakePrecipHistory history(kCells, 3, true);
	EXPECT_EQ(CoW::Weather::DroughtError::BadWeeks, mDetector.Detect(history, &mRegions[0], 0, 0.02f));
}

TEST_F(WeatherDetectorDrought, AnErrorClearsThePreviousResult)
{
	FakePrecipHistory history(kCells, 3, true);
	Dry(history, 9, 3);
	ASSERT_EQ(CoW::Weather::DroughtError::None, mDetector.Detect(history, &mRegions[0], 3, 0.02f));
	ASSERT_EQ(1u, mDetector.RegionCount());
	EXPECT_EQ(CoW::Weather::DroughtError::WindowTooShort, mDetector.Detect(history, &mRegions[0], 4, 0.02f));
	EXPECT_EQ(0u, mDetector.RegionCount());
}

// Task 20: Detect has a minimum region size (default 1) so regions below it take no id and are not carried over.
TEST_F(WeatherDetectorStorm, MinSizeSkipsSmallRegionsWithoutConsumingIds)
{
	Dia::Core::Containers::DynamicArray<CoW::Weather::StormInfo> storms;
	Low(0, 1);   // two cells: below the minimum
	mDetector.Detect(storms, &mPressure[0], &mNeighbours[0], 0.3f, 3);
	EXPECT_EQ(0u, storms.Size());
	EXPECT_EQ(1u, mDetector.NextId());
	Calm();
	Low(0, 2);   // three cells
	mDetector.Detect(storms, &mPressure[0], &mNeighbours[0], 0.3f, 3);
	ASSERT_EQ(1u, storms.Size());
	EXPECT_EQ(1u, storms[0].id);
	EXPECT_TRUE(storms[0].isNew);
}

TEST_F(WeatherDetectorStorm, DefaultMinSizeKeepsSingleCellRegions)
{
	Dia::Core::Containers::DynamicArray<CoW::Weather::StormInfo> storms;
	Low(0, 0);
	Detect(storms);
	EXPECT_EQ(1u, storms.Size());
}

// Task 20: the centroid is also reported in hex axial space (odd-q: q = col, r = row - (col - (col & 1)) / 2).
TEST_F(WeatherDetectorStorm, AxialCentroidAveragesAxialCoordinates)
{
	Dia::Core::Containers::DynamicArray<CoW::Weather::StormInfo> storms;
	Low(0, 2);   // row 2, cols 0..2: axial (0,2) (1,2) (2,1)
	Detect(storms);
	ASSERT_EQ(1u, storms.Size());
	EXPECT_NEAR(1.0f, storms[0].centroidQ, 1e-5f);
	EXPECT_NEAR(5.0f / 3.0f, storms[0].centroidR, 1e-5f);
}

}  // namespace
