// A4 Climate Cycles, Feature 8: the simulation latches climate offsets and the pipeline passes consume them
// (climate-cycles.md AC 17 second half, 22, 23, 24, 26, 39).
#include <gtest/gtest.h>

#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorldWeather/ClimateCycleFile.h>
#include <DraoiHexWorldWeather/ClimateCycles.h>
#include <DraoiHexWorldWeather/Testing/ClimateTestCycles.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestExecutors.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>
#include <DraoiHexWorldWeather/WeatherSimulation.h>
#include <DraoiHexWorldWeather/WindDirection.h>

#include <cmath>
#include <memory>
#include <string>
#include <vector>

namespace
{
    using namespace Draoi::HexWorld::Weather;
    namespace WT = Draoi::HexWorld::Weather::Testing;

    const float kPi = 3.14159265358979f;

    struct Rig
    {
        WeatherSimulation  sim;
        WeatherParameters  params = WT::MakeTestParams();
        HydrologyInputs    hydro;
        InfluenceSnapshot  influences;
        Dia::ParallelExecutor::SerialExecutor serial;

        void Init(const WeatherTerrain& t) { ASSERT_TRUE(sim.Initialise(t, params, WT::TestRegistry())); }

        // A full week through Step with the evaluation day = week * 7.
        void StepWeek(uint32_t week)
        {
            sim.Step(params, static_cast<Season>((week / 13) % 4), week % 52, WT::TestRegistry(), nullptr, hydro, influences,
                     serial, uint64_t(week) * 7u);
        }

        void CaptureOnly(uint32_t week = 0)
        {
            sim.Capture(params, Season::Spring, week, WT::TestRegistry(), nullptr, hydro, influences);
        }
    };

    ClimateCycles MakeCycles(const WeatherTerrain& t, const ClimateCycleSet& s)
    {
        ClimateCycles c;
        EXPECT_TRUE(c.Initialise(s, t, ClimateStartSpec(), 1));
        return c;
    }

    // One SINE cycle, period 4 days, so day 0 is wave +1.
    ClimateCycleSet OneCycle(float ampT, float ampE, float ampW)
    {
        ClimateCycleSet s;
        s.cycles.Add(WT::MakeSineCycle("c", 4, ampT, ampE, ampW));
        return s;
    }

    // Quiet world for the per-pass effect tests: no heat transport, no moisture transport, no orographic cooling, no rain.
    void QuietParams(WeatherParameters& p)
    {
        p.heatTransportRate = 0.0f;
        p.moistureTransportRate = 0.0f;
        p.orographicCoolingRate = 0.0f;
        p.rainThreshold = 1.0f;
        p.initialMoistureWater = 0.2f;
        p.initialMoistureLand = 0.2f;
    }

    float AngleDist(float a, float b)
    {
        float d = std::fabs(a - b);
        d = std::fmod(d, 2.0f * kPi);
        return d > kPi ? 2.0f * kPi - d : d;
    }
}

// AC 17 second half: with no cycles, an empty set or all cycles disabled, 104 weeks are bit-identical to no climate.
TEST(ClimateCyclesPipeline, Ac17NoCyclesEmptySetAndAllDisabledMatchNoClimateFor104Weeks)
{
    WT::HexTerrainOptions o;
    o.latitudeRamp = true;
    o.waterColumns = 2;
    const WeatherTerrain terrain = WT::MakeHexTerrain(12, 8, o);

    Rig none, empty, disabled, enabled;
    none.Init(terrain); empty.Init(terrain); disabled.Init(terrain); enabled.Init(terrain);

    const ClimateCycles emptyCycles = MakeCycles(terrain, ClimateCycleSet());
    ClimateCycleSet two;
    two.cycles.Add(WT::MakeSineCycle("a", 28, 0.1f, 0.5f, 0.1f));
    two.cycles.Add(WT::MakeSineCycle("b", 91, 0.05f, -0.3f, -0.05f));
    ClimateCycles disabledCycles = MakeCycles(terrain, two);
    disabledCycles.DisableAll();
    const ClimateCycles enabledCycles = MakeCycles(terrain, two);

    empty.sim.SetClimate(&emptyCycles);
    disabled.sim.SetClimate(&disabledCycles);
    enabled.sim.SetClimate(&enabledCycles);

    for (uint32_t week = 0; week < 104; ++week)
    {
        none.StepWeek(week); empty.StepWeek(week); disabled.StepWeek(week); enabled.StepWeek(week);
        ASSERT_TRUE(WT::SameFields(none.sim.Fields(), empty.sim.Fields())) << "empty set differs at week " << (week + 1);
        ASSERT_TRUE(WT::SameFields(none.sim.Fields(), disabled.sim.Fields())) << "disabled set differs at week " << (week + 1);
    }
    // Guard against a vacuous test: enabled cycles do change the output.
    EXPECT_FALSE(WT::SameFields(none.sim.Fields(), enabled.sim.Fields()));
}

// AC 26: Run reads only the latched arrays; poisoning the ClimateCycles after LatchClimate changes nothing.
TEST(ClimateCyclesPipeline, Ac26RunIgnoresTheClimateObjectAfterLatch)
{
    WT::HexTerrainOptions o;
    o.latitudeRamp = true;
    const WeatherTerrain terrain = WT::MakeHexTerrain(6, 5, o);

    Rig control, poisoned, plain;
    control.Init(terrain); poisoned.Init(terrain); plain.Init(terrain);
    const ClimateCycleSet set = OneCycle(0.1f, 0.5f, 0.1f);
    ClimateCycles controlCycles = MakeCycles(terrain, set);
    ClimateCycles poisonedCycles = MakeCycles(terrain, set);
    control.sim.SetClimate(&controlCycles);
    poisoned.sim.SetClimate(&poisonedCycles);

    control.CaptureOnly(); poisoned.CaptureOnly(); plain.CaptureOnly();
    control.sim.LatchClimate(0); poisoned.sim.LatchClimate(0); plain.sim.LatchClimate(0);
    poisonedCycles.DisableAll();
    poisonedCycles.Pin(Dia::Core::StringCRC("c"), 2);
    control.sim.Run(control.serial); poisoned.sim.Run(poisoned.serial); plain.sim.Run(plain.serial);

    EXPECT_TRUE(WT::SameFields(control.sim.GetWorkingFields(), poisoned.sim.GetWorkingFields()));
    EXPECT_FALSE(WT::SameFields(control.sim.GetWorkingFields(), plain.sim.GetWorkingFields()))
        << "the latch had no effect, so the comparison proves nothing";
}

// AC 39: the committed copy equals the latched temperature offset; a disabled week never inherits the last week's offset.
TEST(ClimateCyclesPipeline, Ac39CommittedOffsetMatchesLatchAndNeutralAfterDisable)
{
    const WeatherTerrain terrain = WT::MakeHexTerrain(4, 3);
    Rig rig;
    rig.Init(terrain);
    const uint32_t n = 12;

    ASSERT_EQ(rig.sim.GetCommittedClimateTemperatureOffset().Size(), n);
    for (uint32_t c = 0; c < n; ++c) EXPECT_EQ(rig.sim.GetCommittedClimateTemperatureOffset()[c], 0.0f);

    rig.StepWeek(0);   // no climate set
    for (uint32_t c = 0; c < n; ++c) EXPECT_EQ(rig.sim.GetCommittedClimateTemperatureOffset()[c], 0.0f);

    ClimateCycles cycles = MakeCycles(terrain, OneCycle(0.05f, 0.0f, 0.0f));
    rig.sim.SetClimate(&cycles);
    rig.StepWeek(0);   // eval day 0, wave +1
    ASSERT_TRUE(rig.sim.Captured().climate.active);
    for (uint32_t c = 0; c < n; ++c)
    {
        EXPECT_FLOAT_EQ(rig.sim.GetCommittedClimateTemperatureOffset()[c], 0.05f);
        EXPECT_EQ(rig.sim.GetCommittedClimateTemperatureOffset()[c], rig.sim.Captured().climate.tempOffset[c]);
    }

    cycles.DisableAll();
    rig.StepWeek(0);
    EXPECT_FALSE(rig.sim.Captured().climate.active);
    for (uint32_t c = 0; c < n; ++c)
    {
        EXPECT_EQ(rig.sim.Captured().climate.tempOffset[c], 0.0f);
        EXPECT_EQ(rig.sim.Captured().climate.evapMultiplier[c], 1.0f);
        EXPECT_EQ(rig.sim.Captured().climate.windShift[c], 0.0f);
        EXPECT_EQ(rig.sim.GetCommittedClimateTemperatureOffset()[c], 0.0f);
    }
}

// A climate with a different cell count is ignored.
TEST(ClimateCyclesPipeline, MismatchedCellCountIsIgnored)
{
    Rig rig, control;
    rig.Init(WT::MakeHexTerrain(4, 3));
    control.Init(WT::MakeHexTerrain(4, 3));
    const WeatherTerrain other = WT::MakeHexTerrain(5, 3);
    const ClimateCycles cycles = MakeCycles(other, OneCycle(0.1f, 0.5f, 0.1f));
    rig.sim.SetClimate(&cycles);
    rig.StepWeek(0);
    control.StepWeek(0);
    EXPECT_TRUE(WT::SameFields(rig.sim.Fields(), control.sim.Fields()));
    EXPECT_FALSE(rig.sim.Captured().climate.active);
}

// AC 22: a uniform +0.05 temperature offset raises the pass 1 target by 0.05 before the clamp.
TEST(ClimateCyclesPipeline, Ac22TemperatureOffsetRaisesPassOneTarget)
{
    const WeatherTerrain terrain = WT::MakeHexTerrain(4, 3);   // latitude 0.3, flat, water column 0
    Rig withClimate, control;
    QuietParams(withClimate.params);
    QuietParams(control.params);
    withClimate.Init(terrain); control.Init(terrain);
    ClimateCycles cycles = MakeCycles(terrain, OneCycle(0.05f, 0.0f, 0.0f));
    withClimate.sim.SetClimate(&cycles);

    withClimate.StepWeek(0);
    control.StepWeek(0);

    // With no heat transport, no orographic lift (flat), no snow and no influence, the committed temperature is
    // T0 + (target - T0) * heatCapacity * solarInput (cloudCover 0 so solarInput 1). The control target equals the
    // seeded T0, so the control does not move and the difference is exactly offset * (1 - cooling * lat) * heatCapacity.
    // Tolerance 1e-5: a handful of float operations on values below 1 (each rounds near 6e-8).
    const WeatherParameters& p = withClimate.params;
    for (uint32_t c = 0; c < 12; ++c)
    {
        const bool water = (c % 4) == 0;
        const float heatCap = water ? p.waterHeatCapacity : p.landHeatCapacity;
        const float expected = 0.05f * (1.0f - p.latitudeCoolingFactor * terrain.latitude[c]) * heatCap;
        EXPECT_NEAR(withClimate.sim.Fields().temperature[c] - control.sim.Fields().temperature[c], expected, 1e-5f) << "cell " << c;
    }
}

// AC 23: evapMultiplier 2 doubles primary ocean evaporation; secondary evaporation is untouched.
TEST(ClimateCyclesPipeline, Ac23EvaporationMultiplierDoublesPrimaryOnly)
{
    const WeatherTerrain terrain = WT::MakeHexTerrain(4, 3);   // column 0 ocean
    Rig withClimate, control;
    for (Rig* r : { &withClimate, &control })
    {
        QuietParams(r->params);
        r->hydro.Resize(12);
        for (uint32_t c = 0; c < 12; ++c)
        {
            const bool water = (c % 4) == 0;
            r->hydro.openWater[c] = water ? 1.0f : 0.0f;
            r->hydro.surfaceWetness[c] = water ? 0.0f : 0.5f;   // land cells evaporate from the ground only
            r->hydro.glacierEligible[c] = 0;
        }
        r->hydro.present = true;
        r->Init(terrain);
    }
    ClimateCycles cycles = MakeCycles(terrain, OneCycle(0.0f, 1.0f, 0.0f));   // 1 + 1 * wave(+1) = 2
    withClimate.sim.SetClimate(&cycles);

    withClimate.StepWeek(0);
    control.StepWeek(0);
    ASSERT_FLOAT_EQ(withClimate.sim.Captured().climate.evapMultiplier[0], 2.0f);

    const float start = withClimate.params.initialMoistureWater;   // 0.2, unsaturated
    for (uint32_t c = 0; c < 12; c += 4)   // ocean cells
    {
        const float gainControl = control.sim.Fields().moisture[c] - start;
        const float gainClimate = withClimate.sim.Fields().moisture[c] - start;
        ASSERT_GT(gainControl, 0.01f);
        EXPECT_NEAR(gainClimate / gainControl, 2.0f, 1e-4f) << "cell " << c;
    }
    for (uint32_t c = 0; c < 12; ++c)   // land cells: secondary only, bit identical
    {
        if ((c % 4) == 0) continue;
        EXPECT_EQ(withClimate.sim.Fields().moisture[c], control.sim.Fields().moisture[c]) << "cell " << c;
        EXPECT_GT(control.sim.Fields().moisture[c], withClimate.params.initialMoistureLand) << "secondary evaporation did nothing";
    }
}

// AC 24, function level: the shifted lookup moves every band boundary, including the lerp, by the shift.
TEST(ClimateCyclesPipeline, Ac24ShiftMovesBandBoundariesPoleward)
{
    WesterlyBand band;
    band.tradeEnd = 0.1f; band.westerlyStart = 0.2f; band.westerlyEnd = 0.5f; band.polarStart = 0.7f;
    const float shift = 0.1f;
    const WesterlyBand def;

    // Shift 0 is the plain function, for both the default and a custom band.
    for (float lat = 0.0f; lat <= 1.0f; lat += 0.01f)
    {
        EXPECT_EQ(PrevailingDirection(lat - 0.0f, def), PrevailingDirection(lat, def));
        EXPECT_EQ(PrevailingDirection(lat - 0.0f, band), PrevailingDirection(lat, band));
    }
    // At boundary + shift the shifted direction is the boundary's own direction.
    EXPECT_NEAR(PrevailingDirection((band.tradeEnd + shift) - shift, band), 0.0f, 1e-5f);
    EXPECT_NEAR(PrevailingDirection((0.5f * (band.tradeEnd + band.westerlyStart) + shift) - shift, band), 0.5f * kPi, 1e-5f);
    EXPECT_NEAR(PrevailingDirection((band.westerlyStart + shift) - shift, band), kPi, 1e-5f);
    EXPECT_NEAR(PrevailingDirection((0.5f * (band.westerlyEnd + band.polarStart) + shift) - shift, band), 1.5f * kPi, 1e-5f);
}

// AC 24, end to end: windShift moves the effective latitude of every cell, relative to the configured band.
TEST(ClimateCyclesPipeline, Ac24ShiftEndToEndDefaultAndCustomBand)
{
    for (int custom = 0; custom < 2; ++custom)
    {
        // Default band: lat 0.30 is mid trade-to-westerly lerp (pi/2); shifted by 0.1 it is 0.20, a trade wind (0).
        // Custom band {0.5,0.6,0.7,0.8}: lat 0.65 is westerly (pi); shifted by 0.1 it is 0.55, mid lerp (pi/2).
        WT::HexTerrainOptions o;
        o.latitude = custom ? 0.65f : 0.30f;
        const WeatherTerrain terrain = WT::MakeHexTerrain(4, 3, o);
        Rig withClimate, control;
        for (Rig* r : { &withClimate, &control })
        {
            r->params.pressureStrength = 0.0f;   // wind is the prevailing direction alone
            r->Init(terrain);
            if (custom)
            {
                WesterlyBand b;
                b.tradeEnd = 0.5f; b.westerlyStart = 0.6f; b.westerlyEnd = 0.7f; b.polarStart = 0.8f;
                r->sim.SetWesterlyBand(b);
            }
        }
        ClimateCycles cycles = MakeCycles(terrain, OneCycle(0.0f, 0.0f, 0.1f));
        withClimate.sim.SetClimate(&cycles);
        withClimate.StepWeek(0);
        control.StepWeek(0);

        const float controlExpected = custom ? kPi : 0.5f * kPi;
        const float shiftedExpected = custom ? 0.5f * kPi : 0.0f;
        for (uint32_t c = 0; c < 12; ++c)
        {
            EXPECT_LT(AngleDist(control.sim.Fields().windDirection[c], controlExpected), 1e-3f) << "control, custom " << custom;
            EXPECT_LT(AngleDist(withClimate.sim.Fields().windDirection[c], shiftedExpected), 1e-3f) << "shifted, custom " << custom;
        }
    }
}

// AC 24: the column-parity tie rule is unchanged under a shift (pure west snaps even column 3, odd column 2).
TEST(ClimateCyclesPipeline, Ac24ColumnParityTieRuleUnchangedUnderShift)
{
    WT::HexTerrainOptions o;
    o.latitude = 0.45f;   // default band: westerly [0.35, 0.55)
    const WeatherTerrain terrain = WT::MakeHexTerrain(4, 3, o);
    Rig rig;
    rig.params.pressureStrength = 0.0f;
    rig.Init(terrain);
    ClimateCycles cycles = MakeCycles(terrain, OneCycle(0.0f, 0.0f, 0.05f));   // 0.45 - 0.05 = 0.40, still westerly
    rig.sim.SetClimate(&cycles);
    rig.StepWeek(0);
    for (uint32_t c = 0; c < 12; ++c)
        EXPECT_EQ(rig.sim.Tables().dirIndex[c], (c % 4) % 2 == 0 ? 3 : 2) << "cell " << c;
}

// ---- AC 25: range independence (exhaustive pass, plan row 23) ----

namespace
{
    // One simulation driven by one executor; lane 0 (a single range) is the reference every other lane must equal.
    struct Lane
    {
        Lane(const char* n, Dia::ParallelExecutor::IParallelExecutor& e) : name(n), exec(&e) {}
        std::string                                 name;
        Dia::ParallelExecutor::IParallelExecutor*   exec;
        WeatherSimulation                           sim;
    };

    // The name of the first of the ten field arrays that differs bitwise, or "" when all are identical.
    std::string FirstDifferingArray(const WeatherFields& a, const WeatherFields& b)
    {
        if (!WT::SameFloats(a.moisture, b.moisture)) return "moisture";
        if (!WT::SameFloats(a.temperature, b.temperature)) return "temperature";
        if (!WT::SameFloats(a.pressure, b.pressure)) return "pressure";
        if (!WT::SameFloats(a.windDirection, b.windDirection)) return "windDirection";
        if (!WT::SameFloats(a.windSpeed, b.windSpeed)) return "windSpeed";
        if (!WT::SameFloats(a.precipitation, b.precipitation)) return "precipitation";
        if (!WT::SameFloats(a.cloudCover, b.cloudCover)) return "cloudCover";
        if (!WT::SameFloats(a.waterToGround, b.waterToGround)) return "waterToGround";
        if (!WT::SameFloats(a.snowPack, b.snowPack)) return "snowPack";
        if (!WT::SameFloats(a.pressureAnomaly, b.pressureAnomaly)) return "pressureAnomaly";
        return std::string();
    }

    // 104 weeks of Step with the climate set on every lane; fields compared to lane 0 after every week.
    void RunRangeIndependence(const ClimateCycleSet& set)
    {
        WT::HexTerrainOptions o;
        o.latitudeRamp = true;
        o.waterColumns = 2;
        const WeatherTerrain terrain = WT::MakeHexTerrain(12, 8, o);   // 96 cells: every range count below fits
        const WeatherParameters params = WT::MakeTestParams();
        const HydrologyInputs hydro;
        const InfluenceSnapshot influences;
        ClimateCycles cycles;
        ASSERT_TRUE(cycles.Initialise(set, terrain, ClimateStartSpec(), 1));

        WT::FixedRangeExecutor f1(1), f3(3), f7(7), f17(17);
        WT::ReverseRangeExecutor r0(0), r3(3), r7(7), r17(17);
        std::vector<std::unique_ptr<Lane>> lanes;
        lanes.emplace_back(new Lane("1 range", f1));
        lanes.emplace_back(new Lane("3 ranges", f3));
        lanes.emplace_back(new Lane("7 ranges", f7));
        lanes.emplace_back(new Lane("17 ranges", f17));
        lanes.emplace_back(new Lane("reverse default", r0));
        lanes.emplace_back(new Lane("reverse 3", r3));
        lanes.emplace_back(new Lane("reverse 7", r7));
        lanes.emplace_back(new Lane("reverse 17", r17));
        WeatherSimulation noClimate;
        ASSERT_TRUE(noClimate.Initialise(terrain, params, WT::TestRegistry()));
        Dia::ParallelExecutor::SerialExecutor serial;
        for (auto& l : lanes)
        {
            ASSERT_TRUE(l->sim.Initialise(terrain, params, WT::TestRegistry()));
            l->sim.SetClimate(&cycles);
        }

        for (uint32_t week = 0; week < 104; ++week)
        {
            const Season season = static_cast<Season>((week / 13) % 4);
            for (auto& l : lanes)
            {
                l->sim.Step(params, season, week % 52, WT::TestRegistry(), nullptr, hydro, influences, *l->exec, uint64_t(week) * 7u);
            }
            noClimate.Step(params, season, week % 52, WT::TestRegistry(), nullptr, hydro, influences, serial, 0);
            for (size_t i = 1; i < lanes.size(); ++i)
            {
                const std::string diff = FirstDifferingArray(lanes[0]->sim.Fields(), lanes[i]->sim.Fields());
                ASSERT_TRUE(diff.empty()) << "ordering bug: '" << lanes[i]->name << "' differs from '1 range' in " << diff
                                          << " after week " << (week + 1);
                ASSERT_TRUE(WT::SameFloats(lanes[0]->sim.GetCommittedClimateTemperatureOffset(),
                                           lanes[i]->sim.GetCommittedClimateTemperatureOffset()))
                    << lanes[i]->name << " climate offset, week " << (week + 1);
            }
        }
        // Guard against a vacuous test: the cycles changed the output.
        EXPECT_FALSE(WT::SameFields(lanes[0]->sim.Fields(), noClimate.Fields()));
    }
}

TEST(ClimateCyclesPipeline, Ac25FieldsAreBitIdenticalAt1_3_7_And17RangesAndInReverseOver104WeeksWithBothDefaultCyclesOn)
{
    RunRangeIndependence(DefaultCycles());
}

// The defaults barely move in 104 weeks (periods of 4 and 40 years); a short-period set with every pattern and every
// field exercises the climate offsets in all three passes.
TEST(ClimateCyclesPipeline, Ac25FieldsAreBitIdenticalAcrossRangeCountsWithFastCyclesOfEveryPatternOver104Weeks)
{
    ClimateCycleSet set = DefaultCycles();
    set.cycles.Add(WT::MakeSineCycle("fast", 91, 0.1f, 0.5f, 0.1f));
    set.cycles.Add(WT::MakeLatitudeCycle("lat", 140, 0.08f, 0.3f, 1.0f));
    set.cycles.Add(WT::MakeCoastInlandCycle("coast", 77, 0.06f, 0.2f, 1.0f));
    RunRangeIndependence(set);
}
