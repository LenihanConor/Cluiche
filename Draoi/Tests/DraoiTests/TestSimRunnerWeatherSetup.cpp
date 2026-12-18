// SimRunner weather adapter (Feature 4): layer table and the setup model/validator.
#include <gtest/gtest.h>

#include <DraoiHexWorldSimRunner/Adapters/Weather/WeatherLayerIds.h>
#include <DraoiHexWorldSimRunner/Adapters/Weather/WeatherSetup.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>

#include <cmath>
#include <set>
#include <string>

using namespace Draoi::HexWorld::SimRunner;
using namespace Draoi::HexWorld::SimRunner::Weather;
namespace HW = Draoi::HexWorld::Weather;
namespace WT = Draoi::HexWorld::Weather::Testing;

namespace
{
    RunConfig Config(uint32_t weeks = 10, uint32_t spinUp = 4)
    {
        RunConfig c;
        c.weeks = weeks;
        c.spinUpWeeks = spinUp;
        return c;
    }

    bool Parse(const SetupList& setup, const RunConfig& config, uint32_t cells, WeatherSetupPlan& plan, std::string& error)
    {
        AdapterError err;
        const bool ok = ParseWeatherSetup(setup, config, cells, plan, err);
        error = err.message.AsCStr();
        return ok;
    }
}

// ---- Layer table (AC 1) --------------------------------------------------------------------------------------------

TEST(SimRunnerWeatherLayers, TableHasTenNamesInWeatherFieldsOrder)
{
    ASSERT_EQ(kWeatherLayerCount, 10u);
    const char* expected[10] = {"weather.moisture", "weather.temperature", "weather.pressure", "weather.wind_direction",
                                "weather.wind_speed", "weather.precipitation", "weather.cloud_cover", "weather.water_to_ground",
                                "weather.snow_pack", "weather.pressure_anomaly"};
    for (uint32_t i = 0; i < 10; ++i)
    {
        EXPECT_STREQ(kWeatherLayerNames[i], expected[i]) << i;
        EXPECT_EQ(WeatherLayerId(i), LayerId(expected[i])) << i;
    }
}

TEST(SimRunnerWeatherLayers, NamesAreUniqueAndIdsDoNotCollide)
{
    std::set<std::string> names;
    std::set<uint32_t>    ids;
    for (uint32_t i = 0; i < kWeatherLayerCount; ++i)
    {
        names.insert(kWeatherLayerNames[i]);
        ids.insert(static_cast<uint32_t>(WeatherLayerId(i).Value()));
    }
    EXPECT_EQ(names.size(), 10u);
    EXPECT_EQ(ids.size(), 10u);
}

TEST(SimRunnerWeatherLayers, LayerValuesFollowWeatherFieldsDeclarationOrder)
{
    HW::WeatherFields f;
    f.Resize(3);
    float v = 1.0f;
    HW::WeatherFields* p = &f;
    Dia::Core::Containers::DynamicArray<float>* arrays[10] = {&p->moisture, &p->temperature, &p->pressure, &p->windDirection,
                                                             &p->windSpeed, &p->precipitation, &p->cloudCover, &p->waterToGround,
                                                             &p->snowPack, &p->pressureAnomaly};
    for (auto* a : arrays) { (*a)[0u] = v; v += 1.0f; }
    for (uint32_t i = 0; i < 10; ++i)
    {
        ASSERT_NE(WeatherLayerValues(f, i), nullptr) << i;
        EXPECT_EQ(WeatherLayerValues(f, i)[0], float(i + 1)) << i;
    }
    EXPECT_EQ(WeatherLayerValues(f, 10), nullptr);
    HW::WeatherFields empty;
    EXPECT_EQ(WeatherLayerValues(empty, 0), nullptr);
}

// ---- Setup parameters ----------------------------------------------------------------------------------------------

TEST(SimRunnerWeatherSetup, ParameterApplyCoversEveryTableKeyAndEdgeInflow)
{
    HW::WeatherParameters p = WT::MakeTestParams();
    EXPECT_TRUE(ApplyWeatherSetupParameter("boundary.edge_inflow", 0.0, p));
    EXPECT_FALSE(p.edgeInflow);
    EXPECT_TRUE(ApplyWeatherSetupParameter("boundary.edge_inflow", 1.0, p));
    EXPECT_TRUE(p.edgeInflow);
    EXPECT_TRUE(ApplyWeatherSetupParameter("precipitation.precip_rate", 0.25, p));
    EXPECT_FLOAT_EQ(p.precipRate, 0.25f);
    EXPECT_TRUE(IsWeatherSetupParameter("solar.lapse_rate"));
    EXPECT_TRUE(IsWeatherSetupParameter("init.initial_moisture_land"));
}

TEST(SimRunnerWeatherSetup, UnknownKeyChangesNothing)
{
    HW::WeatherParameters p = WT::MakeTestParams();
    const float before = p.precipRate;
    EXPECT_FALSE(ApplyWeatherSetupParameter("precipitation.nope", 9.0, p));
    EXPECT_FALSE(ApplyWeatherSetupParameter(nullptr, 9.0, p));
    EXPECT_FALSE(IsWeatherSetupParameter("influence.max_strength"));   // not a run-setup parameter
    EXPECT_FALSE(IsWeatherSetupParameter("baseline.spring"));
    EXPECT_FALSE(IsWeatherSetupParameter(""));
    EXPECT_EQ(p.precipRate, before);
}

// ---- Validator -----------------------------------------------------------------------------------------------------

TEST(SimRunnerWeatherSetup, EmptyListIsValidAndCarriesTheSpinUp)
{
    SetupList setup;
    WeatherSetupPlan plan;
    std::string error;
    ASSERT_TRUE(Parse(setup, Config(10, 7), 100, plan, error)) << error;
    EXPECT_FALSE(plan.info.hasStorm);
    EXPECT_FALSE(plan.info.hasPreset);
    EXPECT_FALSE(plan.info.hasStartWeekOffset);
    EXPECT_EQ(plan.info.spinUpWeeks, 7u);
    EXPECT_EQ(plan.params.Size(), 0u);
}

TEST(SimRunnerWeatherSetup, AcceptsOneOfEachAndReportsTheStormInfo)
{
    SetupList setup;
    setup.Add(MakeStartWeekOffset(26));
    setup.Add(MakeSetParameter("boundary.edge_inflow", 0.0));
    setup.Add(MakeStormForcing(42, 0.2, 3));
    WeatherSetupPlan plan;
    std::string error;
    ASSERT_TRUE(Parse(setup, Config(20, 52), 100, plan, error)) << error;
    EXPECT_TRUE(plan.info.hasStartWeekOffset);
    EXPECT_EQ(plan.info.startWeekOffset, 26u);
    ASSERT_EQ(plan.params.Size(), 1u);
    EXPECT_STREQ(plan.params[0u].key.AsCStr(), "boundary.edge_inflow");
    EXPECT_TRUE(plan.info.hasStorm);
    EXPECT_EQ(plan.info.stormSpawnCell, 42u);
    EXPECT_EQ(plan.info.holdWeeks, 3u);
    EXPECT_EQ(plan.info.stormStartWeek, 1u);
    EXPECT_EQ(plan.info.stormReleaseWeek, 55u);   // spin-up end 52 + hold 3
    EXPECT_FLOAT_EQ(plan.info.stormIntensity, 0.2f);
}

TEST(SimRunnerWeatherSetup, StormStartingLaterReleasesLater)
{
    SetupList setup;
    setup.Add(MakeStormForcing(1, 0.1, 2, 5));
    WeatherSetupPlan plan;
    std::string error;
    ASSERT_TRUE(Parse(setup, Config(10, 4), 10, plan, error)) << error;
    EXPECT_EQ(plan.info.stormStartWeek, 5u);
    EXPECT_EQ(plan.info.stormReleaseWeek, 4u + 4u + 2u);
}

TEST(SimRunnerWeatherSetup, UnknownCommandIsNamed)
{
    SetupList setup;
    SetupCommand c;
    c.name = Dia::Core::StringCRC("weather.explode");
    setup.Add(c);
    WeatherSetupPlan plan;
    std::string error;
    EXPECT_FALSE(Parse(setup, Config(), 10, plan, error));
    EXPECT_NE(error.find("setup[0]"), std::string::npos) << error;
    EXPECT_NE(error.find("weather.explode"), std::string::npos) << error;
}

TEST(SimRunnerWeatherSetup, UnknownParameterKeyNamesTheKey)
{
    SetupList setup;
    setup.Add(MakeSetParameter("boundary.edge_inflow", 0.0));
    setup.Add(MakeSetParameter("boundary.edge_infloww", 0.0));
    WeatherSetupPlan plan;
    std::string error;
    EXPECT_FALSE(Parse(setup, Config(), 10, plan, error));
    EXPECT_NE(error.find("setup[1]"), std::string::npos) << error;
    EXPECT_NE(error.find("boundary.edge_infloww"), std::string::npos) << error;
}

TEST(SimRunnerWeatherSetup, DuplicateParameterKeyIsRejected)
{
    SetupList setup;
    setup.Add(MakeSetParameter("snow.melt_rate", 1.0));
    setup.Add(MakeSetParameter("snow.melt_rate", 2.0));
    WeatherSetupPlan plan;
    std::string error;
    EXPECT_FALSE(Parse(setup, Config(), 10, plan, error));
    EXPECT_NE(error.find("snow.melt_rate"), std::string::npos) << error;
}

TEST(SimRunnerWeatherSetup, StormCellOutOfRangeIsRejected)
{
    for (uint32_t cell : {10u, 11u, 100000u})
    {
        SetupList setup;
        setup.Add(MakeStormForcing(cell, 0.2, 3));
        WeatherSetupPlan plan;
        std::string error;
        EXPECT_FALSE(Parse(setup, Config(), 10, plan, error)) << cell;
        EXPECT_NE(error.find("out of range"), std::string::npos) << error;
    }
    SetupList edge;
    edge.Add(MakeStormForcing(9, 0.2, 3));
    WeatherSetupPlan plan;
    std::string error;
    EXPECT_TRUE(Parse(edge, Config(), 10, plan, error)) << error;
}

TEST(SimRunnerWeatherSetup, NonPositiveOrHugeHoldIsRejected)
{
    for (int32_t hold : {-1, 0, 70000})
    {
        SetupList setup;
        setup.Add(MakeStormForcing(1, 0.2, hold));
        WeatherSetupPlan plan;
        std::string error;
        EXPECT_FALSE(Parse(setup, Config(), 10, plan, error)) << hold;
        EXPECT_NE(error.find("hold_weeks"), std::string::npos) << error;
    }
}

TEST(SimRunnerWeatherSetup, StormIntensityOutsideZeroOneIsRejected)
{
    for (double intensity : {-0.01, 1.01, 5.0})
    {
        SetupList setup;
        setup.Add(MakeStormForcing(1, intensity, 2));
        WeatherSetupPlan plan;
        std::string error;
        EXPECT_FALSE(Parse(setup, Config(), 10, plan, error)) << intensity;
    }
    SetupList ok;
    ok.Add(MakeStormForcing(1, 0.0, 2));
    ok.Add(MakeStormForcing(2, 1.0, 2));   // second storm is a separate rejection
    WeatherSetupPlan plan;
    std::string error;
    EXPECT_FALSE(Parse(ok, Config(), 10, plan, error));
    EXPECT_NE(error.find("given twice"), std::string::npos) << error;
}

TEST(SimRunnerWeatherSetup, StormWeekMustBeInsideThePublishedWeeks)
{
    for (uint32_t week : {0u, 11u})
    {
        SetupList setup;
        setup.Add(MakeStormForcing(1, 0.2, 2, week));
        WeatherSetupPlan plan;
        std::string error;
        EXPECT_FALSE(Parse(setup, Config(10, 4), 10, plan, error)) << week;
    }
    SetupList last;
    last.Add(MakeStormForcing(1, 0.2, 2, 10));
    WeatherSetupPlan plan;
    std::string error;
    EXPECT_TRUE(Parse(last, Config(10, 4), 10, plan, error)) << error;
}

TEST(SimRunnerWeatherSetup, PreStartStepsMustBeWeekZero)
{
    SetupCommand offset = MakeStartWeekOffset(13);
    offset.week = 3;
    SetupCommand param = MakeSetParameter("snow.melt_rate", 1.0);
    param.week = 1;
    SetupCommand preset = MakeApplyPreset("p");
    preset.week = 2;
    for (const SetupCommand& c : {offset, param, preset})
    {
        SetupList setup;
        setup.Add(c);
        WeatherSetupPlan plan;
        std::string error;
        EXPECT_FALSE(Parse(setup, Config(10, 0), 10, plan, error)) << c.name.AsChar();
        EXPECT_NE(error.find("week must be 0"), std::string::npos) << error;
    }
}

TEST(SimRunnerWeatherSetup, PresetNeedsNoSpinUp)
{
    SetupList setup;
    setup.Add(MakeApplyPreset("winter_snow"));
    WeatherSetupPlan plan;
    std::string error;
    EXPECT_FALSE(Parse(setup, Config(10, 5), 10, plan, error));
    EXPECT_NE(error.find("spin-up"), std::string::npos) << error;
    ASSERT_TRUE(Parse(setup, Config(10, 0), 10, plan, error)) << error;
    EXPECT_TRUE(plan.info.hasPreset);
    EXPECT_EQ(plan.presetId, Dia::Core::StringCRC("winter_snow"));
}

TEST(SimRunnerWeatherSetup, MissingOrBadArgumentsAreNamed)
{
    SetupCommand noCell;
    noCell.name = Dia::Core::StringCRC(kSetupStormForcing);
    noCell.week = 1;
    SetupList setup;
    setup.Add(noCell);
    WeatherSetupPlan plan;
    std::string error;
    EXPECT_FALSE(Parse(setup, Config(), 10, plan, error));
    EXPECT_NE(error.find("'cell'"), std::string::npos) << error;

    SetupCommand nan = MakeStartWeekOffset(1);
    nan.args[0u].number = std::nan("");
    SetupList nanList;
    nanList.Add(nan);
    EXPECT_FALSE(Parse(nanList, Config(), 10, plan, error));

    SetupCommand fractional = MakeStartWeekOffset(1);
    fractional.args[0u].number = 1.5;
    SetupList fracList;
    fracList.Add(fractional);
    EXPECT_FALSE(Parse(fracList, Config(), 10, plan, error));
    SetupCommand negative = MakeStartWeekOffset(1);
    negative.args[0u].number = -1.0;
    SetupList negList;
    negList.Add(negative);
    EXPECT_FALSE(Parse(negList, Config(), 10, plan, error));

    SetupCommand emptyPreset = MakeApplyPreset("");
    SetupList emptyList;
    emptyList.Add(emptyPreset);
    EXPECT_FALSE(Parse(emptyList, Config(10, 0), 10, plan, error));
}

TEST(SimRunnerWeatherSetup, FirstBadEntryWinsAndLaterOnesAreNotRead)
{
    SetupList setup;
    setup.Add(MakeStormForcing(999, 0.2, 2));   // bad cell at index 0
    setup.Add(MakeSetParameter("nope", 1.0));   // would be a second error
    WeatherSetupPlan plan;
    std::string error;
    EXPECT_FALSE(Parse(setup, Config(), 10, plan, error));
    EXPECT_NE(error.find("setup[0]"), std::string::npos) << error;
    EXPECT_EQ(error.find("nope"), std::string::npos) << error;
}

// ---- Storm influence step (the real storm path) -------------------------------------------------------------------------

TEST(SimRunnerWeatherSetup, StormInfluenceFillsTheInfoWithAOneWeekImpulse)
{
    SetupList setup;
    setup.Add(MakeStormInfluence(42, 1.0, 3, 2));
    WeatherSetupPlan plan;
    std::string error;
    ASSERT_TRUE(Parse(setup, Config(10, 4), 100, plan, error)) << error;
    EXPECT_TRUE(plan.info.hasStorm);
    EXPECT_TRUE(plan.info.stormIsInfluence);
    EXPECT_EQ(plan.info.stormSpawnCell, 42u);
    EXPECT_FLOAT_EQ(plan.info.stormIntensity, 1.0f);   // the influence strength
    EXPECT_EQ(plan.info.stormRadius, 3u);
    EXPECT_EQ(plan.info.stormStartWeek, 2u);
    EXPECT_EQ(plan.info.holdWeeks, 1u);
    EXPECT_EQ(plan.info.stormReleaseWeek, 4u + (2u - 1u) + 1u);   // spin-up + (start - 1) + the one landing week
}

TEST(SimRunnerWeatherSetup, StormInfluenceRejectsBadCellStrengthRadiusAndWeek)
{
    WeatherSetupPlan plan;
    std::string error;
    {
        SetupList s; s.Add(MakeStormInfluence(100, 1.0, 3));   // cell == cell count
        EXPECT_FALSE(Parse(s, Config(), 100, plan, error));
        EXPECT_NE(error.find("setup[0]"), std::string::npos) << error;
        EXPECT_NE(error.find("out of range"), std::string::npos) << error;
    }
    for (double strength : { 0.0, -0.1, 1.5 })
    {
        SetupList s; s.Add(MakeStormInfluence(1, strength, 3));
        EXPECT_FALSE(Parse(s, Config(), 100, plan, error)) << strength;
        EXPECT_NE(error.find("strength"), std::string::npos) << error;
    }
    {
        SetupList s; s.Add(MakeStormInfluence(1, 1.0, 70000));
        EXPECT_FALSE(Parse(s, Config(), 100, plan, error));
        EXPECT_NE(error.find("radius"), std::string::npos) << error;
    }
    for (uint32_t week : { 0u, 11u })
    {
        SetupList s; s.Add(MakeStormInfluence(1, 1.0, 3, week));
        EXPECT_FALSE(Parse(s, Config(10, 4), 100, plan, error)) << week;
        EXPECT_NE(error.find("week"), std::string::npos) << error;
    }
}

TEST(SimRunnerWeatherSetup, OnlyOneStormPerRunWhicheverKind)
{
    WeatherSetupPlan plan;
    std::string error;
    SetupList a; a.Add(MakeStormInfluence(1, 1.0, 3)); a.Add(MakeStormForcing(2, 0.2, 3));
    EXPECT_FALSE(Parse(a, Config(), 100, plan, error));
    EXPECT_NE(error.find("given twice"), std::string::npos) << error;
    SetupList b; b.Add(MakeStormForcing(2, 0.2, 3)); b.Add(MakeStormInfluence(1, 1.0, 3));
    EXPECT_FALSE(Parse(b, Config(), 100, plan, error));
    EXPECT_NE(error.find("given twice"), std::string::npos) << error;
}
