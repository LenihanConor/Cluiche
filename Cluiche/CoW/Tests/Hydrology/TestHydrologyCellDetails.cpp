#include <gtest/gtest.h>
#include <World/Hydrology/Debug/WaterByStore.h>
#include "HydrologyStageTestFixture.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>

// Task 14 (AC 11 re-expressed, AC 17). Suite prefix HydrologyWaterByStore.
namespace
{
using CoW::Hydrology::WaterByStore;
using Draoi::HexWorld::Hydrology::WaterTotals;

TEST(HydrologyWaterByStore, CopiesEveryFieldFromTotals)
{
    WaterTotals t;
    t.in = 1; t.seaOut = 2; t.etOut = 3; t.drawOut = 4; t.drawUnmet = 5; t.basinEvapOut = 6; t.fixedLakeMakeup = 7;
    t.storage = 8; t.error = 9;
    t.soilStore = 10; t.groundStore = 11; t.surfaceStore = 12; t.riverStore = 13; t.basinStore = 14; t.iceStore = 15; t.glacierStore = 16;
    t.floodedCells = 17; t.deepCells = 18; t.glacierCells = 19; t.largestTreeNodes = 20;
    const WaterByStore w = WaterByStore::FromTotals(t);
    EXPECT_EQ(1, w.in); EXPECT_EQ(2, w.seaOut); EXPECT_EQ(3, w.etOut); EXPECT_EQ(4, w.drawOut);
    EXPECT_EQ(5, w.drawUnmet); EXPECT_EQ(6, w.basinEvapOut); EXPECT_EQ(7, w.fixedLakeMakeup);
    EXPECT_EQ(8, w.storage); EXPECT_EQ(9, w.error);
    EXPECT_EQ(10, w.soil); EXPECT_EQ(11, w.ground); EXPECT_EQ(12, w.surface); EXPECT_EQ(13, w.riverStore);
    EXPECT_EQ(14, w.basins); EXPECT_EQ(15, w.ice); EXPECT_EQ(16, w.glacier);
    EXPECT_EQ(17u, w.floodedCells); EXPECT_EQ(18u, w.deepCells); EXPECT_EQ(19u, w.glacierCells);
    EXPECT_EQ(20u, w.largestTreeNodes);
    EXPECT_TRUE(w.largestTreeNodesKnown);
}

TEST(HydrologyWaterByStore, DefaultRecordIsUnknownTreeSize)
{
    const WaterByStore w;
    EXPECT_FALSE(w.largestTreeNodesKnown);
    EXPECT_EQ(0.0, w.StoreSum());
}

// AC 11: on a stepped hand-built grid the stores sum to storage and the flows match the totals.
TEST(HydrologyWaterByStore, StoresSumToStorageOverSeveralWeeks)
{
    HydrologySimulation sim;
    const HydrologyParameters params = Draoi::HexWorld::Hydrology::MakeTestParameters(T::ShippedBiomeRegistry());
    Dia::Core::Containers::String256 err;
    ASSERT_TRUE(sim.Initialise(MakeLandTerrain(), params, T::ShippedBiomeRegistry(), err)) << err.AsCStr();
    FixedWaterInput driver(kW * kH);
    ASSERT_TRUE(driver.SetConstant(0.6f, 0.7f));
    Dia::ParallelExecutor::SerialExecutor ex;
    for (uint32_t w = 0; w < 6; ++w)
    {
        sim.Step(params, driver.ForWeek(w), ex);
        const WaterTotals& t = sim.LastTotals();
        const WaterByStore s = WaterByStore::FromTotals(t);
        const double scale = std::max(1.0, std::fabs(t.storage));
        EXPECT_NEAR(t.storage, s.StoreSum(), 1e-6 * scale) << "week " << w;
        EXPECT_GT(s.in, 0.0) << "week " << w;
        EXPECT_EQ(t.in, s.in);
        EXPECT_EQ(t.seaOut, s.seaOut);
        EXPECT_EQ(t.etOut, s.etOut);
        EXPECT_EQ(t.drawOut, s.drawOut);
        EXPECT_EQ(t.basinEvapOut, s.basinEvapOut);
        EXPECT_EQ(t.error, s.error);
        EXPECT_EQ(sim.LargestTreeNodes(), s.largestTreeNodes);
        EXPECT_TRUE(s.largestTreeNodesKnown);
    }
}

// AC 17: worst-case text of each event payload (compact JSON, %.9g floats, 10-digit unsigned ints, widest float text).
// Task 26 (HydrologyHistoryEvents) must serialise with this same format.
const float kWorstFloat = -std::numeric_limits<float>::max();   // "-3.40282347e+38", the widest %.9g text
const uint32_t kMaxU = std::numeric_limits<uint32_t>::max();


template <class... A>
std::string Format(const char* fmt, A... a)
{
    char buf[2048];
    std::snprintf(buf, sizeof(buf), fmt, a...);
    return buf;
}

TEST(HydrologyWaterByStore, EventPayloadsStayUnderOneKilobyte)
{
    const std::string payloads[] = {
        Format("{\"id\":%u,\"size\":%u,\"anchor\":%u,\"peakRatio\":%.9g}", kMaxU, kMaxU, kMaxU, kWorstFloat),
        Format("{\"id\":%u,\"weeks\":%u,\"peakSize\":%u}", kMaxU, kMaxU, kMaxU),
        Format("{\"id\":%u,\"size\":%u,\"anchor\":%u,\"region\":%u}", kMaxU, kMaxU, kMaxU, kMaxU),
        Format("{\"basin\":%u,\"level\":%.9g,\"kind\":\"high\",\"previous\":%.9g}", kMaxU, kWorstFloat, kWorstFloat),
        Format("{\"riverFraction\":%.9g,\"week\":%u}", kWorstFloat, kMaxU),
    };
    for (const std::string& p : payloads)
    {
        EXPECT_GT(p.size(), 10u);
        EXPECT_LT(p.size(), 1024u) << p;
    }
}
}
