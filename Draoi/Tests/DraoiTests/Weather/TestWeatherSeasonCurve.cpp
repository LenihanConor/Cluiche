// A4 Living Weather row 3: the smooth seasonal baseline curve.
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/living-weather.md (section 1; AC 1, AC 2)
#include <gtest/gtest.h>

#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>
#include <DraoiHexWorldWeather/SeasonBlend.h>
#include <DraoiHexWorldWeather/WeatherRunner.h>
#include <DraoiHexWorldWeather/WeatherSimulation.h>

#include <algorithm>
#include <cstdint>
#include <cmath>
#include <cstring>
#include <vector>

namespace
{
    using namespace Draoi::HexWorld;
    using namespace Draoi::HexWorld::Weather;
    namespace WT = Draoi::HexWorld::Weather::Testing;

    WeatherTerrain MakeTerrain()
    {
        WT::HexTerrainOptions o;
        o.latitudeRamp = true;
        o.waterColumns = 2;
        WeatherTerrain t = WT::MakeHexTerrain(16, 12, o);
        for (uint32_t i = 0; i < t.biome.Size(); ++i) t.biome[i] = static_cast<BiomeIndex>(i % 13u);
        return t;
    }

    uint64_t Fnv(uint64_t h, const Dia::Core::Containers::DynamicArray<float>& a)
    {
        for (uint32_t i = 0; i < a.Size(); ++i)
        {
            uint32_t bits;
            std::memcpy(&bits, &a[i], sizeof(bits));
            for (int b = 0; b < 4; ++b) { h ^= (bits >> (8 * b)) & 0xFFu; h *= 1099511628211ull; }
        }
        return h;
    }

    uint64_t HashFields(const WeatherFields& f)
    {
        uint64_t h = 14695981039346656037ull;
        h = Fnv(h, f.temperature); h = Fnv(h, f.moisture); h = Fnv(h, f.pressure);
        h = Fnv(h, f.precipitation); h = Fnv(h, f.snowPack);
        return h;
    }

    struct Year
    {
        std::vector<double> landMeanTemperature;   // after each committed week
        uint64_t            finalHash = 0;
    };

    Year RunWeeks(SeasonCurve curve, uint32_t weeks)
    {
        const WeatherTerrain terrain = MakeTerrain();
        WeatherParameters params = WT::MakeTestParams();
        params.seasonCurve = curve;
        Dia::ParallelExecutor::SerialExecutor serial;
        WeatherRunner runner(WT::TestRegistry());
        EXPECT_TRUE(runner.Start(terrain, params, nullptr, 0, serial));
        const HydrologyInputs hydro;
        const InfluenceSnapshot influences;
        Year y;
        for (uint32_t w = 0; w < weeks; ++w)
        {
            EXPECT_TRUE(runner.StepWeek(0, params, hydro, influences, serial));
            const WeatherFields& f = runner.Sim().Fields();
            double sum = 0.0;
            uint32_t land = 0;
            for (uint32_t i = 0; i < terrain.waterSource.Size(); ++i)
            {
                if (terrain.waterSource[i] != WaterSource::None) continue;
                sum += f.temperature[i];
                ++land;
            }
            y.landMeanTemperature.push_back(sum / double(land));
        }
        y.finalHash = HashFields(runner.Sim().Fields());
        return y;
    }
}

// Pinned from the output BEFORE the seasonal curve existed: `step` is today's behaviour, bit for bit.
TEST(WeatherSeasonCurve, StepCurveIsBitIdenticalToThePreChangeOutput)
{
    const Year y = RunWeeks(SeasonCurve::Step, 26);
    EXPECT_EQ(y.finalHash, 11422398323719469564ull);
}

namespace
{
    // Weekly mean land temperature over the second simulated year (after a 52-week spin-up), so the seeding transient is gone.
    std::vector<double> SecondYear(SeasonCurve curve)
    {
        const WeatherTerrain terrain = MakeTerrain();
        WeatherParameters params = WT::MakeTestParams();
        params.seasonCurve = curve;
        Dia::ParallelExecutor::SerialExecutor serial;
        WeatherRunner runner(WT::TestRegistry());
        EXPECT_TRUE(runner.Start(terrain, params, nullptr, 52, serial));
        const HydrologyInputs hydro;
        const InfluenceSnapshot influences;
        std::vector<double> means;
        for (uint32_t w = 0; w < 52; ++w)
        {
            EXPECT_TRUE(runner.StepWeek(0, params, hydro, influences, serial));
            const WeatherFields& f = runner.Sim().Fields();
            double sum = 0.0;
            uint32_t land = 0;
            for (uint32_t i = 0; i < terrain.waterSource.Size(); ++i)
            {
                if (terrain.waterSource[i] != WaterSource::None) continue;
                sum += f.temperature[i];
                ++land;
            }
            means.push_back(sum / double(land));
        }
        return means;
    }

    struct ChangeStats { double minChange, medianChange, maxChange; };

    ChangeStats WeeklyChange(const std::vector<double>& means)
    {
        std::vector<double> d;
        for (size_t i = 1; i < means.size(); ++i) d.push_back(std::fabs(means[i] - means[i - 1]));
        std::vector<double> sorted = d;
        std::sort(sorted.begin(), sorted.end());
        return { sorted.front(), sorted[sorted.size() / 2], sorted.back() };
    }

    WeatherParameters SmoothParams()
    {
        WeatherParameters p = WT::MakeTestParams();
        p.seasonCurve = SeasonCurve::Smooth;
        return p;
    }
}

TEST(WeatherSeasonCurve, BlendIsExactlyTheSeasonAtEachSeasonCentreWeek)
{
    const WeatherParameters p = SmoothParams();
    const uint32_t weeks[4] = { 6, 19, 32, 45 };
    const Season seasons[4] = { Season::Spring, Season::Summer, Season::Autumn, Season::Winter };
    for (uint32_t k = 0; k < 4; ++k)
    {
        const SeasonBlend b = SeasonBlendFor(p, seasons[k], weeks[k]);
        EXPECT_EQ(b.a, seasons[k]) << "week " << weeks[k];
        EXPECT_EQ(b.t, 0.0f) << "week " << weeks[k];
    }
}

TEST(WeatherSeasonCurve, BlendInterpolatesBetweenNeighbouringSeasonsAndWrapsTheYear)
{
    const WeatherParameters p = SmoothParams();
    SeasonBlend b = SeasonBlendFor(p, Season::Spring, 0);    // week 0: winter -> spring, 7 of 13 weeks on
    EXPECT_EQ(b.a, Season::Winter);
    EXPECT_EQ(b.b, Season::Spring);
    const float u = 7.0f / 13.0f;
    EXPECT_NEAR(b.t, u * u * (3.0f - 2.0f * u), 1e-6f);

    b = SeasonBlendFor(p, Season::Winter, 51);               // week 51: winter -> next spring, 6 of 13 weeks on
    EXPECT_EQ(b.a, Season::Winter);
    EXPECT_EQ(b.b, Season::Spring);
    const float v = 6.0f / 13.0f;
    EXPECT_NEAR(b.t, v * v * (3.0f - 2.0f * v), 1e-6f);

    b = SeasonBlendFor(p, Season::Spring, 12);               // week 12: spring -> summer, 6 of 13 weeks on
    EXPECT_EQ(b.a, Season::Spring);
    EXPECT_EQ(b.b, Season::Summer);

    for (uint32_t w = 0; w < 52; ++w)                        // always in [0, 1], and the weight rises through each season gap
    {
        const SeasonBlend x = SeasonBlendFor(p, Season::Spring, w);
        EXPECT_GE(x.t, 0.0f);
        EXPECT_LT(x.t, 1.0f);
    }
}

TEST(WeatherSeasonCurve, StepCurveNeverBlends)
{
    WeatherParameters p = WT::MakeTestParams();
    p.seasonCurve = SeasonCurve::Step;
    for (uint32_t w = 0; w < 52; ++w)
    {
        const SeasonBlend b = SeasonBlendFor(p, Season::Autumn, w);
        EXPECT_EQ(b.a, Season::Autumn);
        EXPECT_EQ(b.b, Season::Autumn);
        EXPECT_EQ(b.t, 0.0f);
    }
}

TEST(WeatherSeasonCurve, TableBaselineIsExactAtSeasonCentresAndBlendedBetween)
{
    const WeatherTerrain terrain = MakeTerrain();
    const WeatherParameters p = SmoothParams();
    const uint32_t n = terrain.biome.Size();
    std::vector<float> out(n);

    struct Centre { uint32_t week; Season season; const float* row; };
    const Centre centres[4] = { { 6, Season::Spring, p.baselineSpring }, { 19, Season::Summer, p.baselineSummer },
                                { 32, Season::Autumn, p.baselineAutumn }, { 45, Season::Winter, p.baselineWinter } };
    for (const Centre& c : centres)
    {
        ResolveBlendedBaseline(SeasonBlendFor(p, c.season, c.week), terrain, p, WT::TestRegistry(), nullptr, out.data());
        for (uint32_t i = 0; i < n; ++i)
            ASSERT_EQ(out[i], c.row[terrain.biome[i]]) << "week " << c.week << " cell " << i;
    }

    // Week 12 sits 6/13 of the way from spring to summer: every cell lies between its two table values.
    ResolveBlendedBaseline(SeasonBlendFor(p, Season::Spring, 12), terrain, p, WT::TestRegistry(), nullptr, out.data());
    for (uint32_t i = 0; i < n; ++i)
    {
        const float a = p.baselineSpring[terrain.biome[i]], b = p.baselineSummer[terrain.biome[i]];
        EXPECT_GE(out[i], std::min(a, b) - 1e-6f);
        EXPECT_LE(out[i], std::max(a, b) + 1e-6f);
    }
}

TEST(WeatherSeasonCurve, PerCellBaselineIsExactAtCentresAndBlendedBetween)
{
    const WeatherTerrain terrain = MakeTerrain();
    const WeatherParameters p = SmoothParams();
    const uint32_t n = terrain.biome.Size();
    SeasonalBaselineInput input;
    input.temperature.Reserve(n);
    input.temperatureNext.Reserve(n);
    for (uint32_t i = 0; i < n; ++i) { input.temperature.Add(0.2f + 0.01f * float(i % 7)); input.temperatureNext.Add(0.8f); }
    std::vector<float> out(n);

    ResolveBlendedBaseline(SeasonBlendFor(p, Season::Summer, 19), terrain, p, WT::TestRegistry(), &input, out.data());
    for (uint32_t i = 0; i < n; ++i) ASSERT_EQ(out[i], input.temperature[i]);          // centre week: exactly the supplied season

    ResolveBlendedBaseline(SeasonBlendFor(p, Season::Summer, 25), terrain, p, WT::TestRegistry(), &input, out.data());
    for (uint32_t i = 0; i < n; ++i)
    {
        EXPECT_GT(out[i], input.temperature[i]);                                       // pulled towards the next season
        EXPECT_LT(out[i], input.temperatureNext[i]);
    }

    SeasonalBaselineInput onlyThis;                                                     // no next season supplied: used as given
    onlyThis.temperature.Reserve(n);
    for (uint32_t i = 0; i < n; ++i) onlyThis.temperature.Add(input.temperature[i]);   // DynamicArray assignment truncates
    ResolveBlendedBaseline(SeasonBlendFor(p, Season::Summer, 25), terrain, p, WT::TestRegistry(), &onlyThis, out.data());
    for (uint32_t i = 0; i < n; ++i) ASSERT_EQ(out[i], input.temperature[i]);
}

TEST(WeatherSeasonCurve, SmoothCurveChangesLandTemperatureEveryWeekWithoutJumps)
{
    const ChangeStats smooth = WeeklyChange(SecondYear(SeasonCurve::Smooth));
    EXPECT_GT(smooth.minChange, 1e-6) << "temperature must change every single week";
    EXPECT_LE(smooth.maxChange, 2.0 * smooth.medianChange) << "no week may change by more than twice the median week";
}

TEST(WeatherSeasonCurve, StepCurveStillShowsTheOldPlateausAndJumps)
{
    const ChangeStats step = WeeklyChange(SecondYear(SeasonCurve::Step));
    EXPECT_GT(step.maxChange, 2.0 * step.medianChange) << "the step curve jumps at each season boundary";
}
