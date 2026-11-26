// A4 Climate Cycles, pure debug report behind cow.weather.info what:cycles (climate-cycles.md AC 37).
#include <gtest/gtest.h>

#include <DraoiHexWorldWeather/ClimateCycleFile.h>
#include <DraoiHexWorldWeather/ClimateCycles.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>

#include <cstring>

namespace
{
    using namespace Draoi::HexWorld::Weather;
    namespace WT = Draoi::HexWorld::Weather::Testing;
    using Dia::Core::StringCRC;

    WeatherTerrain Terrain()
    {
        WT::HexTerrainOptions o;
        o.latitudeRamp = true;
        return WT::MakeHexTerrain(4, 3, o);
    }

    ClimateCycles MakeDefault()
    {
        ClimateCycles c;
        EXPECT_TRUE(c.Initialise(DefaultCycles(), Terrain(), ClimateStartSpec(), 1));
        return c;
    }

    double Weight(const ClimateCycles& c, uint32_t i, int64_t cell)
    {
        const float* w = c.CellWeights(i);
        return (cell < 0 || w == nullptr) ? 1.0 : static_cast<double>(w[cell]);
    }
}

TEST(ClimateCyclesDebug, Ac37UAndWaveEqualDirectCallsForAnExplicitDay)
{
    const ClimateCycles c = MakeDefault();
    const uint64_t days[] = { 100, 5000 };
    for (uint64_t day : days)
    {
        const CycleReport r = BuildCycleReport(c, day, -1);
        ASSERT_EQ(r.rows.Size(), c.GetCycleCount());
        for (uint32_t i = 0; i < r.rows.Size(); ++i)
        {
            EXPECT_EQ(r.rows[i].u, c.PhaseAt(i, day));
            EXPECT_EQ(r.rows[i].wave, c.WaveAt(i, day));
        }
    }
}

TEST(ClimateCyclesDebug, Ac37BuildingTwiceIsIdenticalAndEvaluateIsUnchanged)
{
    const ClimateCycles c = MakeDefault();
    ClimateOffsets before;
    before.Resize(c.GetCellCount());
    c.Evaluate(777, before);

    const CycleReport a = BuildCycleReport(c, 5000, 3);
    const CycleReport b = BuildCycleReport(c, 5000, 3);
    ASSERT_EQ(a.rows.Size(), b.rows.Size());
    for (uint32_t i = 0; i < a.rows.Size(); ++i)
    {
        EXPECT_EQ(a.rows[i].u, b.rows[i].u);
        EXPECT_EQ(a.rows[i].wave, b.rows[i].wave);
        EXPECT_EQ(a.rows[i].temperature, b.rows[i].temperature);
        EXPECT_EQ(a.rows[i].enabled, b.rows[i].enabled);
    }
    EXPECT_EQ(a.totalTemperature, b.totalTemperature);
    EXPECT_EQ(a.coldness, b.coldness);

    ClimateOffsets after;
    after.Resize(c.GetCellCount());
    c.Evaluate(777, after);
    EXPECT_EQ(before.active, after.active);
    for (uint32_t i = 0; i < c.GetCellCount(); ++i)
    {
        EXPECT_EQ(before.tempOffset[i], after.tempOffset[i]);
        EXPECT_EQ(before.evapMultiplier[i], after.evapMultiplier[i]);
        EXPECT_EQ(before.windShift[i], after.windShift[i]);
    }
}

TEST(ClimateCyclesDebug, Ac37RowCarriesIdPeriodAndFlags)
{
    const ClimateCycles c = MakeDefault();
    const CycleReport r = BuildCycleReport(c, 10, -1);
    ASSERT_EQ(r.rows.Size(), 2u);
    EXPECT_STREQ(r.rows[0u].idText, "oscillation_4y");
    EXPECT_EQ(r.rows[0u].id, StringCRC("oscillation_4y"));
    EXPECT_EQ(r.rows[0u].periodDays, 1456u);
    EXPECT_STREQ(r.rows[1u].idText, "ice_age_40y");
    EXPECT_EQ(r.rows[1u].periodDays, 14560u);
    EXPECT_TRUE(r.rows[0u].enabled);
    EXPECT_FALSE(r.rows[0u].pinned);
    EXPECT_FALSE(r.hasCell);
    EXPECT_EQ(r.coldness, 0.0f);
}

TEST(ClimateCyclesDebug, Ac37GlobalContributionsAndTotalsWhenNoCell)
{
    const ClimateCycles c = MakeDefault();
    const uint64_t day = 400;
    const CycleReport r = BuildCycleReport(c, day, -1);
    const double amp[2][3] = { { 0.03, 0.15, 0.03 }, { -0.12, -0.2, -0.05 } };
    double st = 0.0, se = 0.0, sw = 0.0;
    for (uint32_t i = 0; i < 2; ++i)
    {
        const double wave = c.WaveAt(i, day);
        EXPECT_FLOAT_EQ(r.rows[i].temperature, static_cast<float>(static_cast<float>(amp[i][0]) * wave));
        EXPECT_FLOAT_EQ(r.rows[i].evaporation, static_cast<float>(static_cast<float>(amp[i][1]) * wave));
        EXPECT_FLOAT_EQ(r.rows[i].windLatitudeShift, static_cast<float>(static_cast<float>(amp[i][2]) * wave));
        st += static_cast<float>(amp[i][0]) * wave;
        se += static_cast<float>(amp[i][1]) * wave;
        sw += static_cast<float>(amp[i][2]) * wave;
    }
    EXPECT_NEAR(r.totalTemperature, st, 1e-6);
    EXPECT_NEAR(r.totalEvaporation, se, 1e-6);
    EXPECT_NEAR(r.totalWindLatitudeShift, sw, 1e-6);
}

TEST(ClimateCyclesDebug, Ac37CellContributionsUseTheCellWeightAndColdnessMatches)
{
    const ClimateCycles c = MakeDefault();
    const uint64_t day = 900;
    const int64_t cell = 5;
    const CycleReport r = BuildCycleReport(c, day, cell);
    EXPECT_TRUE(r.hasCell);
    EXPECT_EQ(r.coldness, c.Coldness(5, day));

    const double ampT[2] = { static_cast<double>(0.03f), static_cast<double>(-0.12f) };
    double st = 0.0;
    for (uint32_t i = 0; i < 2; ++i)
    {
        const double expected = ampT[i] * Weight(c, i, cell) * c.WaveAt(i, day);
        EXPECT_NEAR(r.rows[i].temperature, expected, 1e-6);
        st += expected;
    }
    EXPECT_NEAR(r.totalTemperature, st, 1e-6);
    // The two default cycles carry non-unit weights at this cell, so the cell report differs from the global one.
    const CycleReport g = BuildCycleReport(c, day, -1);
    EXPECT_NE(r.rows[1u].temperature, g.rows[1u].temperature);
}

TEST(ClimateCyclesDebug, Ac37OutOfRangeCellMeansNoCell)
{
    const ClimateCycles c = MakeDefault();
    const CycleReport r = BuildCycleReport(c, 50, static_cast<int64_t>(c.GetCellCount()));
    EXPECT_FALSE(r.hasCell);
    EXPECT_EQ(r.coldness, 0.0f);
    const CycleReport g = BuildCycleReport(c, 50, -1);
    EXPECT_EQ(r.totalTemperature, g.totalTemperature);
}

TEST(ClimateCyclesDebug, Ac37PinnedCycleReportsPinPhaseAndDisabledHasZeroContribution)
{
    ClimateCycles c = MakeDefault();
    ASSERT_TRUE(c.Pin(StringCRC("oscillation_4y"), 364));
    ASSERT_TRUE(c.SetEnabled(StringCRC("ice_age_40y"), false));

    const CycleReport r = BuildCycleReport(c, 123, -1);
    ASSERT_EQ(r.rows.Size(), 2u);
    EXPECT_TRUE(r.rows[0u].pinned);
    EXPECT_EQ(r.rows[0u].u, c.PhaseAt(0, 123));
    EXPECT_EQ(r.rows[0u].u, c.PhaseAt(0, 9999));   // pinned: day independent
    EXPECT_FALSE(r.rows[1u].enabled);
    EXPECT_EQ(r.rows[1u].temperature, 0.0f);
    EXPECT_EQ(r.rows[1u].evaporation, 0.0f);
    EXPECT_EQ(r.rows[1u].windLatitudeShift, 0.0f);
    // Totals sum enabled cycles only.
    EXPECT_EQ(r.totalTemperature, r.rows[0u].temperature);
    EXPECT_EQ(r.totalEvaporation, r.rows[0u].evaporation);
    EXPECT_EQ(r.totalWindLatitudeShift, r.rows[0u].windLatitudeShift);
}

TEST(ClimateCyclesDebug, Ac37TotalsAreUnclamped)
{
    ClimateCycleSet s = DefaultCycles();
    s.cycles[0u].amplitude.temperature = 0.9f;   // far past the 0.3 Evaluate clamp
    ClimateCycles c;
    ASSERT_TRUE(c.Initialise(s, Terrain(), ClimateStartSpec(), 1));
    const CycleReport r = BuildCycleReport(c, 0, -1);
    EXPECT_GT(r.totalTemperature, 0.3f);
}
