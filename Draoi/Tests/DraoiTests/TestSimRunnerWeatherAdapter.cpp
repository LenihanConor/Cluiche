// SimRunner weather adapter (Feature 4): WeatherAdapter over hand-built terrain. One real-weather fixture is built once and
// shared by AC 3 to 8 so the scoped Draoi suite stays fast.
#include <gtest/gtest.h>

#include <DraoiHexWorldSimRunner/Adapters/Weather/WeatherAdapter.h>
#include <DraoiHexWorldSimRunner/Adapters/Weather/WeatherWorldView.h>
#include <DraoiHexWorldSimRunner/RecordingTrace.h>
#include <DraoiHexWorldSimRunner/SimRunner.h>
#include <DraoiHexWorldSimRunner/Testing/InMemoryWorldView.h>
#include <DraoiHexWorldSimRunner/Testing/ScriptedCheck.h>
#include <DraoiHexWorldSimRunner/Testing/WeatherStubWorldSource.h>

#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DraoiHexWorldWeather/Testing/InfluenceTestHelpers.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestExecutors.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestTerrains.h>

#include <cstring>
#include <memory>
#include <string>
#include <vector>

using namespace Draoi::HexWorld::SimRunner;
using namespace Draoi::HexWorld::SimRunner::Weather;
namespace HW = Draoi::HexWorld::Weather;
namespace WT = Draoi::HexWorld::Weather::Testing;
namespace SWT = Draoi::HexWorld::SimRunner::Weather::Testing;

namespace
{
    constexpr uint32_t kW = 16, kH = 12;

    HW::WeatherTerrain MakeTerrain()
    {
        WT::HexTerrainOptions o;
        o.latitudeRamp = true;
        o.waterColumns = 2;
        return WT::MakeHexTerrain(kW, kH, o);
    }

    // One finished run: the trace plus what the adapter reported.
    struct RunResult
    {
        bool                            started = false;
        bool                            stepped = true;
        std::string                     error;
        std::unique_ptr<BakedWorld>     world;
        std::unique_ptr<RecordingTrace> trace;
        WeatherSetupInfo                info;
        StepProfile                     lastProfile;
    };

    RunResult Drive(WeatherAdapter& adapter, const HW::WeatherTerrain& terrain, const SetupList& setup, uint32_t weeks, uint32_t spinUp,
                    ExecutorKind executor = ExecutorKind::Capped)
    {
        RunResult r;
        r.world = std::make_unique<BakedWorld>();
        r.world->id = Dia::Core::StringCRC("world.a");
        r.world->terrain = std::make_unique<WeatherWorldView>(terrain);
        r.world->size = r.world->terrain->CellCount();
        RunConfig config;
        config.weeks = weeks;
        config.spinUpWeeks = spinUp;
        config.executor = executor;
        AdapterError err;
        r.started = adapter.Start(*r.world, SimParams(), setup, config, err);
        if (!r.started)
        {
            r.error = err.message.AsCStr();
            return r;
        }
        r.trace = std::make_unique<RecordingTrace>(adapter.SimKind(), *r.world->terrain);
        for (uint32_t w = 0; w < weeks; ++w)
        {
            if (!adapter.StepWeek(err))
            {
                r.stepped = false;
                r.error = err.message.AsCStr();
                break;
            }
            r.trace->BeginWeek();
            adapter.CommittedLayers(*r.trace);
        }
        r.info = adapter.SetupInfo();
        r.lastProfile = adapter.GetLastProfile();
        return r;
    }

    // Bitwise equality of every layer and cell of one week.
    bool SameWeek(const RecordingTrace& a, const RecordingTrace& b, uint32_t week)
    {
        for (uint32_t l = 0; l < kWeatherLayerCount; ++l)
        {
            if (a.Has(WeatherLayerId(l), week) != b.Has(WeatherLayerId(l), week)) return false;
            for (uint32_t c = 0; c < a.World().CellCount(); ++c)
            {
                const float x = a.Cell(WeatherLayerId(l), week, c), y = b.Cell(WeatherLayerId(l), week, c);
                if (std::memcmp(&x, &y, sizeof(float)) != 0) return false;
            }
        }
        return true;
    }

    bool SameTrace(const RecordingTrace& a, const RecordingTrace& b)
    {
        if (a.WeekCount() != b.WeekCount()) return false;
        for (uint32_t w = 1; w <= a.WeekCount(); ++w)
        {
            if (!SameWeek(a, b, w)) return false;
        }
        return true;
    }

    uint32_t CellAt(uint32_t col, uint32_t row) { return row * kW + col; }

    class PresetBook final : public IWeatherPresetResolver
    {
    public:
        bool Resolve(Dia::Core::StringCRC id, const HW::WeatherTerrain&, const HW::WeatherPreset*& preset,
                     const Draoi::HexWorld::CellSelectorSet*& resolved, AdapterError& err) override
        {
            ++resolveCalls;
            if (!(id == Dia::Core::StringCRC("winter_snow")) || !loaded)
            {
                err.message.SetText("no such preset");
                return false;
            }
            preset = &mPreset;
            resolved = &mPreset.selectors;
            return true;
        }

        void Load(const std::string& season)
        {
            Json::Value doc;
            Json::Reader reader;
            const std::string text = std::string("{\"format\":\"draoi.weather_preset\",\"version\":1,\"name\":\"winter_snow\",\"season\":\"") + season +
                R"(","selectors":{"ocean":{"op":"!=","slot":"terrain","field":"water_source","value":0}},)"
                R"("fills":[{"field":"snowPack","value":0.8,"where":"all"}],"forcings":[]})";
            ASSERT_TRUE(reader.parse(text, doc));
            mCoast = WT::MakeCoastRange(40, 24);
            HW::PresetError perr;
            ASSERT_TRUE(HW::LoadWeatherPreset(doc, *mCoast.fields, mPreset, perr)) << perr.key.AsCStr() << ": " << perr.reason.AsCStr();
            Draoi::HexWorld::SelectorError se;
            const Dia::Geometry2D::HexTopology topo(40, 24);
            ASSERT_TRUE(mPreset.selectors.Resolve(*mCoast.fields, topo, se)) << se.reason.AsCStr();
            loaded = true;
        }

        const HW::WeatherTerrain& Terrain() const { return mCoast.terrain; }

        bool loaded = false;
        int  resolveCalls = 0;

    private:
        WT::CoastRange   mCoast;
        HW::WeatherPreset mPreset;
    };

    // The shared real-weather runs (AC 3 to 8).
    class SimRunnerWeatherAdapterRuns : public ::testing::Test
    {
    protected:
        static void SetUpTestSuite()
        {
            sTerrain = MakeTerrain();
            sParams = WT::MakeTestParams();
            sCapped = std::make_unique<WT::FixedRangeExecutor>(4);
            sAdapter = std::make_unique<WeatherAdapter>(sParams, WT::TestRegistry(), *sCapped);

            sPlain = Drive(*sAdapter, sTerrain, SetupList(), 6, 13);

            sCappedYear = Drive(*sAdapter, sTerrain, SetupList(), 52, 0, ExecutorKind::Capped);
            sReverseYear = Drive(*sAdapter, sTerrain, SetupList(), 52, 0, ExecutorKind::ReverseOrder7);

            SetupList storm;
            storm.Add(MakeStartWeekOffset(13));
            storm.Add(MakeStormForcing(CellAt(0, 6), 0.2, 3));
            sStormA = Drive(*sAdapter, sTerrain, storm, 8, 5);
            sStormReuse = Drive(*sAdapter, sTerrain, storm, 8, 5);   // same adapter instance again
            WeatherAdapter fresh2(sParams, WT::TestRegistry(), *sCapped);
            sStormFresh = Drive(fresh2, sTerrain, storm, 8, 5);      // a fresh instance
            sNoStorm = Drive(*sAdapter, sTerrain, SetupList(), 8, 5);
        }

        static void TearDownTestSuite()
        {
            sPlain = RunResult();
            sCappedYear = RunResult();
            sReverseYear = RunResult();
            sStormA = RunResult();
            sStormReuse = RunResult();
            sStormFresh = RunResult();
            sNoStorm = RunResult();
            sAdapter.reset();
            sCapped.reset();
        }

        static HW::WeatherTerrain                    sTerrain;
        static HW::WeatherParameters                 sParams;
        static std::unique_ptr<WT::FixedRangeExecutor> sCapped;
        static std::unique_ptr<WeatherAdapter>       sAdapter;
        static RunResult sPlain, sCappedYear, sReverseYear, sStormA, sStormReuse, sStormFresh, sNoStorm;
    };

    HW::WeatherTerrain                      SimRunnerWeatherAdapterRuns::sTerrain;
    HW::WeatherParameters                   SimRunnerWeatherAdapterRuns::sParams;
    std::unique_ptr<WT::FixedRangeExecutor> SimRunnerWeatherAdapterRuns::sCapped;
    std::unique_ptr<WeatherAdapter>         SimRunnerWeatherAdapterRuns::sAdapter;
    RunResult SimRunnerWeatherAdapterRuns::sPlain, SimRunnerWeatherAdapterRuns::sCappedYear, SimRunnerWeatherAdapterRuns::sReverseYear,
        SimRunnerWeatherAdapterRuns::sStormA, SimRunnerWeatherAdapterRuns::sStormReuse, SimRunnerWeatherAdapterRuns::sStormFresh, SimRunnerWeatherAdapterRuns::sNoStorm;
}

// ---- AC 3: recorded weeks ------------------------------------------------------------------------------------------

TEST_F(SimRunnerWeatherAdapterRuns, PlainRunRecordsExactlyTheRequestedWeeksNotTheSpinUp)
{
    ASSERT_TRUE(sPlain.started) << sPlain.error;
    ASSERT_TRUE(sPlain.stepped) << sPlain.error;
    EXPECT_EQ(sPlain.trace->WeekCount(), 6u);
    EXPECT_EQ(sPlain.trace->SimKind(), WeatherSimKind());
}

TEST_F(SimRunnerWeatherAdapterRuns, EveryLayerIsPresentForEveryRecordedWeek)
{
    ASSERT_TRUE(sPlain.started);
    for (uint32_t w = 1; w <= 6; ++w)
    {
        for (uint32_t l = 0; l < kWeatherLayerCount; ++l)
        {
            EXPECT_TRUE(sPlain.trace->Has(WeatherLayerId(l), w)) << kWeatherLayerNames[l] << " week " << w;
        }
    }
    EXPECT_FALSE(sPlain.trace->Has(WeatherLayerId(0), 7));
    EXPECT_FALSE(sPlain.trace->Has(WeatherLayerId(0), 0));
    EXPECT_STREQ(sPlain.trace->LayerName(WeatherLayerId(2)), "weather.pressure");
}

TEST_F(SimRunnerWeatherAdapterRuns, FirstRecordedWeekIsCalendarWeekSpinUpPlusOne)
{
    ASSERT_TRUE(sPlain.started);
    WeatherAdapter probe(sParams, WT::TestRegistry(), *sCapped);
    const RunResult r = Drive(probe, sTerrain, SetupList(), 1, 13);
    ASSERT_TRUE(r.started);
    EXPECT_EQ(probe.CalendarWeekOfPublishedWeek(1), 14u);
    EXPECT_EQ(probe.CalendarWeekOfPublishedWeek(2), 15u);
    EXPECT_EQ(probe.StepsDone(), 1u);
    EXPECT_EQ(probe.Sim().GetCommittedWeek(), 14u);   // 13 spin-up + 1 published
}

TEST_F(SimRunnerWeatherAdapterRuns, RecordedValuesAreTheCommittedFieldsOfTheStepJustTaken)
{
    WeatherAdapter probe(sParams, WT::TestRegistry(), *sCapped);
    AdapterError err;
    BakedWorld world;
    world.terrain = std::make_unique<WeatherWorldView>(sTerrain);
    RunConfig config;
    config.weeks = 2;
    config.spinUpWeeks = 3;
    ASSERT_TRUE(probe.Start(world, SimParams(), SetupList(), config, err));
    RecordingTrace trace(probe.SimKind(), *world.terrain);
    ASSERT_TRUE(probe.StepWeek(err));
    trace.BeginWeek();
    probe.CommittedLayers(trace);
    const HW::WeatherFields& f = probe.Sim().Fields();
    for (uint32_t c = 0; c < f.CellCount(); ++c)
    {
        EXPECT_EQ(trace.Cell(WeatherLayerId(0), 1, c), f.moisture[c]);
        EXPECT_EQ(trace.Cell(WeatherLayerId(4), 1, c), f.windSpeed[c]);
        EXPECT_EQ(trace.Cell(WeatherLayerId(9), 1, c), f.pressureAnomaly[c]);
    }
}

// ---- AC 6: storm hold and release ----------------------------------------------------------------------------------

TEST_F(SimRunnerWeatherAdapterRuns, StormInfoReportsReleaseSpawnAndHoldFromTheRun)
{
    ASSERT_TRUE(sStormA.started) << sStormA.error;
    ASSERT_TRUE(sStormA.stepped) << sStormA.error;
    EXPECT_TRUE(sStormA.info.hasStorm);
    EXPECT_EQ(sStormA.info.stormSpawnCell, CellAt(0, 6));
    EXPECT_EQ(sStormA.info.holdWeeks, 3u);
    EXPECT_EQ(sStormA.info.stormReleaseWeek, 5u + 3u);   // spin-up end plus hold
    EXPECT_EQ(sStormA.info.startWeekOffset, 13u);
    EXPECT_EQ(sStormA.info.spinUpWeeks, 5u);
}

TEST_F(SimRunnerWeatherAdapterRuns, StormForcingIsHeldExactlyHoldWeeksThenReleased)
{
    WeatherAdapter probe(sParams, WT::TestRegistry(), *sCapped);
    SetupList storm;
    storm.Add(MakeStormForcing(CellAt(0, 6), 0.2, 3));
    BakedWorld world;
    world.terrain = std::make_unique<WeatherWorldView>(sTerrain);
    RunConfig config;
    config.weeks = 6;
    config.spinUpWeeks = 4;
    AdapterError err;
    ASSERT_TRUE(probe.Start(world, SimParams(), storm, config, err));
    EXPECT_EQ(probe.Sim().ForcingCount(), 0u);   // not added before the first published week
    uint32_t releasedAt = 0;
    for (uint32_t w = 1; w <= 6; ++w)
    {
        ASSERT_TRUE(probe.StepWeek(err));
        if (probe.Sim().ForcingCount() == 0 && releasedAt == 0)
        {
            releasedAt = static_cast<uint32_t>(probe.Sim().GetCommittedWeek());
        }
        if (w < 3) EXPECT_EQ(probe.Sim().ForcingCount(), 1u) << "week " << w;
    }
    EXPECT_EQ(releasedAt, probe.SetupInfo().stormReleaseWeek);
    EXPECT_EQ(releasedAt, 4u + 3u);
    EXPECT_EQ(probe.Sim().ForcingCount(), 0u);
}

TEST_F(SimRunnerWeatherAdapterRuns, StormChangesTheRunComparedWithNoStorm)
{
    ASSERT_TRUE(sStormA.started && sNoStorm.started);
    // The storm run also has offset 13, so compare against a storm-free run at the same offset.
    WeatherAdapter probe(sParams, WT::TestRegistry(), *sCapped);
    SetupList offsetOnly;
    offsetOnly.Add(MakeStartWeekOffset(13));
    const RunResult noStorm = Drive(probe, sTerrain, offsetOnly, 8, 5);
    ASSERT_TRUE(noStorm.started);
    EXPECT_FALSE(SameTrace(*sStormA.trace, *noStorm.trace));
    // The forced pressure shows at the storm cell in week 1.
    EXPECT_NE(sStormA.trace->Cell(WeatherLayerId(2), 1, CellAt(0, 6)), noStorm.trace->Cell(WeatherLayerId(2), 1, CellAt(0, 6)));
}

// ---- AC 7: determinism and reuse -----------------------------------------------------------------------------------

TEST_F(SimRunnerWeatherAdapterRuns, SameSetupOnOneReusedAdapterGivesIdenticalLayers)
{
    ASSERT_TRUE(sStormA.started && sStormReuse.started);
    EXPECT_TRUE(SameTrace(*sStormA.trace, *sStormReuse.trace));
}

TEST_F(SimRunnerWeatherAdapterRuns, SameSetupOnAFreshAdapterGivesIdenticalLayers)
{
    ASSERT_TRUE(sStormFresh.started);
    EXPECT_TRUE(SameTrace(*sStormA.trace, *sStormFresh.trace));
}

TEST_F(SimRunnerWeatherAdapterRuns, ARunAfterAStormRunCarriesNothingOver)
{
    // sNoStorm ran on the reused adapter after storm runs; a fresh adapter must give the same layers.
    WeatherAdapter fresh(sParams, WT::TestRegistry(), *sCapped);
    const RunResult r = Drive(fresh, sTerrain, SetupList(), 8, 5);
    ASSERT_TRUE(r.started && sNoStorm.started);
    EXPECT_TRUE(SameTrace(*r.trace, *sNoStorm.trace));
    EXPECT_FALSE(sNoStorm.info.hasStorm);
}

// ---- AC 8: executor agreement --------------------------------------------------------------------------------------

TEST_F(SimRunnerWeatherAdapterRuns, CappedAndReverseOrder7AgreeAtWeeks13_26_39_52)
{
    ASSERT_TRUE(sCappedYear.started && sReverseYear.started);
    ASSERT_EQ(sCappedYear.trace->WeekCount(), 52u);
    ASSERT_EQ(sReverseYear.trace->WeekCount(), 52u);
    for (uint32_t w : {13u, 26u, 39u, 52u})
    {
        EXPECT_TRUE(SameWeek(*sCappedYear.trace, *sReverseYear.trace, w)) << "week " << w;
    }
}

TEST_F(SimRunnerWeatherAdapterRuns, ReverseOrderRunSplitsIntoSevenRanges)
{
    ASSERT_TRUE(sReverseYear.started);
    EXPECT_GT(sReverseYear.lastProfile.rangeCount, 0u);
    EXPECT_LE(sReverseYear.lastProfile.rangeCount, 7u);
    // The capped (4-range) run reports its own count.
    EXPECT_LE(sCappedYear.lastProfile.rangeCount, 4u);
}

// ---- AC 10: profile ------------------------------------------------------------------------------------------------

TEST_F(SimRunnerWeatherAdapterRuns, LastProfileIsReadableAfterAStep)
{
    ASSERT_TRUE(sPlain.started);
    EXPECT_GE(sPlain.lastProfile.cpuMs, 0.0);
    EXPECT_GT(sPlain.lastProfile.rangeCount, 0u);
}

TEST(SimRunnerWeatherAdapter, ProfileIsZeroBeforeAnyRun)
{
    WT::FixedRangeExecutor capped(2);
    WeatherAdapter adapter(WT::MakeTestParams(), WT::TestRegistry(), capped);
    const StepProfile p = adapter.GetLastProfile();
    EXPECT_EQ(p.cpuMs, 0.0);
    EXPECT_EQ(p.rangeCount, 0u);
    EXPECT_FALSE(adapter.IsReady());
}

// ---- AC 5: edge_inflow ---------------------------------------------------------------------------------------------

TEST(SimRunnerWeatherAdapter, EdgeInflowOffChangesTheStateAfterSpinUp)
{
    WT::FixedRangeExecutor capped(2);
    const HW::WeatherTerrain terrain = MakeTerrain();
    WeatherAdapter adapter(WT::MakeTestParams(), WT::TestRegistry(), capped);

    SetupList off;
    off.Add(MakeSetParameter("boundary.edge_inflow", 0.0));
    const RunResult withOff = Drive(adapter, terrain, off, 1, 20);
    ASSERT_TRUE(withOff.started) << withOff.error;
    EXPECT_FALSE(adapter.RunParameters().edgeInflow);
    const RunResult unset = Drive(adapter, terrain, SetupList(), 1, 20);
    ASSERT_TRUE(unset.started);
    EXPECT_TRUE(adapter.RunParameters().edgeInflow);
    // Spin-up is part of the run, so the difference is already in the first published week.
    EXPECT_FALSE(SameTrace(*withOff.trace, *unset.trace));
}

TEST(SimRunnerWeatherAdapter, ParameterOverrideDoesNotLeakIntoTheNextRun)
{
    WT::FixedRangeExecutor capped(2);
    const HW::WeatherTerrain terrain = MakeTerrain();
    WeatherAdapter adapter(WT::MakeTestParams(), WT::TestRegistry(), capped);
    SetupList over;
    over.Add(MakeSetParameter("precipitation.precip_rate", 0.9));
    ASSERT_TRUE(Drive(adapter, terrain, over, 1, 0).started);
    EXPECT_FLOAT_EQ(adapter.RunParameters().precipRate, 0.9f);
    ASSERT_TRUE(Drive(adapter, terrain, SetupList(), 1, 0).started);
    EXPECT_FLOAT_EQ(adapter.RunParameters().precipRate, 0.5f);
}

TEST(SimRunnerWeatherAdapter, UnknownParameterKeyFailsNamingTheKeyAndSimulatesNothing)
{
    WT::FixedRangeExecutor capped(2);
    const HW::WeatherTerrain terrain = MakeTerrain();
    WeatherAdapter adapter(WT::MakeTestParams(), WT::TestRegistry(), capped);
    SetupList bad;
    bad.Add(MakeSetParameter("boundary.edge_inflowx", 0.0));
    const RunResult r = Drive(adapter, terrain, bad, 3, 5);
    EXPECT_FALSE(r.started);
    EXPECT_NE(r.error.find("boundary.edge_inflowx"), std::string::npos) << r.error;
    EXPECT_FALSE(adapter.IsReady());
    EXPECT_EQ(adapter.StepsDone(), 0u);
    AdapterError err;
    EXPECT_FALSE(adapter.StepWeek(err));
}

// ---- AC 9: invalid setup rejected before any week ------------------------------------------------------------------

TEST(SimRunnerWeatherAdapter, InvalidSetupIsRejectedBeforeAnyWeekRuns)
{
    WT::FixedRangeExecutor capped(2);
    const HW::WeatherTerrain terrain = MakeTerrain();
    PresetBook book;
    WeatherAdapter adapter(WT::MakeTestParams(), WT::TestRegistry(), capped, &book);

    SetupList cell;
    cell.Add(MakeStormForcing(kW * kH, 0.2, 2));
    SetupList hold;
    hold.Add(MakeStormForcing(3, 0.2, -2));
    SetupList preset;
    preset.Add(MakeApplyPreset("no_such_preset"));
    for (const SetupList* list : {&cell, &hold, &preset})
    {
        const RunResult r = Drive(adapter, terrain, *list, 3, list == &preset ? 0u : 4u);
        EXPECT_FALSE(r.started);
        EXPECT_FALSE(r.error.empty());
        EXPECT_FALSE(adapter.IsReady());
        EXPECT_EQ(adapter.StepsDone(), 0u);
    }
    const RunResult cellRun = Drive(adapter, terrain, cell, 3, 4);
    EXPECT_NE(cellRun.error.find("setup[0]"), std::string::npos) << cellRun.error;
    const RunResult presetRun = Drive(adapter, terrain, preset, 3, 0);
    EXPECT_NE(presetRun.error.find("no_such_preset"), std::string::npos) << presetRun.error;
}

TEST(SimRunnerWeatherAdapter, PresetStepWithoutAResolverFails)
{
    WT::FixedRangeExecutor capped(2);
    const HW::WeatherTerrain terrain = MakeTerrain();
    WeatherAdapter adapter(WT::MakeTestParams(), WT::TestRegistry(), capped);
    SetupList preset;
    preset.Add(MakeApplyPreset("winter_snow"));
    const RunResult r = Drive(adapter, terrain, preset, 2, 0);
    EXPECT_FALSE(r.started);
    EXPECT_NE(r.error.find("resolver"), std::string::npos) << r.error;
}

TEST(SimRunnerWeatherAdapter, FailedStartLeavesTheAdapterUsableForTheNextRun)
{
    WT::FixedRangeExecutor capped(2);
    const HW::WeatherTerrain terrain = MakeTerrain();
    WeatherAdapter adapter(WT::MakeTestParams(), WT::TestRegistry(), capped);
    SetupList bad;
    bad.Add(MakeStormForcing(99999, 0.2, 2));
    EXPECT_FALSE(Drive(adapter, terrain, bad, 2, 2).started);
    const RunResult good = Drive(adapter, terrain, SetupList(), 2, 2);
    EXPECT_TRUE(good.started);
    EXPECT_EQ(good.trace->WeekCount(), 2u);
}

// ---- World problems ------------------------------------------------------------------------------------------------

TEST(SimRunnerWeatherAdapter, WorldWithoutWeatherTerrainFails)
{
    WT::FixedRangeExecutor capped(2);
    WeatherAdapter adapter(WT::MakeTestParams(), WT::TestRegistry(), capped);
    BakedWorld none;
    AdapterError err;
    RunConfig config;
    config.weeks = 1;
    EXPECT_FALSE(adapter.Start(none, SimParams(), SetupList(), config, err));
    EXPECT_NE(std::string(err.message.AsCStr()).find("no terrain"), std::string::npos);

    BakedWorld other;
    other.terrain = std::make_unique<Draoi::HexWorld::SimRunner::Testing::InMemoryWorldView>(10);
    EXPECT_FALSE(adapter.Start(other, SimParams(), SetupList(), config, err));
    EXPECT_NE(std::string(err.message.AsCStr()).find("weather terrain"), std::string::npos);
}

TEST(SimRunnerWeatherAdapter, TerrainWithNoWaterSourceIsRejectedBySimulation)
{
    WT::FixedRangeExecutor capped(2);
    WeatherAdapter adapter(WT::MakeTestParams(), WT::TestRegistry(), capped);
    WT::HexTerrainOptions o;
    o.waterColumns = 0;
    const RunResult r = Drive(adapter, WT::MakeHexTerrain(6, 6, o), SetupList(), 2, 1);
    EXPECT_FALSE(r.started);
    EXPECT_NE(r.error.find("rejected the terrain"), std::string::npos) << r.error;
    EXPECT_FALSE(adapter.IsReady());
}

TEST(SimRunnerWeatherAdapter, StepAndCommitBeforeStartAreHarmless)
{
    WT::FixedRangeExecutor capped(2);
    WeatherAdapter adapter(WT::MakeTestParams(), WT::TestRegistry(), capped);
    AdapterError err;
    EXPECT_FALSE(adapter.StepWeek(err));
    Draoi::HexWorld::SimRunner::Testing::InMemoryWorldView view(4);
    RecordingTrace trace(adapter.SimKind(), view);
    trace.BeginWeek();
    adapter.CommittedLayers(trace);   // no-op before Start
    EXPECT_FALSE(trace.Has(WeatherLayerId(0), 1));
}

// ---- AC 4: preset run ----------------------------------------------------------------------------------------------

TEST(SimRunnerWeatherAdapter, PresetRunStartsInThePresetsSeasonWithoutSpinUp)
{
    WT::FixedRangeExecutor capped(2);
    PresetBook book;
    book.Load("Winter");
    WeatherAdapter adapter(WT::MakeTestParams(), WT::TestRegistry(), capped, &book);
    SetupList setup;
    setup.Add(MakeApplyPreset("winter_snow"));
    const RunResult r = Drive(adapter, book.Terrain(), setup, 2, 0);
    ASSERT_TRUE(r.started) << r.error;
    ASSERT_TRUE(r.stepped) << r.error;
    EXPECT_EQ(adapter.SeasonOfPublishedWeek(1), HW::Season::Winter);
    EXPECT_EQ(r.info.startWeekOffset, 39u);   // the preset's season start, derived when no offset step is given
    EXPECT_TRUE(r.info.hasPreset);
    EXPECT_EQ(r.trace->WeekCount(), 2u);
    EXPECT_EQ(book.resolveCalls, 1);
    float maxSnow = 0.0f;
    for (uint32_t c = 0; c < r.trace->World().CellCount(); ++c)
    {
        const float v = r.trace->Cell(WeatherLayerId(8), 1, c);
        if (v > maxSnow) maxSnow = v;
    }
    EXPECT_GT(maxSnow, 0.3f);   // the preset's snow fill survives the first winter week
}

TEST(SimRunnerWeatherAdapter, ExplicitMatchingOffsetIsAcceptedAndMismatchIsNamed)
{
    WT::FixedRangeExecutor capped(2);
    PresetBook book;
    book.Load("Winter");
    WeatherAdapter adapter(WT::MakeTestParams(), WT::TestRegistry(), capped, &book);

    SetupList match;
    match.Add(MakeStartWeekOffset(39));
    match.Add(MakeApplyPreset("winter_snow"));
    const RunResult ok = Drive(adapter, book.Terrain(), match, 1, 0);
    EXPECT_TRUE(ok.started) << ok.error;
    EXPECT_EQ(ok.info.startWeekOffset, 39u);

    SetupList mismatch;
    mismatch.Add(MakeStartWeekOffset(0));   // Spring
    mismatch.Add(MakeApplyPreset("winter_snow"));
    const RunResult bad = Drive(adapter, book.Terrain(), mismatch, 1, 0);
    EXPECT_FALSE(bad.started);
    EXPECT_NE(bad.error.find("Spring"), std::string::npos) << bad.error;
    EXPECT_NE(bad.error.find("Winter"), std::string::npos) << bad.error;
}

TEST(SimRunnerWeatherAdapter, SeasonFollowsTheCalendarFromTheOffset)
{
    WT::FixedRangeExecutor capped(2);
    const HW::WeatherTerrain terrain = MakeTerrain();
    WeatherAdapter adapter(WT::MakeTestParams(), WT::TestRegistry(), capped);
    SetupList setup;
    setup.Add(MakeStartWeekOffset(26));   // Autumn
    ASSERT_TRUE(Drive(adapter, terrain, setup, 1, 0).started);
    EXPECT_EQ(adapter.SeasonOfPublishedWeek(1), HW::Season::Autumn);
    EXPECT_EQ(adapter.SeasonOfPublishedWeek(14), HW::Season::Winter);
    EXPECT_EQ(adapter.SeasonOfPublishedWeek(0), HW::Season::Autumn);   // 0 is clamped to the first week
}

// ---- AC 13: stub world source --------------------------------------------------------------------------------------

TEST(SimRunnerWeatherAdapter, StubSourceServesTheTerrainByIdAndNamesAnUnknownId)
{
    SWT::WeatherStubWorldSource source;
    source.AddWorld("world.a", MakeTerrain(), 77);
    BakedWorld out;
    WorldSourceError err;
    ASSERT_TRUE(source.Load(Dia::Core::StringCRC("world.a"), out, err));
    EXPECT_EQ(out.size, kW * kH);
    EXPECT_EQ(out.hash, 77u);
    ASSERT_TRUE(out.terrain);
    EXPECT_EQ(out.terrain->CellCount(), kW * kH);
    const HW::WeatherTerrain* t = static_cast<const HW::WeatherTerrain*>(out.terrain->SimData(WeatherSimKind()));
    ASSERT_NE(t, nullptr);
    EXPECT_EQ(t->width, kW);
    EXPECT_EQ(out.terrain->SimData(Dia::Core::StringCRC("sim.other")), nullptr);

    BakedWorld missing;
    EXPECT_FALSE(source.Load(Dia::Core::StringCRC("world.nope"), missing, err));
    EXPECT_NE(std::string(err.message.AsCStr()).find("world.nope"), std::string::npos);
    EXPECT_EQ(source.LoadCount(), 2);
}

TEST(SimRunnerWeatherAdapter, StubSourceHandsOutIndependentCopies)
{
    SWT::WeatherStubWorldSource source;
    source.AddWorld("w", MakeTerrain());
    BakedWorld a, b;
    WorldSourceError err;
    ASSERT_TRUE(source.Load(Dia::Core::StringCRC("w"), a, err));
    ASSERT_TRUE(source.Load(Dia::Core::StringCRC("w"), b, err));
    EXPECT_NE(a.terrain.get(), b.terrain.get());
    EXPECT_NE(a.terrain->SimData(WeatherSimKind()), b.terrain->SimData(WeatherSimKind()));
}

// ---- Edge cases (gap audit) ----------------------------------------------------------------------------------------

TEST(SimRunnerWeatherAdapterEdge, StormLongerThanTheRunIsStillHeldAtTheEnd)
{
    WT::FixedRangeExecutor capped(2);
    WeatherAdapter adapter(WT::MakeTestParams(), WT::TestRegistry(), capped);
    SetupList setup;
    setup.Add(MakeStormForcing(CellAt(0, 3), 0.25, 20));
    const RunResult r = Drive(adapter, MakeTerrain(), setup, 3, 2);
    ASSERT_TRUE(r.started && r.stepped) << r.error;
    EXPECT_EQ(adapter.Sim().ForcingCount(), 1u);
    EXPECT_EQ(r.info.stormReleaseWeek, 22u);                       // beyond the run's last committed week (5)
    EXPECT_LT(adapter.Sim().GetCommittedWeek(), r.info.stormReleaseWeek);
}

TEST(SimRunnerWeatherAdapterEdge, StormStartingAtWeekThreeIsAddedBeforeThatWeekOnly)
{
    WT::FixedRangeExecutor capped(2);
    WeatherAdapter adapter(WT::MakeTestParams(), WT::TestRegistry(), capped);
    SetupList setup;
    setup.Add(MakeStormForcing(CellAt(0, 3), 0.25, 2, 3));
    BakedWorld world;
    world.terrain = std::make_unique<WeatherWorldView>(MakeTerrain());
    RunConfig config;
    config.weeks = 6;
    config.spinUpWeeks = 1;
    AdapterError err;
    ASSERT_TRUE(adapter.Start(world, SimParams(), setup, config, err)) << err.message.AsCStr();
    ASSERT_TRUE(adapter.StepWeek(err));
    EXPECT_EQ(adapter.Sim().ForcingCount(), 0u);
    ASSERT_TRUE(adapter.StepWeek(err));
    EXPECT_EQ(adapter.Sim().ForcingCount(), 0u);
    ASSERT_TRUE(adapter.StepWeek(err));
    EXPECT_EQ(adapter.Sim().ForcingCount(), 1u);
    EXPECT_EQ(adapter.SetupInfo().stormReleaseWeek, 1u + 2u + 2u);   // spin-up 1 + (start 3 - 1) + hold 2
}

TEST(SimRunnerWeatherAdapterEdge, ARejectedListLeavesTheBaseParametersUntouched)
{
    WT::FixedRangeExecutor capped(2);
    WeatherAdapter adapter(WT::MakeTestParams(), WT::TestRegistry(), capped);
    SetupList setup;
    setup.Add(MakeSetParameter("boundary.edge_inflow", 0.0));   // valid
    setup.Add(MakeStormForcing(99999, 0.2, 2));                 // invalid, after it
    EXPECT_FALSE(Drive(adapter, MakeTerrain(), setup, 2, 1).started);
    EXPECT_TRUE(adapter.RunParameters().edgeInflow);
    EXPECT_EQ(adapter.StepsDone(), 0u);
}

TEST(SimRunnerWeatherAdapterEdge, ZeroWeekRunStartsAndRecordsNothing)
{
    WT::FixedRangeExecutor capped(2);
    WeatherAdapter adapter(WT::MakeTestParams(), WT::TestRegistry(), capped);
    const RunResult r = Drive(adapter, MakeTerrain(), SetupList(), 0, 3);
    ASSERT_TRUE(r.started) << r.error;
    EXPECT_EQ(r.trace->WeekCount(), 0u);
    EXPECT_EQ(adapter.StepsDone(), 0u);
}

TEST(SimRunnerWeatherAdapterEdge, NoSpinUpFirstPublishedWeekIsCalendarWeekOne)
{
    WT::FixedRangeExecutor capped(2);
    WeatherAdapter adapter(WT::MakeTestParams(), WT::TestRegistry(), capped);
    const RunResult r = Drive(adapter, MakeTerrain(), SetupList(), 1, 0);
    ASSERT_TRUE(r.started);
    EXPECT_EQ(adapter.CalendarWeekOfPublishedWeek(1), 1u);
    EXPECT_EQ(adapter.SeasonOfPublishedWeek(1), HW::Season::Spring);
}

TEST(SimRunnerWeatherAdapterEdge, ProfileCpuIsFiniteAndNonNegative)
{
    WT::FixedRangeExecutor capped(3);
    WeatherAdapter adapter(WT::MakeTestParams(), WT::TestRegistry(), capped);
    const RunResult r = Drive(adapter, MakeTerrain(), SetupList(), 2, 0);
    ASSERT_TRUE(r.started);
    EXPECT_GE(r.lastProfile.cpuMs, 0.0);
    EXPECT_LT(r.lastProfile.cpuMs, 1.0e6);
    EXPECT_LE(r.lastProfile.rangeCount, 3u);
}

TEST(SimRunnerWeatherAdapterEdge, ASecondStartResetsTheStormAndTheForcings)
{
    WT::FixedRangeExecutor capped(2);
    WeatherAdapter adapter(WT::MakeTestParams(), WT::TestRegistry(), capped);
    const HW::WeatherTerrain terrain = MakeTerrain();
    SetupList storm;
    storm.Add(MakeStormForcing(CellAt(0, 3), 0.25, 5));
    ASSERT_TRUE(Drive(adapter, terrain, storm, 2, 1).started);
    EXPECT_TRUE(adapter.SetupInfo().hasStorm);
    EXPECT_EQ(adapter.Sim().ForcingCount(), 1u);
    ASSERT_TRUE(Drive(adapter, terrain, SetupList(), 0, 1).started);
    EXPECT_FALSE(adapter.SetupInfo().hasStorm);
    EXPECT_EQ(adapter.Sim().ForcingCount(), 0u);
}

// ---- Through the real runner ---------------------------------------------------------------------------------------

namespace
{
    struct RunnerRig
    {
        WT::FixedRangeExecutor capped{4};
        SWT::WeatherStubWorldSource source;
        WeatherAdapter adapter{WT::MakeTestParams(), WT::TestRegistry(), capped};
        CheckRegistry registry;
        BaselineStore baseline;
        RunPlan plan;
        std::vector<std::unique_ptr<Draoi::HexWorld::SimRunner::Testing::ScriptedCheck>> checks;

        RunnerRig() { source.AddWorld("w.coast", MakeTerrain()); }
        void AddAgreementCheck()
        {
            using Draoi::HexWorld::SimRunner::Testing::ScriptedCheck;
            checks.push_back(std::make_unique<ScriptedCheck>("chk.executor_agree", CheckKind::Hard, CheckState::Pass));
            checks.back()->Layer(WeatherLayerId(0)).MinWeeks(1).NeedsComparison();
            registry.Add(*checks.back());
        }
        void AddRun(const char* id, ExecutorKind executor, bool feeds)
        {
            RunSpec r;
            r.id.SetText(id);
            r.world = Dia::Core::StringCRC("w.coast");
            r.weeks = 4;
            r.spinUpWeeks = 3;
            r.executor = executor;
            if (feeds)
            {
                RunFeed f;
                f.check = Dia::Core::StringCRC("chk.executor_agree");
                f.hasComparison = true;
                f.comparisonOf.SetText("reverse");
                r.feeds.Add(f);
            }
            plan.AddRun(r);
        }
    };
}

TEST(SimRunnerWeatherAdapterRunner, ExecutorComparisonRunsThroughSimRunnerAndPasses)
{
    RunnerRig rig;
    rig.AddAgreementCheck();
    rig.AddRun("capped", ExecutorKind::Capped, true);
    rig.AddRun("reverse", ExecutorKind::ReverseOrder7, false);
    RunOptions options;
    options.source = &rig.source;
    options.adapter = &rig.adapter;
    RunReport report;
    const RunOutcome outcome = SimRunner::Run(rig.plan, rig.registry, rig.baseline, options, report);
    ASSERT_TRUE(outcome.executed) << outcome.error.AsCStr();
    EXPECT_EQ(outcome.verdict, Verdict::Pass);
    ASSERT_EQ(report.runs.Size(), 2u);
    EXPECT_EQ(report.runs[0u].error.Length(), 0u) << report.runs[0u].error.AsCStr();
    EXPECT_EQ(report.runs[1u].error.Length(), 0u);
}

TEST(SimRunnerWeatherAdapterRunner, UnknownWorldAndBadSetupAreRunErrorsNotCrashes)
{
    RunnerRig rig;
    rig.AddAgreementCheck();
    rig.AddRun("capped", ExecutorKind::Capped, true);
    rig.AddRun("reverse", ExecutorKind::ReverseOrder7, false);
    rig.plan.runs[1u].world = Dia::Core::StringCRC("w.missing");
    RunOptions options;
    options.source = &rig.source;
    options.adapter = &rig.adapter;
    RunReport report;
    SimRunner::Run(rig.plan, rig.registry, rig.baseline, options, report);
    EXPECT_NE(std::string(report.runs[1u].error.AsCStr()).find("w.missing"), std::string::npos) << report.runs[1u].error.AsCStr();

    RunnerRig bad;
    bad.AddAgreementCheck();
    bad.AddRun("capped", ExecutorKind::Capped, true);
    bad.AddRun("reverse", ExecutorKind::ReverseOrder7, false);
    bad.plan.runs[0u].setup.Add(MakeSetParameter("no.such.key", 1.0));
    RunOptions badOptions;
    badOptions.source = &bad.source;
    badOptions.adapter = &bad.adapter;
    RunReport badReport;
    const RunOutcome badOutcome = SimRunner::Run(bad.plan, bad.registry, bad.baseline, badOptions, badReport);
    ASSERT_TRUE(badOutcome.executed);
    EXPECT_NE(std::string(badReport.runs[0u].error.AsCStr()).find("no.such.key"), std::string::npos) << badReport.runs[0u].error.AsCStr();
    EXPECT_NE(badOutcome.verdict, Verdict::Pass);   // the check was never fed a trace
}

// ---- Storm influence step (the real storm path): seeds the carried anomaly, which then decays on its own -------------------

namespace
{
    float AnomalyAt(const RunResult& r, uint32_t week, uint32_t cell)
    {
        return r.trace->Cell(WeatherLayerId(9), week, cell);   // weather.pressure_anomaly
    }
}

TEST(SimRunnerWeatherAdapterStormInfluence, WithoutACatalogueTheRunFailsToStartAndNamesTheCause)
{
    WT::FixedRangeExecutor capped(4);
    WeatherAdapter adapter(WT::MakeTestParams(), WT::TestRegistry(), capped);
    SetupList storm;
    storm.Add(MakeStormInfluence(CellAt(8, 6), 1.0, 2));
    const RunResult r = Drive(adapter, MakeTerrain(), storm, 4, 5);
    EXPECT_FALSE(r.started);
    EXPECT_NE(r.error.find("influence catalogue"), std::string::npos) << r.error;
}

TEST(SimRunnerWeatherAdapterStormInfluence, SeedsTheAnomalyThenItDecaysAndABareRunHasNone)
{
    WT::FixedRangeExecutor capped(4);
    HW::InfluenceKindCatalogue catalogue;
    ASSERT_TRUE(HW::Testing::BuildFixtureCatalogue(catalogue));
    WeatherAdapter adapter(WT::MakeTestParams(), WT::TestRegistry(), capped);
    adapter.SetInfluenceCatalogue(&catalogue);
    const HW::WeatherTerrain terrain = MakeTerrain();
    const uint32_t centre = CellAt(8, 6);

    SetupList storm;
    storm.Add(MakeStormInfluence(centre, 1.0, 2));
    const RunResult withStorm = Drive(adapter, terrain, storm, 5, 5);
    ASSERT_TRUE(withStorm.started) << withStorm.error;
    ASSERT_TRUE(withStorm.stepped) << withStorm.error;
    const RunResult bare = Drive(adapter, terrain, SetupList(), 5, 5);
    ASSERT_TRUE(bare.started) << bare.error;

    EXPECT_EQ(withStorm.info.stormReleaseWeek, 5u + 0u + 1u);
    EXPECT_FLOAT_EQ(AnomalyAt(bare, 1, centre), 0.0f);
    const float a1 = AnomalyAt(withStorm, 1, centre);
    EXPECT_LT(a1, -0.05f);   // the impulse landed in the first published week (pressure -0.3 at the centre, less the capped weight)
    for (uint32_t w = 2; w <= 4; ++w)
    {
        const float prev = AnomalyAt(withStorm, w - 1, centre), now = AnomalyAt(withStorm, w, centre);
        EXPECT_LT(now, 0.0f) << w;
        EXPECT_GT(now, prev) << "the low weakens each week, x0.7 plus transport (week " << w << ")";
    }
}

TEST(SimRunnerWeatherAdapterStormInfluence, DeterministicAcrossFreshAdaptersAndReuse)
{
    WT::FixedRangeExecutor capped(4);
    HW::InfluenceKindCatalogue catalogue;
    ASSERT_TRUE(HW::Testing::BuildFixtureCatalogue(catalogue));
    const HW::WeatherTerrain terrain = MakeTerrain();
    SetupList storm;
    storm.Add(MakeStormInfluence(CellAt(8, 6), 1.0, 2, 2));

    WeatherAdapter a(WT::MakeTestParams(), WT::TestRegistry(), capped);
    a.SetInfluenceCatalogue(&catalogue);
    const RunResult first = Drive(a, terrain, storm, 6, 5);
    const RunResult reused = Drive(a, terrain, storm, 6, 5);
    WeatherAdapter b(WT::MakeTestParams(), WT::TestRegistry(), capped);
    b.SetInfluenceCatalogue(&catalogue);
    const RunResult fresh = Drive(b, terrain, storm, 6, 5);
    ASSERT_TRUE(first.stepped && reused.stepped && fresh.stepped);
    EXPECT_TRUE(SameTrace(*first.trace, *reused.trace));
    EXPECT_TRUE(SameTrace(*first.trace, *fresh.trace));
}

// ---- Living Weather: genesis storms started by the adapter itself ----------------------------------------------------------

TEST(SimRunnerWeatherAdapterStormGenesis, GenesisStartsStormsWithNoSetupStormAndIsDeterministic)
{
    WT::FixedRangeExecutor capped(4);
    HW::InfluenceKindCatalogue catalogue;
    ASSERT_TRUE(HW::Testing::BuildFixtureCatalogue(catalogue));
    HW::WeatherParameters params = WT::MakeTestParams();
    params.stormGenesisEnabled = true;
    params.stormRateCalm = 3.0f;
    params.stormRateStormy = 3.0f;
    params.stormMinTemperature = 0.0f;
    params.stormMinMoisture = 0.0f;
    params.stormMaxActive = 6;
    params.stormMinSpacing = 3;
    params.stormEdgeMargin = 1;
    params.stormRadius = 3;
    params.stormStrength = 1.0f;
    HW::WeatherTerrain terrain = MakeTerrain();
    terrain.worldSeed = 777u;

    WeatherAdapter on(params, WT::TestRegistry(), capped);
    on.SetInfluenceCatalogue(&catalogue);
    const RunResult withGenesis = Drive(on, terrain, SetupList(), 6, 3);
    ASSERT_TRUE(withGenesis.stepped) << withGenesis.error;

    HW::WeatherParameters off = params;
    off.stormGenesisEnabled = false;
    WeatherAdapter bare(off, WT::TestRegistry(), capped);
    bare.SetInfluenceCatalogue(&catalogue);
    const RunResult none = Drive(bare, terrain, SetupList(), 6, 3);
    ASSERT_TRUE(none.stepped) << none.error;

    float lowest = 0.0f;
    for (uint32_t w = 1; w <= 6; ++w)
        for (uint32_t c = 0; c < kW * kH; ++c) lowest = std::min(lowest, AnomalyAt(withGenesis, w, c));
    EXPECT_LT(lowest, -0.05f) << "genesis should have started at least one low";
    for (uint32_t c = 0; c < kW * kH; ++c) EXPECT_FLOAT_EQ(AnomalyAt(none, 1, c), 0.0f);

    WeatherAdapter again(params, WT::TestRegistry(), capped);
    again.SetInfluenceCatalogue(&catalogue);
    const RunResult repeat = Drive(again, terrain, SetupList(), 6, 3);
    ASSERT_TRUE(repeat.stepped);
    EXPECT_TRUE(SameTrace(*withGenesis.trace, *repeat.trace));
}

TEST(SimRunnerWeatherAdapterStormGenesis, WithoutACatalogueGenesisIsSilentlyOff)
{
    WT::FixedRangeExecutor capped(4);
    HW::WeatherParameters params = WT::MakeTestParams();
    params.stormGenesisEnabled = true;
    WeatherAdapter adapter(params, WT::TestRegistry(), capped);
    const RunResult r = Drive(adapter, MakeTerrain(), SetupList(), 3, 2);
    ASSERT_TRUE(r.stepped) << r.error;
    for (uint32_t c = 0; c < kW * kH; ++c) EXPECT_FLOAT_EQ(AnomalyAt(r, 1, c), 0.0f);
}
