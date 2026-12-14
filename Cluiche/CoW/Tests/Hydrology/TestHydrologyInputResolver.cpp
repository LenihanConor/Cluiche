#include <World/Hydrology/HydrologyInputResolver.h>
#include <gtest/gtest.h>
#include <cmath>
#include <limits>
#include <vector>

using namespace CoW::Hydrology;
using Draoi::HexWorld::Hydrology::FixedWaterInput;
using Draoi::HexWorld::Hydrology::WaterInput;

namespace {

constexpr uint32_t kN = 6;

class FakeView : public IWeatherWorkingView
{
public:
    FakeView() : water(kN, -999.f), temp(kN, -999.f), snow(kN, -999.f), glacier(kN, -999.f) {}
    bool GetWorkingOutput(WeatherWorkingPointers& out) const override
    {
        if (!available) return false;
        out.waterToGround = nullWater ? nullptr : water.data();
        out.temperature   = nullTemp ? nullptr : temp.data();
        out.snowPack      = nullSnow ? nullptr : snow.data();
        out.glacierInput  = nullGlacier ? nullptr : glacier.data();
        out.cellCount     = cells;
        return true;
    }
    bool FillGroundWaterInfluence(Dia::Core::Containers::DynamicArray<float>& out) const override
    {
        if (influence.empty()) return false;
        out.RemoveAll();
        out.Reserve(static_cast<unsigned>(influence.size()));
        for (float f : influence) out.Add(f);
        return true;
    }
    std::vector<float> water, temp, snow, glacier, influence;
    bool available = true, nullWater = false, nullTemp = false, nullSnow = false, nullGlacier = false;
    uint32_t cells = kN;
};

FixedWaterInput MakeConstant(float w, float t)
{
    FixedWaterInput d(kN);
    EXPECT_TRUE(d.SetConstant(w, t));
    return d;
}

} // namespace

TEST(HydrologyInputResolver, ViewPointersAndWeekPassThrough)   // AC28
{
    FakeView v;
    ResolvedWaterInput r;
    ASSERT_EQ(HydrologyInputResolver::Resolve(17, kN, &v, nullptr, r), ResolveResult::Ok);
    EXPECT_EQ(r.input.waterToGround, v.water.data());
    EXPECT_EQ(r.input.temperature, v.temp.data());
    EXPECT_EQ(r.input.snowPack, v.snow.data());
    EXPECT_EQ(r.input.glacierInput, v.glacier.data());
    EXPECT_EQ(r.input.week, 17);
    EXPECT_FALSE(r.usedViewOverDriver);
}

TEST(HydrologyInputResolver, NullGlacierInputStaysNull)
{
    FakeView v;
    v.nullGlacier = true;
    ResolvedWaterInput r;
    ASSERT_EQ(HydrologyInputResolver::Resolve(0, kN, &v, nullptr, r), ResolveResult::Ok);
    EXPECT_EQ(r.input.glacierInput, nullptr);
}

TEST(HydrologyInputResolver, ConstantDriverSameEveryWeek)   // AC29
{
    FixedWaterInput d = MakeConstant(0.25f, 0.5f);
    for (uint32_t week : {0u, 7u, 51u})
    {
        ResolvedWaterInput r;
        ASSERT_EQ(HydrologyInputResolver::Resolve(week, kN, nullptr, &d, r), ResolveResult::Ok);
        EXPECT_EQ(r.input.week, week);
        for (uint32_t i = 0; i < kN; ++i)
        {
            EXPECT_FLOAT_EQ(r.input.waterToGround[i], 0.25f);
            EXPECT_FLOAT_EQ(r.input.temperature[i], 0.5f);
            EXPECT_FLOAT_EQ(r.input.snowPack[i], 0.0f);
            EXPECT_FLOAT_EQ(r.input.glacierInput[i], 0.0f);
        }
        EXPECT_EQ(r.input.groundWaterInfluence, nullptr);
        EXPECT_FALSE(r.usedViewOverDriver);
    }
}

TEST(HydrologyInputResolver, ScriptLoopsByWeek)   // AC30
{
    FixedWaterInput d(kN);
    Dia::Core::Containers::DynamicArray<float> w, t;
    w.Reserve(3); t.Reserve(3);
    for (float f : {0.1f, 0.2f, 0.3f}) { w.Add(f); t.Add(f * 2.f); }
    ASSERT_TRUE(d.SetScript(w, t));
    for (uint32_t week = 0; week < 8; ++week)
    {
        ResolvedWaterInput r;
        ASSERT_EQ(HydrologyInputResolver::Resolve(week, kN, nullptr, &d, r), ResolveResult::Ok);
        EXPECT_FLOAT_EQ(r.input.waterToGround[0], w[week % 3]);
        EXPECT_FLOAT_EQ(r.input.temperature[kN - 1], t[week % 3]);
    }
}

TEST(HydrologyInputResolver, NeitherViewNorDriverIsNoInput)   // AC31
{
    ResolvedWaterInput r;
    EXPECT_EQ(HydrologyInputResolver::Resolve(3, kN, nullptr, nullptr, r), ResolveResult::NoInput);
    EXPECT_EQ(r.input.waterToGround, nullptr);
}

TEST(HydrologyInputResolver, ViewWinsOverDriverAndFlagsIt)   // AC32
{
    FakeView v;
    FixedWaterInput d = MakeConstant(0.25f, 0.5f);
    ResolvedWaterInput r;
    ASSERT_EQ(HydrologyInputResolver::Resolve(4, kN, &v, &d, r), ResolveResult::Ok);
    EXPECT_EQ(r.input.waterToGround, v.water.data());
    EXPECT_TRUE(r.usedViewOverDriver);
}

TEST(HydrologyInputResolver, InvalidViewCases)   // AC33
{
    ResolvedWaterInput r;
    { FakeView v; v.available = false;  EXPECT_EQ(HydrologyInputResolver::Resolve(0, kN, &v, nullptr, r), ResolveResult::InvalidView); }
    { FakeView v; v.nullWater = true;   EXPECT_EQ(HydrologyInputResolver::Resolve(0, kN, &v, nullptr, r), ResolveResult::InvalidView); }
    { FakeView v; v.nullTemp = true;    EXPECT_EQ(HydrologyInputResolver::Resolve(0, kN, &v, nullptr, r), ResolveResult::InvalidView); }
    { FakeView v; v.nullSnow = true;    EXPECT_EQ(HydrologyInputResolver::Resolve(0, kN, &v, nullptr, r), ResolveResult::InvalidView); }
    { FakeView v; v.cells = kN + 1;     EXPECT_EQ(HydrologyInputResolver::Resolve(0, kN, &v, nullptr, r), ResolveResult::InvalidView); }
    // An invalid view does not fall back to a configured driver.
    FixedWaterInput d = MakeConstant(0.1f, 0.1f);
    FakeView bad; bad.available = false;
    EXPECT_EQ(HydrologyInputResolver::Resolve(0, kN, &bad, &d, r), ResolveResult::InvalidView);
}

TEST(HydrologyInputResolver, SignedInfluenceHandedThroughUnchanged)   // AC39
{
    FakeView v;
    v.influence = {0.5f, -0.25f, 0.0f, -1.5f, 2.0f, -0.125f};
    ResolvedWaterInput r;
    ASSERT_EQ(HydrologyInputResolver::Resolve(9, kN, &v, nullptr, r), ResolveResult::Ok);
    ASSERT_NE(r.input.groundWaterInfluence, nullptr);
    ASSERT_EQ(r.influenceStorage.Size(), kN);
    for (uint32_t i = 0; i < kN; ++i)
        EXPECT_EQ(r.input.groundWaterInfluence[i], v.influence[i]);
    EXPECT_LT(r.input.groundWaterInfluence[1], 0.0f);
    EXPECT_GT(r.input.groundWaterInfluence[0], 0.0f);
}

TEST(HydrologyInputResolver, NoActiveInfluenceLeavesPointerNull)   // AC40
{
    FakeView v;   // influence empty = none active
    ResolvedWaterInput r;
    ASSERT_EQ(HydrologyInputResolver::Resolve(1, kN, &v, nullptr, r), ResolveResult::Ok);
    EXPECT_EQ(r.input.groundWaterInfluence, nullptr);
}
