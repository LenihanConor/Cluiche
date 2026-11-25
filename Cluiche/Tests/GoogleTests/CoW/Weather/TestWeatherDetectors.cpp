// A4 Weather-Debug Task 2: precipitation history adapter for drought detection.
#include <gtest/gtest.h>

#include <Shared/Weather/Debug/IPrecipitationHistory.h>
#include <Shared/Weather/Debug/PrecipitationHistoryAdapter.h>
#include <Shared/World/WorldSimNames.h>

#include <DiaCellHistory/CellHistoryRecorder.h>
#include <DiaCellHistory/Testing/StubGrid.h>
#include <DiaCellLayers/CellLayerRegistry.h>
#include <DiaValueSchema/ValueSchemaService.h>
#include <DiaValueSchema/ValueInfo.h>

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
