// The shared world-sim test-input shape, Hydrology side: OwnedWaterInput owns defaulted arrays and hands out WaterInput.
#include <gtest/gtest.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestInputs.h>

using namespace Draoi::HexWorld::Hydrology;
using Draoi::HexWorld::Hydrology::Testing::OwnedWaterInput;

TEST(HydrologyTestInputs, DefaultsAreZeroWaterAndTemperatureWithEverythingElseNull)
{
    OwnedWaterInput o(4);
    const WaterInput in = o.ForWeek(3);
    ASSERT_NE(in.waterToGround, nullptr);
    ASSERT_NE(in.temperature, nullptr);
    EXPECT_EQ(in.waterToGround[3], 0.0f);
    EXPECT_EQ(in.temperature[3], 0.0f);
    EXPECT_EQ(in.snowPack, nullptr);
    EXPECT_EQ(in.glacierInput, nullptr);
    EXPECT_EQ(in.extraWater, nullptr);
    EXPECT_EQ(in.groundWaterInfluence, nullptr);
    EXPECT_EQ(in.sinks.etMultiplier, nullptr);
    EXPECT_EQ(in.sinks.draw, nullptr);
    EXPECT_EQ(in.week, 3);
}

TEST(HydrologyTestInputs, SettersFillEveryCellAndChain)
{
    OwnedWaterInput o(5);
    o.Water(0.4f).Temperature(0.7f).SnowPack(0.2f).Glacier(0.1f).Extra(-0.3f).GroundInfluence(0.05f).EtMultiplier(1.5f).Draw(0.02f);
    const WaterInput in = o.ForWeek(0);
    for (uint32_t i = 0; i < 5; ++i)
    {
        EXPECT_EQ(in.waterToGround[i], 0.4f);
        EXPECT_EQ(in.temperature[i], 0.7f);
        EXPECT_EQ(in.snowPack[i], 0.2f);
        EXPECT_EQ(in.glacierInput[i], 0.1f);
        EXPECT_EQ(in.ExtraWaterAt(i), -0.3f);
        EXPECT_EQ(in.GroundWaterInfluenceAt(i), 0.05f);
        EXPECT_EQ(in.EtMultiplierAt(i), 1.5f);
        EXPECT_EQ(in.DrawAt(i), 0.02f);
    }
}

TEST(HydrologyTestInputs, PerCellEditsAreSeenThroughForWeek)
{
    OwnedWaterInput o(3);
    o.Water(0.1f);
    o.WaterCells()[2] = 0.9f;
    const WaterInput in = o.ForWeek(0);
    EXPECT_EQ(in.waterToGround[1], 0.1f);
    EXPECT_EQ(in.waterToGround[2], 0.9f);
}

TEST(HydrologyTestInputs, WeekWrapsIntoTheYear)
{
    OwnedWaterInput o(1);
    EXPECT_EQ(o.ForWeek(52).week, 0);
    EXPECT_EQ(o.ForWeek(53).week, 1);
}
