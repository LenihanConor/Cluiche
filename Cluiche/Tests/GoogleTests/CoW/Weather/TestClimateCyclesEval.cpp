// A4 Climate Cycles, Evaluate and the runtime mutators (climate-cycles.md AC 13-17 at Evaluate level).
#include <gtest/gtest.h>

#include <DraoiHexWorldWeather/ClimateCycleFile.h>
#include <DraoiHexWorldWeather/ClimateCycles.h>
#include <DraoiHexWorldWeather/Testing/ClimateTestCycles.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>

#include <cstdio>
#include <cstring>

namespace
{
    using namespace Draoi::HexWorld::Weather;
    namespace WT = Draoi::HexWorld::Weather::Testing;
    using Dia::Core::Containers::DynamicArray;
    using Dia::Core::StringCRC;

    WeatherTerrain Terrain()
    {
        WT::HexTerrainOptions o;
        o.latitudeRamp = true;
        return WT::MakeHexTerrain(4, 3, o);
    }

    ClimateCycles Make(const ClimateCycleSet& s)
    {
        ClimateCycles c;
        EXPECT_TRUE(c.Initialise(s, Terrain(), ClimateStartSpec(), 1));
        return c;
    }

    ClimateOffsets Eval(const ClimateCycles& c, uint64_t day)
    {
        ClimateOffsets o;
        o.Resize(c.GetCellCount());
        c.Evaluate(day, o);
        return o;
    }

    bool Same(const DynamicArray<float>& a, const DynamicArray<float>& b)
    {
        return a.Size() == b.Size() && (a.Size() == 0 || std::memcmp(&a[0u], &b[0u], a.Size() * sizeof(float)) == 0);
    }

    bool SameOffsets(const ClimateOffsets& a, const ClimateOffsets& b)
    {
        return a.active == b.active && Same(a.tempOffset, b.tempOffset) && Same(a.evapMultiplier, b.evapMultiplier) &&
               Same(a.windShift, b.windShift);
    }
}

TEST(ClimateCyclesEval, Ac13TwoCyclesSumPerFieldInFileOrder)
{
    ClimateCycleSet s;
    s.cycles.Add(WT::MakeSineCycle("a", 4, 0.1f, 0.2f, 0.05f));
    s.cycles.Add(WT::MakeSineCycle("b", 8, 0.05f, -0.1f, 0.02f));
    const ClimateCycles c = Make(s);

    // Day 0: both waves 1.
    ClimateOffsets o = Eval(c, 0);
    EXPECT_TRUE(o.active);
    EXPECT_NEAR(o.tempOffset[0], 0.15f, 1e-6);
    EXPECT_NEAR(o.evapMultiplier[0], 1.1f, 1e-6);
    EXPECT_NEAR(o.windShift[0], 0.07f, 1e-6);

    // Day 2: a wave -1, b wave cos(pi/2) ~ 0.
    o = Eval(c, 2);
    EXPECT_NEAR(o.tempOffset[0], -0.1f, 1e-6);
    EXPECT_NEAR(o.evapMultiplier[0], 0.8f, 1e-6);
    EXPECT_NEAR(o.windShift[0], -0.05f, 1e-6);
}

TEST(ClimateCyclesEval, Ac14SixteenMaximumAmplitudeCyclesStayInsideTheClamps)
{
    for (int sign = 0; sign < 2; ++sign)
    {
        ClimateCycleSet s;
        for (uint32_t i = 0; i < kMaxClimateCycles; ++i)
        {
            char name[8];
            std::snprintf(name, sizeof(name), "c%u", i);
            s.cycles.Add(WT::MakeSineCycle(name, 4, 0.3f, 1.0f, 0.25f));
        }
        const ClimateCycles c = Make(s);
        // Day 0 all waves +1 (hot, wet, shifted); day 2 all waves -1.
        const ClimateOffsets o = Eval(c, sign == 0 ? 0 : 2);
        for (uint32_t i = 0; i < o.tempOffset.Size(); ++i)
        {
            EXPECT_GE(o.tempOffset[i], -0.3f);   EXPECT_LE(o.tempOffset[i], 0.3f);
            EXPECT_GE(o.evapMultiplier[i], 0.25f); EXPECT_LE(o.evapMultiplier[i], 2.0f);
            EXPECT_GE(o.windShift[i], -0.25f);   EXPECT_LE(o.windShift[i], 0.25f);
        }
        // The clamps are actually reached (not merely unreached by tiny sums).
        EXPECT_FLOAT_EQ(o.tempOffset[0], sign == 0 ? 0.3f : -0.3f);
        EXPECT_FLOAT_EQ(o.evapMultiplier[0], sign == 0 ? 2.0f : 0.25f);
        EXPECT_FLOAT_EQ(o.windShift[0], sign == 0 ? 0.25f : -0.25f);
    }
}

TEST(ClimateCyclesEval, Ac15DisabledCycleIsBitIdenticalToTheCycleBeingAbsent)
{
    ClimateCycleSet withDisabled;
    withDisabled.cycles.Add(WT::MakeSineCycle("a", 40, 0.07f, 0.3f, 0.04f));
    ClimateCycleDef b = WT::MakeLatitudeCycle("b", 17, 0.2f, 0.3f, 0.9f);
    b.amplitude.evaporation = 0.13f;
    b.enabled = false;
    withDisabled.cycles.Add(b);
    withDisabled.cycles.Add(WT::MakeSineCycle("c", 23, 0.05f, 0.11f, 0.03f));

    ClimateCycleSet absent;
    absent.cycles.Add(withDisabled.cycles[0u]);
    absent.cycles.Add(withDisabled.cycles[2u]);

    const ClimateCycles cd = Make(withDisabled);
    const ClimateCycles ca = Make(absent);
    for (uint64_t day = 0; day < 60; day += 7)
    {
        EXPECT_TRUE(SameOffsets(Eval(cd, day), Eval(ca, day))) << "day " << day;
    }
}

TEST(ClimateCyclesEval, Ac15CycleDisabledAtRuntimeIsAlsoBitIdenticalToAbsent)
{
    ClimateCycleSet two;
    two.cycles.Add(WT::MakeSineCycle("a", 40, 0.07f, 0.3f, 0.04f));
    two.cycles.Add(WT::MakeLatitudeCycle("b", 17, 0.2f, 0.3f, 0.9f));
    ClimateCycleSet one;
    one.cycles.Add(two.cycles[0u]);

    ClimateCycles c2 = Make(two);
    const ClimateCycles c1 = Make(one);
    EXPECT_TRUE(c2.SetEnabled(StringCRC("b"), false));
    for (uint64_t day = 0; day < 60; day += 5)
    {
        EXPECT_TRUE(SameOffsets(Eval(c2, day), Eval(c1, day))) << "day " << day;
    }
}

TEST(ClimateCyclesEval, Ac16PinMakesEveryDayGiveTheOutputOfTheDayEqualToThePin)
{
    ClimateCycleSet s;
    s.cycles.Add(WT::MakeSineCycle("a", 40, 0.2f, 0.3f, 0.1f));
    s.cycles.Add(WT::MakeSineCycle("b", 17, 0.05f, 0.1f, 0.05f));
    ClimateCycles c = Make(s);

    const ClimateOffsets atPinDay = Eval(c, 10);   // unpinned output at the day equal to the pin
    ASSERT_TRUE(c.Pin(StringCRC("a"), 10));
    ASSERT_TRUE(c.Pin(StringCRC("b"), 10));
    for (uint64_t day : { 0ull, 1ull, 10ull, 333ull, 100000ull })
    {
        EXPECT_TRUE(SameOffsets(Eval(c, day), atPinDay)) << "day " << day;
    }
}

TEST(ClimateCyclesEval, Ac16UnpinRestoresDayDrivenOutput)
{
    ClimateCycleSet s;
    s.cycles.Add(WT::MakeSineCycle("a", 40, 0.2f, 0.3f, 0.1f));
    ClimateCycles c = Make(s);
    const ClimateOffsets day0 = Eval(c, 0);
    const ClimateOffsets day20 = Eval(c, 20);
    ASSERT_FALSE(SameOffsets(day0, day20));

    ASSERT_TRUE(c.Pin(StringCRC("a"), 5));
    ASSERT_TRUE(c.Unpin(StringCRC("a")));
    EXPECT_TRUE(SameOffsets(Eval(c, 0), day0));
    EXPECT_TRUE(SameOffsets(Eval(c, 20), day20));
}

TEST(ClimateCyclesEval, Ac17NoEnabledCycleLeavesActiveFalseAndTheArraysUntouched)
{
    ClimateCycleSet s;
    s.cycles.Add(WT::MakeSineCycle("a", 40, 0.2f, 0.3f, 0.1f));
    ClimateCycles c = Make(s);
    c.DisableAll();

    ClimateOffsets o;
    o.Resize(c.GetCellCount());
    for (uint32_t i = 0; i < o.tempOffset.Size(); ++i) { o.tempOffset[i] = 7.0f; o.evapMultiplier[i] = 8.0f; o.windShift[i] = 9.0f; }
    o.active = true;   // must be reset to false
    c.Evaluate(3, o);
    EXPECT_FALSE(o.active);
    for (uint32_t i = 0; i < o.tempOffset.Size(); ++i)
    {
        EXPECT_EQ(o.tempOffset[i], 7.0f);
        EXPECT_EQ(o.evapMultiplier[i], 8.0f);
        EXPECT_EQ(o.windShift[i], 9.0f);
    }
}

TEST(ClimateCyclesEval, Ac17EmptyCycleSetIsInactiveToo)
{
    ClimateCycles c = Make(ClimateCycleSet());
    ClimateOffsets o;
    o.Resize(c.GetCellCount());
    o.tempOffset[0] = 7.0f;
    o.active = true;
    c.Evaluate(0, o);
    EXPECT_FALSE(o.active);
    EXPECT_EQ(o.tempOffset[0], 7.0f);
}

TEST(ClimateCyclesEval, MutatorsOnKnownIdsWork)
{
    ClimateCycleSet s;
    s.cycles.Add(WT::MakeSineCycle("a", 40, 0.2f));
    s.cycles.Add(WT::MakeSineCycle("b", 40, 0.1f));
    ClimateCycles c = Make(s);

    EXPECT_TRUE(c.SetEnabled(StringCRC("a"), false));
    EXPECT_FALSE(c.GetPhaseState(0).enabled);
    EXPECT_TRUE(c.GetPhaseState(1).enabled);
    EXPECT_TRUE(c.Pin(StringCRC("b"), 12));
    EXPECT_TRUE(c.GetPhaseState(1).pinned);
    EXPECT_EQ(c.GetPhaseState(1).pinnedPhaseDays, 12u);
    EXPECT_TRUE(c.Unpin(StringCRC("b")));
    EXPECT_FALSE(c.GetPhaseState(1).pinned);
    c.DisableAll();
    EXPECT_FALSE(c.GetPhaseState(0).enabled);
    EXPECT_FALSE(c.GetPhaseState(1).enabled);
    EXPECT_EQ(c.GetWarningCount(), 0u);
}

TEST(ClimateCyclesEval, MutatorsOnUnknownIdAreNoOpsReturnFalseAndBumpTheWarningCounter)
{
    ClimateCycleSet s;
    s.cycles.Add(WT::MakeSineCycle("a", 40, 0.2f));
    ClimateCycles c = Make(s);
    const ClimateOffsets before = Eval(c, 4);

    EXPECT_FALSE(c.SetEnabled(StringCRC("nope"), false));
    EXPECT_FALSE(c.Pin(StringCRC("nope"), 3));
    EXPECT_FALSE(c.Unpin(StringCRC("nope")));
    EXPECT_EQ(c.GetWarningCount(), 3u);
    EXPECT_TRUE(c.GetPhaseState(0).enabled);
    EXPECT_FALSE(c.GetPhaseState(0).pinned);
    EXPECT_TRUE(SameOffsets(Eval(c, 4), before));
}

TEST(ClimateCyclesEval, WaveAtAndPhaseAtMatchTheFreeFunctionsOnTheRuntimeState)
{
    ClimateCycleSet s;
    ClimateCycleDef d = WT::MakeSineCycle("a", 40, 0.2f);
    d.phaseDays = 7;
    s.cycles.Add(d);
    ClimateCycles c = Make(s);
    for (uint64_t day : { 0ull, 5ull, 39ull, 41ull })
    {
        EXPECT_EQ(c.PhaseAt(0, day), PhaseAt(d, day));
        EXPECT_EQ(c.WaveAt(0, day), WaveAt(d, day));
    }
    ASSERT_TRUE(c.Pin(StringCRC("a"), 3));
    d.hasPinned = true;
    d.pinnedPhaseDays = 3;
    EXPECT_EQ(c.WaveAt(0, 500), WaveAt(d, 500));
}

// ---- Coldness (AC 30): (Tmax - T) / (Tmax - Tmin) over the enabled cycles' temperature terms ----

TEST(ClimateCyclesColdness, Ac30DefaultWarmStartIsZeroAtDayZeroForEveryCell)
{
    // oscillation_4y is at wave +1 with positive amplitude: it contributes its maximum (Tmax term == T term).
    // ice_age_40y is at wave 0 with negative amplitude -0.12: its maximum contribution is amp * w * 0 = 0 == T term.
    // So T == Tmax in every cell and coldness is 0.
    const ClimateCycles c = Make(DefaultCycles());
    ASSERT_GT(c.GetCellCount(), 0u);
    for (uint32_t cell = 0; cell < c.GetCellCount(); ++cell) { EXPECT_NEAR(c.Coldness(cell, 0), 0.0f, 1e-6) << "cell " << cell; }
}

TEST(ClimateCyclesColdness, Ac30EveryCyclePinnedAtItsColdestWaveIsOne)
{
    // oscillation_4y pinned at u = 0.5 (wave -1, positive amp = minimum); ice_age_40y pinned at its peak u = 0.6
    // (wave 1, negative amp = minimum, up to float rounding of the 0.6 keyframe).
    ClimateCycles c = Make(DefaultCycles());
    ASSERT_TRUE(c.Pin(StringCRC("oscillation_4y"), 728));
    ASSERT_TRUE(c.Pin(StringCRC("ice_age_40y"), 8736));
    for (uint32_t cell = 0; cell < c.GetCellCount(); ++cell) { EXPECT_NEAR(c.Coldness(cell, 0), 1.0f, 1e-5) << "cell " << cell; }
}

TEST(ClimateCyclesColdness, Ac30AlwaysInUnitRangeOverDaysAndCells)
{
    ClimateCycleSet s = DefaultCycles();
    s.cycles.Add(WT::MakeLatitudeCycle("lat", 97, 0.08f, 0.3f, 1.0f));
    s.cycles.Add(WT::MakeSineCycle("neg", 31, -0.05f));
    const ClimateCycles c = Make(s);
    for (uint64_t day = 0; day < 30000; day += 173)
    {
        for (uint32_t cell = 0; cell < c.GetCellCount(); ++cell)
        {
            const float v = c.Coldness(cell, day);
            EXPECT_GE(v, 0.0f) << "day " << day << " cell " << cell;
            EXPECT_LE(v, 1.0f) << "day " << day << " cell " << cell;
        }
    }
}

TEST(ClimateCyclesColdness, Ac30SingleZeroAmplitudeCycleIsZero)
{
    ClimateCycleSet s;
    s.cycles.Add(WT::MakeSineCycle("flat", 100, 0.0f));   // Tmax == Tmin == 0
    const ClimateCycles c = Make(s);
    for (uint64_t day = 0; day < 100; day += 7) { EXPECT_EQ(c.Coldness(0, day), 0.0f); }
}

TEST(ClimateCyclesColdness, Ac30AllCyclesDisabledIsZero)
{
    ClimateCycles c = Make(DefaultCycles());
    c.DisableAll();
    for (uint32_t cell = 0; cell < c.GetCellCount(); ++cell) { EXPECT_EQ(c.Coldness(cell, 12345), 0.0f); }
}

TEST(ClimateCyclesColdness, Ac30DisabledCycleIsLeftOutOfTheRange)
{
    // Only the SINE "a" (amp 0.2, weight 1) is enabled: Tmax = 0.2, Tmin = -0.2. Day 25 of 100 is wave 0: coldness 0.5.
    ClimateCycleSet s;
    s.cycles.Add(WT::MakeSineCycle("a", 100, 0.2f));
    s.cycles.Add(WT::MakeSineCycle("b", 100, 5.0f));
    ClimateCycles c = Make(s);
    ASSERT_TRUE(c.SetEnabled(StringCRC("b"), false));
    EXPECT_NEAR(c.Coldness(0, 25), 0.5f, 1e-6);
}

TEST(ClimateCyclesColdness, Ac30NegativeKeyframeAndPositiveSineTogether)
{
    // sine amp +0.1 (contributes -0.1..+0.1); keyframe values 0.2..1.0 with amp -0.2 (contributes -0.2..-0.04).
    // Tmin = -0.3, Tmax = 0.06. Sine pinned at u = 0 (+0.1), keyframe pinned at u = 0.5 (value 1 -> -0.2): T = -0.1.
    // coldness = (0.06 + 0.1) / 0.36.
    ClimateCycleSet s;
    s.cycles.Add(WT::MakeSineCycle("s", 100, 0.1f));
    ClimateCycleDef k = WT::MakeSineCycle("k", 100, -0.2f);
    k.shape = CycleShape::Keyframe;
    const CycleKeyframe pts[] = { { 0.0f, 0.2f }, { 0.5f, 1.0f }, { 1.0f, 0.2f } };
    for (const CycleKeyframe& p : pts) { k.keyframes.Add(p); }
    s.cycles.Add(k);
    ClimateCycles c = Make(s);
    ASSERT_TRUE(c.Pin(StringCRC("s"), 0));
    ASSERT_TRUE(c.Pin(StringCRC("k"), 50));
    EXPECT_NEAR(c.Coldness(0, 0), 0.16f / 0.36f, 1e-5);

    // Keyframe at u = 0 (value 0.2 -> -0.04) with the sine at +0.1: T = 0.06 = Tmax, coldness 0.
    ASSERT_TRUE(c.Pin(StringCRC("k"), 0));
    EXPECT_NEAR(c.Coldness(0, 0), 0.0f, 1e-6);
}

TEST(ClimateCyclesColdness, Ac30IsDeterministicAndOutOfRangeCellIsZero)
{
    const ClimateCycles c = Make(DefaultCycles());
    for (uint32_t cell = 0; cell < c.GetCellCount(); ++cell)
    {
        EXPECT_EQ(c.Coldness(cell, 4321), c.Coldness(cell, 4321));
    }
    EXPECT_EQ(c.Coldness(c.GetCellCount(), 4321), 0.0f);
    EXPECT_EQ(c.Coldness(0xFFFFFFFFu, 0), 0.0f);
}
