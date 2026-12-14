// Hydrology water input: source and boundary condition tests.
#include <gtest/gtest.h>
#include <cmath>
#include <limits>
#include <DraoiHexWorldHydrology/WaterInput.h>

using namespace Draoi::HexWorld::Hydrology;
using Dia::Core::Containers::DynamicArray;

namespace
{
DynamicArray<float> Arr(std::initializer_list<float> v)
{
    DynamicArray<float> a;
    if (v.size() > 0) a.Reserve(static_cast<unsigned int>(v.size()));
    for (float f : v) a.Add(f);
    return a;
}
constexpr uint32_t kN = 5;
}

TEST(HydrologyWaterInput, NullArraysReadNeutral)
{
    WaterInput in;
    EXPECT_EQ(in.ExtraWaterAt(3), 0.0f);
    EXPECT_EQ(in.GroundWaterInfluenceAt(3), 0.0f);
    EXPECT_EQ(in.EtMultiplierAt(3), 1.0f);
    EXPECT_EQ(in.DrawAt(3), 0.0f);
    EXPECT_EQ(in.week, 0);
}

TEST(HydrologyWaterInput, AccessorsReadNonNullArrays)
{
    const float extra[3] = { 1.0f, -2.0f, 3.0f };
    const float gw[3]    = { 0.5f, -0.25f, 0.0f };
    const float et[3]    = { 1.5f, 0.5f, 2.0f };
    const float dr[3]    = { 0.1f, 0.2f, 0.3f };
    WaterInput in;
    in.extraWater = extra; in.groundWaterInfluence = gw; in.sinks.etMultiplier = et; in.sinks.draw = dr;
    EXPECT_EQ(in.ExtraWaterAt(1), -2.0f);
    EXPECT_EQ(in.GroundWaterInfluenceAt(1), -0.25f);
    EXPECT_EQ(in.EtMultiplierAt(2), 2.0f);
    EXPECT_EQ(in.DrawAt(0), 0.1f);
    EXPECT_EQ(in.sinks.EtMultiplierAt(1), 0.5f);
}

TEST(HydrologyWaterInput, TotalsZeroInitialised)
{
    WaterTotals t;
    EXPECT_EQ(t.in, 0.0); EXPECT_EQ(t.seaOut, 0.0); EXPECT_EQ(t.etOut, 0.0); EXPECT_EQ(t.drawOut, 0.0);
    EXPECT_EQ(t.drawUnmet, 0.0); EXPECT_EQ(t.basinEvapOut, 0.0); EXPECT_EQ(t.fixedLakeMakeup, 0.0);
    EXPECT_EQ(t.storage, 0.0); EXPECT_EQ(t.error, 0.0);
    EXPECT_EQ(t.soilStore, 0.0); EXPECT_EQ(t.groundStore, 0.0); EXPECT_EQ(t.surfaceStore, 0.0);
    EXPECT_EQ(t.riverStore, 0.0); EXPECT_EQ(t.basinStore, 0.0); EXPECT_EQ(t.iceStore, 0.0); EXPECT_EQ(t.glacierStore, 0.0);
    EXPECT_EQ(t.floodedCells, 0u); EXPECT_EQ(t.deepCells, 0u); EXPECT_EQ(t.glacierCells, 0u); EXPECT_EQ(t.largestTreeNodes, 0u);
}

TEST(HydrologyWaterInput, SetConstantGivesEveryCellSamePair)
{
    FixedWaterInput f(kN);
    ASSERT_TRUE(f.SetConstant(0.25f, 0.75f));
    for (uint32_t week : { 0u, 1u, 51u, 52u, 200u })
    {
        WaterInput in = f.ForWeek(week);
        ASSERT_NE(in.waterToGround, nullptr);
        ASSERT_NE(in.temperature, nullptr);
        for (uint32_t i = 0; i < kN; ++i)
        {
            EXPECT_EQ(in.waterToGround[i], 0.25f);
            EXPECT_EQ(in.temperature[i], 0.75f);
        }
    }
}

TEST(HydrologyWaterInput, WeekIsModFiftyTwo)
{
    FixedWaterInput f(kN);
    ASSERT_TRUE(f.SetConstant(0.0f, 0.5f));
    EXPECT_EQ(f.ForWeek(0).week, 0);
    EXPECT_EQ(f.ForWeek(51).week, 51);
    EXPECT_EQ(f.ForWeek(52).week, 0);
    EXPECT_EQ(f.ForWeek(55).week, 3);
}

TEST(HydrologyWaterInput, OptionalArraysNullSnowGlacierZero)
{
    FixedWaterInput f(kN);
    ASSERT_TRUE(f.SetConstant(1.0f, 0.5f));
    WaterInput in = f.ForWeek(0);
    EXPECT_EQ(in.extraWater, nullptr);
    EXPECT_EQ(in.groundWaterInfluence, nullptr);
    EXPECT_EQ(in.sinks.etMultiplier, nullptr);
    EXPECT_EQ(in.sinks.draw, nullptr);
    ASSERT_NE(in.snowPack, nullptr);
    ASSERT_NE(in.glacierInput, nullptr);
    for (uint32_t i = 0; i < kN; ++i)
    {
        EXPECT_EQ(in.snowPack[i], 0.0f);
        EXPECT_EQ(in.glacierInput[i], 0.0f);
    }
}

TEST(HydrologyWaterInput, ScriptLoopsAndWeekLEqualsWeekZero)
{
    FixedWaterInput f(kN);
    ASSERT_TRUE(f.SetScript(Arr({ 1.0f, 2.0f, 3.0f }), Arr({ 0.1f, 0.2f, 0.3f })));
    const float w[] = { 1.0f, 2.0f, 3.0f, 1.0f, 2.0f, 3.0f, 1.0f };
    const float t[] = { 0.1f, 0.2f, 0.3f, 0.1f, 0.2f, 0.3f, 0.1f };
    for (uint32_t wk = 0; wk < 7; ++wk)
    {
        WaterInput in = f.ForWeek(wk);
        for (uint32_t i = 0; i < kN; ++i)
        {
            EXPECT_EQ(in.waterToGround[i], w[wk]) << "week " << wk;
            EXPECT_EQ(in.temperature[i], t[wk]) << "week " << wk;
        }
    }
}

TEST(HydrologyWaterInput, ScriptRejectsBadInputAndKeepsState)
{
    FixedWaterInput f(kN);
    ASSERT_TRUE(f.SetConstant(0.5f, 0.5f));
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    EXPECT_FALSE(f.SetScript(Arr({}), Arr({})));
    EXPECT_FALSE(f.SetScript(Arr({ 1.0f, 2.0f }), Arr({ 0.5f })));
    EXPECT_FALSE(f.SetScript(Arr({ 1.0f }), Arr({ 1.5f })));
    EXPECT_FALSE(f.SetScript(Arr({ 1.0f }), Arr({ -0.1f })));
    EXPECT_FALSE(f.SetScript(Arr({ -1.0f }), Arr({ 0.5f })));
    EXPECT_FALSE(f.SetScript(Arr({ nan }), Arr({ 0.5f })));
    EXPECT_FALSE(f.SetScript(Arr({ inf }), Arr({ 0.5f })));
    EXPECT_FALSE(f.SetScript(Arr({ 1.0f }), Arr({ nan })));
    WaterInput in = f.ForWeek(3);
    EXPECT_EQ(in.waterToGround[0], 0.5f);
    EXPECT_EQ(in.temperature[0], 0.5f);
}

TEST(HydrologyWaterInput, ConstantRejectsBadInputAndKeepsState)
{
    FixedWaterInput f(kN);
    ASSERT_TRUE(f.SetConstant(0.5f, 0.25f));
    const float nan = std::numeric_limits<float>::quiet_NaN();
    EXPECT_FALSE(f.SetConstant(-0.1f, 0.5f));
    EXPECT_FALSE(f.SetConstant(nan, 0.5f));
    EXPECT_FALSE(f.SetConstant(std::numeric_limits<float>::infinity(), 0.5f));
    EXPECT_FALSE(f.SetConstant(0.5f, 1.01f));
    EXPECT_FALSE(f.SetConstant(0.5f, -0.01f));
    EXPECT_FALSE(f.SetConstant(0.5f, nan));
    WaterInput in = f.ForWeek(0);
    EXPECT_EQ(in.waterToGround[kN - 1], 0.5f);
    EXPECT_EQ(in.temperature[kN - 1], 0.25f);
    EXPECT_TRUE(f.SetConstant(0.0f, 0.0f));
    EXPECT_TRUE(f.SetConstant(0.0f, 1.0f));
}
