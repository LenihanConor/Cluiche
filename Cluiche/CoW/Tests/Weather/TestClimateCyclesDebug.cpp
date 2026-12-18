// A4 Climate Cycles, pure debug report behind cow.weather.info what:cycles (climate-cycles.md AC 37).
#include <gtest/gtest.h>

#include <DraoiHexWorldWeather/ClimateCycleFile.h>
#include <DraoiHexWorldWeather/ClimateCycles.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>

#include <DiaObservation/Metric/Gauge.h>
#include <DiaObservation/Metric/MetricRegistry.h>
#include <World/Weather/WeatherStage.h>
#include <World/Weather/Debug/WeatherCommands.h>
#include <DiaDebugServer/SimHelpInfo.h>

#include "WeatherParamTestKit.h"

#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <vector>

namespace
{
    using namespace Draoi::HexWorld::Weather;
    namespace WT = Draoi::HexWorld::Weather::Testing;
    using CoW::Weather::CycleChange;
    using CoW::Weather::CycleChangeKind;
    using CoW::Weather::WeatherStage;
    using Dia::Core::StringCRC;
    using Dia::Observation::Log::LogLevel;
    using WeatherParamKit::CountingSource;
    using WeatherParamKit::ParseJson;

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

// ---- stage level: cycle queue entries (Feature 8 row 20, AC 38) and observability (row 22, AC 40) -----------------------
// The fakes (CountingSource, FakeWorldSource, FakeHold, WthLog) are the WeatherParamKit ones the ClimateCyclesStage* tests use; the
// thin rig below only wires them to a stage the same way TestClimateCyclesSpinup.cpp does (its Rig is file-local).

namespace
{
    constexpr uint32_t kSpinUp = 3;

    std::string ReadShipped(const char* rel)
    {
        std::error_code ec;
        std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
        while (!dir.empty())
        {
            const std::filesystem::path candidate = dir / rel;
            if (std::filesystem::is_regular_file(candidate, ec))
            {
                std::ifstream in(candidate, std::ios::binary);
                std::stringstream ss;
                ss << in.rdbuf();
                return ss.str();
            }
            const std::filesystem::path parent = dir.parent_path();
            if (parent == dir) { break; }
            dir = parent;
        }
        ADD_FAILURE() << "not found: " << rel;
        return std::string();
    }
    const std::string& ClimateData()
    {
        static const std::string text = ReadShipped("Cluiche/Assets/CoW/Global/Weather/climate_cycles.json");
        return text;
    }
    const std::string& ClimateSidecar()
    {
        static const std::string text = ReadShipped("Cluiche/Assets/CoW/Global/Weather/climate_cycles.schema.json");
        return text;
    }
    std::string DataWithoutIceAge()
    {
        Json::Value d = ParseJson(ClimateData());
        Json::Value kept(Json::arrayValue);
        kept.append(d["climate_cycles"][0]);
        d["climate_cycles"] = kept;
        return WeatherParamKit::DumpJson(d);
    }
    std::string BadData()
    {
        Json::Value d = ParseJson(ClimateData());
        d["climate_cycles"][0]["period_days"] = 3;   // below the sidecar minimum of 7
        return WeatherParamKit::DumpJson(d);
    }

    CycleChange Chg(CycleChange::Kind kind, const char* id, uint32_t value = 0)
    {
        CycleChange c;
        c.kind = kind;
        c.id = StringCRC(id);
        c.value = value;
        return c;
    }

    struct QRig
    {
        QRig()
            : data(ClimateData()), sidecar(ClimateSidecar())
        {
            auto& l = Dia::Observation::Log::Logger::Instance();
            l.RegisterThreadBuffer();
            l.RegisterSink(&log);
            stage.SetWorldSource(&world);
            stage.SetRegistry(&WT::TestRegistry());
            stage.SetParameters(WT::MakeTestParams());
            stage.SetSpinupWeeks(kSpinUp);
            stage.SetGenerationHold(&hold);
            stage.SetLaunchMode(WeatherStage::LaunchMode::kManual);
            status = stage.LoadClimateCycles(data, sidecar, "climate_cycles.json");
            stage.Start();
            stage.OnWorldComplete(1);
            while (stage.RunNextJob()) {}
            stage.Update();
        }
        ~QRig()
        {
            stage.Stop();
            auto& l = Dia::Observation::Log::Logger::Instance();
            l.FlushSync();
            l.UnregisterSink(&log);
            l.UnregisterThreadBuffer();
        }
        void Step(uint64_t day)
        {
            stage.Capture(static_cast<Dia::DeferredStep::StepKey>(day));
            stage.Run(exec);
            stage.Commit();
        }
        const WeatherParamKit::WthLog& Log()
        {
            Dia::Observation::Log::Logger::Instance().FlushSync();
            return log;
        }
        std::vector<float> Committed() const
        {
            std::vector<float> v;
            const WeatherSimulation* sim = stage.CommittedSim();
            if (sim == nullptr) { return v; }
            const auto& off = sim->GetCommittedClimateTemperatureOffset();
            for (uint32_t i = 0; i < off.Size(); ++i) { v.push_back(off[i]); }
            return v;
        }
        ClimatePhaseState State(uint32_t i) const { return stage.GetClimate().GetPhaseState(i); }

        CountingSource data;
        CountingSource sidecar;
        WeatherParamKit::FakeWorldSource world;
        WeatherParamKit::FakeHold hold;
        WeatherParamKit::WthLog log;
        WeatherStage stage;
        Dia::ParallelExecutor::SerialExecutor exec;
        ClimateCycleLoadStatus status = ClimateCycleLoadStatus::Missing;
    };

    // A direct ClimateCycles over the same file, terrain and warm start; `mutate` plays the change; the latched temperature
    // offsets at `day`.
    std::vector<float> Twin(const std::function<void(ClimateCycles&)>& mutate, uint64_t day)
    {
        ClimateCycleSet set;
        ClimateCycleError err;
        EXPECT_TRUE(LoadClimateCycles(ParseJson(ClimateData()), ParseJson(ClimateSidecar()), "climate_cycles.json", set, err));
        WeatherTerrain terrain;
        CoW::WorldStep::WorldView view;
        WeatherParamKit::FakeWorldSource().GetWorld(view, terrain);
        ClimateCycles cycles;
        EXPECT_TRUE(cycles.Initialise(set, terrain, ClimateStartSpec(), 0, nullptr));
        if (mutate) { mutate(cycles); }
        ClimateOffsets out;
        out.Resize(cycles.GetCellCount());
        cycles.Evaluate(day, out);
        std::vector<float> v;
        for (uint32_t i = 0; i < out.tempOffset.Size(); ++i) { v.push_back(out.tempOffset[i]); }
        return v;
    }

    void ExpectSame(const std::vector<float>& expected, const std::vector<float>& actual, const char* what)
    {
        ASSERT_EQ(expected.size(), actual.size()) << what;
        for (size_t i = 0; i < expected.size(); ++i) { EXPECT_EQ(expected[i], actual[i]) << what << " cell " << i; }
    }
}

TEST(ClimateCyclesQueue, EnableAndDisableApplyAtTheNextCaptureAndChangeTheLatchedOffsets)
{
    QRig rig;
    ASSERT_EQ(ClimateCycleLoadStatus::Loaded, rig.status);
    rig.Step(0);
    ASSERT_TRUE(rig.stage.QueueCycleChange(Chg(CycleChange::Kind::Disable, "oscillation_4y")));
    EXPECT_EQ(1u, rig.stage.QueueCount());
    EXPECT_TRUE(rig.State(0).enabled) << "applied at Capture, not at the call";
    rig.Step(100);
    EXPECT_EQ(0u, rig.stage.QueueCount());
    EXPECT_FALSE(rig.State(0).enabled);
    ExpectSame(Twin([](ClimateCycles& c) { c.SetEnabled(StringCRC("oscillation_4y"), false); }, 100), rig.Committed(), "disabled");
    EXPECT_NE(Twin(nullptr, 100), rig.Committed());

    ASSERT_TRUE(rig.stage.QueueCycleChange(Chg(CycleChange::Kind::Enable, "oscillation_4y")));
    rig.Step(107);
    EXPECT_TRUE(rig.State(0).enabled);
    ExpectSame(Twin(nullptr, 107), rig.Committed(), "re-enabled");
}

TEST(ClimateCyclesQueue, PinAndUnpinApplyAtTheNextCaptureAndChangeTheLatchedOffsets)
{
    QRig rig;
    rig.Step(0);
    ASSERT_TRUE(rig.stage.QueueCycleChange(Chg(CycleChange::Kind::Pin, "oscillation_4y", 364)));
    rig.Step(7);
    EXPECT_TRUE(rig.State(0).pinned);
    EXPECT_EQ(364u, rig.State(0).pinnedPhaseDays);
    ExpectSame(Twin([](ClimateCycles& c) { c.Pin(StringCRC("oscillation_4y"), 364); }, 7), rig.Committed(), "pinned");
    rig.Step(700);   // a pinned cycle does not move with the day
    ExpectSame(Twin([](ClimateCycles& c) { c.Pin(StringCRC("oscillation_4y"), 364); }, 700), rig.Committed(), "pinned, later day");

    ASSERT_TRUE(rig.stage.QueueCycleChange(Chg(CycleChange::Kind::Unpin, "oscillation_4y")));
    rig.Step(707);
    EXPECT_FALSE(rig.State(0).pinned);
    ExpectSame(Twin(nullptr, 707), rig.Committed(), "unpinned");
}

TEST(ClimateCyclesQueue, StartSetsThePhaseDaysReducedModuloThePeriod)
{
    QRig rig;
    rig.Step(0);
    ASSERT_TRUE(rig.stage.QueueCycleChange(Chg(CycleChange::Kind::Start, "oscillation_4y", 100)));
    rig.Step(7);
    EXPECT_EQ(100u, rig.State(0).phaseDays);
    const auto start100 = [](ClimateCycles& c) {
        ClimatePhaseState s = c.GetPhaseState(0);
        s.phaseDays = 100;
        c.RestorePhaseState(s);
    };
    ExpectSame(Twin(start100, 7), rig.Committed(), "start 100");
    EXPECT_NE(Twin(nullptr, 7), rig.Committed());

    // 1456 is the period of oscillation_4y: 1456 + 100 reduces to 100, with one Warning at the call.
    ASSERT_TRUE(rig.stage.QueueCycleChange(Chg(CycleChange::Kind::Start, "oscillation_4y", 1456 + 100)));
    EXPECT_EQ(1u, rig.Log().Count(LogLevel::kWarning, "reduced"));
    rig.Step(14);
    EXPECT_EQ(100u, rig.State(0).phaseDays);
    ExpectSame(Twin(start100, 14), rig.Committed(), "start reduced");
}

TEST(ClimateCyclesQueue, AChangeQueuedWhileAStepIsInFlightAppliesAtTheNextCaptureNeverMidRun)
{
    QRig rig;
    rig.Step(0);
    rig.stage.Capture(static_cast<Dia::DeferredStep::StepKey>(7));
    ASSERT_TRUE(rig.stage.QueueCycleChange(Chg(CycleChange::Kind::Disable, "oscillation_4y")));
    rig.stage.Run(rig.exec);
    EXPECT_TRUE(rig.State(0).enabled) << "Run does not drain the queue";
    EXPECT_EQ(1u, rig.stage.QueueCount());
    rig.stage.Commit();
    EXPECT_TRUE(rig.State(0).enabled);
    ExpectSame(Twin(nullptr, 7), rig.Committed(), "the running step latched the old cycle state");
    rig.Step(14);   // the next Capture applies it
    EXPECT_FALSE(rig.State(0).enabled);
    ExpectSame(Twin([](ClimateCycles& c) { c.SetEnabled(StringCRC("oscillation_4y"), false); }, 14), rig.Committed(), "next step");
}

TEST(ClimateCyclesQueue, AnUnknownIdOrNoLoadedCyclesReturnsFalseAndQueuesNothing)
{
    {
        QRig rig;
        rig.Step(0);
        EXPECT_FALSE(rig.stage.QueueCycleChange(Chg(CycleChange::Kind::Disable, "no_such_cycle")));
        EXPECT_FALSE(rig.stage.QueueCycleChange(Chg(CycleChange::Kind::Start, "no_such_cycle", 5)));
        EXPECT_EQ(0u, rig.stage.QueueCount());
        EXPECT_GE(rig.Log().Count(LogLevel::kWarning, "no_such_cycle"), 2u);
    }
    {
        QRig rig;
        rig.data.fail = true;   // the file is missing: no cycles
        ASSERT_EQ(ClimateCycleLoadStatus::Missing, rig.stage.LoadClimateCycles(rig.data, rig.sidecar, "climate_cycles.json"));
        EXPECT_FALSE(rig.stage.QueueCycleChange(Chg(CycleChange::Kind::Enable, "oscillation_4y")));
        EXPECT_EQ(0u, rig.stage.QueueCount());
    }
}

TEST(ClimateCyclesQueue, AFullQueueRefusesACycleChangeLikeTheOtherKinds)
{
    QRig rig;
    rig.Step(0);
    for (uint32_t i = 0; i < 128; ++i) { ASSERT_TRUE(rig.stage.QueueClearWindOverrides()) << i; }
    EXPECT_FALSE(rig.stage.QueueCycleChange(Chg(CycleChange::Kind::Disable, "oscillation_4y")));
    EXPECT_EQ(128u, rig.stage.QueueCount());
}

TEST(ClimateCyclesQueue, AFailedReloadKeepsTheRuntimeChangesAndAGoodReloadResetsThemToTheStartSpec)
{
    QRig rig;
    rig.Step(0);
    ASSERT_TRUE(rig.stage.QueueCycleChange(Chg(CycleChange::Kind::Disable, "oscillation_4y")));
    rig.Step(7);
    ASSERT_FALSE(rig.State(0).enabled);

    rig.data.text = BadData();
    ASSERT_TRUE(rig.stage.QueueReloadClimateCycles());
    rig.Step(14);
    EXPECT_FALSE(rig.State(0).enabled) << "a failed reload keeps the previous set and its runtime state";
    EXPECT_EQ(2u, rig.stage.ClimateCycleCount());

    rig.data.text = ClimateData();   // a good reload re-initialises the cycles from the start spec (row 12a)
    ASSERT_TRUE(rig.stage.QueueReloadClimateCycles());
    rig.Step(21);
    EXPECT_TRUE(rig.State(0).enabled);
    ExpectSame(Twin(nullptr, 21), rig.Committed(), "after the good reload");
}

// ---- observability (row 22, AC 40) --------------------------------------------------------------------------------------

namespace
{
    Dia::Observation::Metric::Gauge* CycleGauge(const char* id)
    {
        char name[96];
        std::snprintf(name, sizeof(name), "cow.weather.cycle.%s.wave", id);
        return Dia::Observation::Metric::MetricRegistry::Instance().FindGauge(StringCRC(name));
    }
}

TEST(ClimateCyclesObs, OneWaveGaugePerCycleIsRegisteredWithInfoAfterTheLoad)
{
    QRig rig;
    ASSERT_EQ(ClimateCycleLoadStatus::Loaded, rig.status);
    ASSERT_NE(nullptr, CycleGauge("oscillation_4y"));
    ASSERT_NE(nullptr, CycleGauge("ice_age_40y"));
    auto& registry = Dia::Observation::Metric::MetricRegistry::Instance();
    const Dia::Observation::Metric::MetricInfo* info = registry.GetInfo(StringCRC("cow.weather.cycle.oscillation_4y.wave"));
    ASSERT_NE(nullptr, info);
    EXPECT_NE('\0', info->label[0]);
    EXPECT_NE('\0', info->unit[0]);
}

TEST(ClimateCyclesObs, TheGaugeIsWrittenOncePerCaptureWithTheWaveAtTheCaptureDay)
{
    QRig rig;
    ClimateCycleSet set;
    ClimateCycleError err;
    ASSERT_TRUE(LoadClimateCycles(ParseJson(ClimateData()), ParseJson(ClimateSidecar()), "climate_cycles.json", set, err));
    rig.Step(100);
    ASSERT_NE(nullptr, CycleGauge("oscillation_4y"));
    ASSERT_NE(nullptr, CycleGauge("ice_age_40y"));
    EXPECT_EQ(WaveAt(set.cycles[0u], 100), CycleGauge("oscillation_4y")->Value());
    EXPECT_EQ(WaveAt(set.cycles[1u], 100), CycleGauge("ice_age_40y")->Value());
    EXPECT_EQ(rig.stage.GetClimate().WaveAt(0, 100), CycleGauge("oscillation_4y")->Value());
    const double first = CycleGauge("oscillation_4y")->Value();
    rig.Step(500);
    EXPECT_EQ(WaveAt(set.cycles[0u], 500), CycleGauge("oscillation_4y")->Value());
    EXPECT_NE(first, CycleGauge("oscillation_4y")->Value());
}

TEST(ClimateCyclesObs, AReloadThatRemovesACycleUnregistersItsGauge)
{
    QRig rig;
    rig.Step(0);
    ASSERT_NE(nullptr, CycleGauge("ice_age_40y"));
    rig.data.text = DataWithoutIceAge();
    ASSERT_TRUE(rig.stage.QueueReloadClimateCycles());
    EXPECT_NE(nullptr, CycleGauge("ice_age_40y")) << "applied at Capture, not at the call";
    rig.Step(7);
    EXPECT_EQ(1u, rig.stage.ClimateCycleCount());
    EXPECT_EQ(nullptr, CycleGauge("ice_age_40y")) << "a removed cycle leaves no stale gauge";
    ASSERT_NE(nullptr, CycleGauge("oscillation_4y"));
    EXPECT_EQ(rig.stage.GetClimate().WaveAt(0, 7), CycleGauge("oscillation_4y")->Value());
}

TEST(ClimateCyclesObs, AFailedReloadKeepsTheGaugesAndABadFirstLoadRegistersNone)
{
    {
        QRig rig;
        rig.Step(0);
        rig.data.text = BadData();
        ASSERT_TRUE(rig.stage.QueueReloadClimateCycles());
        rig.Step(7);
        EXPECT_NE(nullptr, CycleGauge("oscillation_4y"));
        EXPECT_NE(nullptr, CycleGauge("ice_age_40y"));
    }
    EXPECT_EQ(nullptr, CycleGauge("oscillation_4y")) << "the stage unregisters its gauges when it is destroyed";
    {
        QRig rig;
        rig.data.text = BadData();
        EXPECT_EQ(ClimateCycleLoadStatus::Invalid, rig.stage.LoadClimateCycles(rig.data, rig.sidecar, "climate_cycles.json"));
        EXPECT_EQ(nullptr, CycleGauge("oscillation_4y"));
        EXPECT_EQ(nullptr, CycleGauge("ice_age_40y"));
    }
}

TEST(ClimateCyclesObs, LoadReloadAndEachRuntimeChangeLogOneInfo)
{
    QRig rig;
    rig.Step(0);
    EXPECT_EQ(1u, rig.Log().Count(LogLevel::kInfo, "climate cycles loaded"));
    ASSERT_TRUE(rig.stage.QueueReloadClimateCycles());
    rig.Step(7);
    EXPECT_EQ(1u, rig.Log().Count(LogLevel::kInfo, "climate cycles reloaded"));

    ASSERT_TRUE(rig.stage.QueueCycleChange(Chg(CycleChange::Kind::Disable, "oscillation_4y")));
    ASSERT_TRUE(rig.stage.QueueCycleChange(Chg(CycleChange::Kind::Enable, "oscillation_4y")));
    ASSERT_TRUE(rig.stage.QueueCycleChange(Chg(CycleChange::Kind::Pin, "oscillation_4y", 10)));
    ASSERT_TRUE(rig.stage.QueueCycleChange(Chg(CycleChange::Kind::Unpin, "oscillation_4y")));
    ASSERT_TRUE(rig.stage.QueueCycleChange(Chg(CycleChange::Kind::Start, "oscillation_4y", 20)));
    EXPECT_EQ(0u, rig.Log().Count(LogLevel::kInfo, "climate cycle 'oscillation_4y'")) << "nothing logs until the Capture applies it";
    rig.Step(14);
    EXPECT_EQ(1u, rig.Log().Count(LogLevel::kInfo, "' disabled"));
    EXPECT_EQ(1u, rig.Log().Count(LogLevel::kInfo, "' enabled"));
    EXPECT_EQ(1u, rig.Log().Count(LogLevel::kInfo, "' pinned"));
    EXPECT_EQ(1u, rig.Log().Count(LogLevel::kInfo, "' unpinned"));
    EXPECT_EQ(1u, rig.Log().Count(LogLevel::kInfo, "' start set"));
    EXPECT_EQ(5u, rig.Log().Count(LogLevel::kInfo, "climate cycle 'oscillation_4y'"));
}

TEST(ClimateCyclesObs, AChangeForACycleAReloadRemovedLogsOneWarningAtApplyAndNoInfo)
{
    QRig rig;
    rig.Step(0);
    rig.data.text = DataWithoutIceAge();
    ASSERT_TRUE(rig.stage.QueueReloadClimateCycles());
    ASSERT_TRUE(rig.stage.QueueCycleChange(Chg(CycleChange::Kind::Disable, "ice_age_40y")));   // valid when queued
    rig.Step(7);   // the reload applies first and takes the cycle away
    EXPECT_EQ(0u, rig.Log().Count(LogLevel::kInfo, "' disabled"));
    EXPECT_EQ(1u, rig.Log().Count(LogLevel::kWarning, "not applied: no such active cycle"));
    EXPECT_EQ(1u, rig.stage.GetClimate().GetCycleCount());
    EXPECT_TRUE(rig.State(0).enabled);
}

// ---- command level: params action:cycle, reload target:cycles, info what:cycles (row 24a, AC 13a, F8 AC 37 and 38) ------------

namespace
{
    using CoW::WeatherDebug::WeatherCommands;

    Json::Value Args(const char* json) { return ParseJson(json); }

    // A QRig with the weather command layer over its stage (the same handlers the registered names call).
    struct CmdRig : QRig
    {
        CmdRig() : cmds(stage) {}
        WeatherCommands cmds;
    };

    // Records what is registered and keeps the handlers, so the registered names can be called and their help read.
    class RecordingHost : public CoW::Debug::ISimCommandHost
    {
    public:
        struct Entry
        {
            std::string name;
            std::string description;
            std::vector<std::string> params;
            Handler handler;
        };
        bool RegisterQuery(const StringCRC& name, const Dia::DebugServer::SimHelpInfo& help, Handler handler) override { return Add(name, help, handler); }
        bool RegisterCommand(const StringCRC& name, const Dia::DebugServer::SimHelpInfo& help, Handler handler) override { return Add(name, help, handler); }
        bool Unregister(const StringCRC& name, CoW::Debug::EntryKind) override
        {
            for (size_t i = 0; i < live.size(); ++i) { if (live[i].name == name.AsChar()) { live.erase(live.begin() + static_cast<long>(i)); return true; } }
            return false;
        }
        const Entry* Find(const char* name) const { for (const Entry& e : live) { if (e.name == name) { return &e; } } return nullptr; }
        std::vector<Entry> live;

    private:
        bool Add(const StringCRC& name, const Dia::DebugServer::SimHelpInfo& help, Handler handler)
        {
            Entry e;
            e.name = name.AsChar();
            e.description = help.meta.description != nullptr ? help.meta.description : "";
            for (unsigned i = 0; i < help.meta.paramCount; ++i) { e.params.push_back(help.meta.params[i].name); }
            e.handler = handler;
            live.push_back(e);
            return true;
        }
    };

    bool HasParam(const RecordingHost::Entry& e, const char* name)
    {
        for (const std::string& p : e.params) { if (p == name) { return true; } }
        return false;
    }
}

TEST(ClimateCyclesCmdParams, EnableAndDisableQueueAndApplyAtTheNextCapture)
{
    CmdRig rig;
    rig.Step(0);
    const Json::Value r = rig.cmds.Params(Args(R"({"action":"cycle","id":"oscillation_4y","enabled":false})"));
    ASSERT_TRUE(r["success"].asBool()) << WeatherParamKit::DumpJson(r);
    EXPECT_TRUE(r["queued"].asBool());
    EXPECT_NE(std::string::npos, r["message"].asString().find("next Capture"));
    EXPECT_EQ(1u, rig.stage.QueueCount());
    EXPECT_TRUE(rig.State(0).enabled) << "queued, not applied at the call";
    rig.Step(100);
    EXPECT_FALSE(rig.State(0).enabled);
    ExpectSame(Twin([](ClimateCycles& c) { c.SetEnabled(StringCRC("oscillation_4y"), false); }, 100), rig.Committed(), "disabled");

    ASSERT_TRUE(rig.cmds.Params(Args(R"({"action":"cycle","id":"oscillation_4y","enabled":true})"))["success"].asBool());
    rig.Step(107);
    EXPECT_TRUE(rig.State(0).enabled);
    ExpectSame(Twin(nullptr, 107), rig.Committed(), "re-enabled");
}

TEST(ClimateCyclesCmdParams, PinAndUnpinApplyAtTheNextCapture)
{
    CmdRig rig;
    rig.Step(0);
    ASSERT_TRUE(rig.cmds.Params(Args(R"({"action":"cycle","id":"oscillation_4y","pin":364})"))["success"].asBool());
    EXPECT_FALSE(rig.State(0).pinned);
    rig.Step(7);
    EXPECT_TRUE(rig.State(0).pinned);
    EXPECT_EQ(364u, rig.State(0).pinnedPhaseDays);
    ExpectSame(Twin([](ClimateCycles& c) { c.Pin(StringCRC("oscillation_4y"), 364); }, 7), rig.Committed(), "pinned");

    ASSERT_TRUE(rig.cmds.Params(Args(R"({"action":"cycle","id":"oscillation_4y","unpin":true})"))["success"].asBool());
    rig.Step(14);
    EXPECT_FALSE(rig.State(0).pinned);
    ExpectSame(Twin(nullptr, 14), rig.Committed(), "unpinned");
}

TEST(ClimateCyclesCmdParams, StartSetsThePhaseDaysAtTheNextCapture)
{
    CmdRig rig;
    rig.Step(0);
    ASSERT_TRUE(rig.cmds.Params(Args(R"({"action":"cycle","id":"oscillation_4y","start":100})"))["success"].asBool());
    EXPECT_EQ(0u, rig.State(0).phaseDays);
    rig.Step(7);
    EXPECT_EQ(100u, rig.State(0).phaseDays);
    ExpectSame(Twin([](ClimateCycles& c) { ClimatePhaseState s = c.GetPhaseState(0); s.phaseDays = 100; c.RestorePhaseState(s); }, 7),
               rig.Committed(), "start 100");
}

TEST(ClimateCyclesCmdParams, AnUnknownIdIsAnErrorNamingTheIdAndQueuesNothing)
{
    CmdRig rig;
    rig.Step(0);
    const Json::Value r = rig.cmds.Params(Args(R"({"action":"cycle","id":"no_such_cycle","enabled":false})"));
    EXPECT_FALSE(r["success"].asBool());
    EXPECT_EQ("id", r["field"].asString());
    EXPECT_NE(std::string::npos, r["error"].asString().find("no_such_cycle")) << WeatherParamKit::DumpJson(r);
    EXPECT_EQ(0u, rig.stage.QueueCount());
}

TEST(ClimateCyclesCmdParams, BadArgumentsNameTheFieldAndQueueNothing)
{
    CmdRig rig;
    rig.Step(0);
    const Json::Value none = rig.cmds.Params(Args(R"({"action":"cycle","id":"oscillation_4y"})"));
    EXPECT_FALSE(none["success"].asBool());
    const Json::Value two = rig.cmds.Params(Args(R"({"action":"cycle","id":"oscillation_4y","enabled":true,"pin":5})"));
    EXPECT_FALSE(two["success"].asBool());
    const Json::Value neg = rig.cmds.Params(Args(R"({"action":"cycle","id":"oscillation_4y","pin":-5})"));
    EXPECT_FALSE(neg["success"].asBool());
    EXPECT_EQ("pin", neg["field"].asString());
    const Json::Value noId = rig.cmds.Params(Args(R"({"action":"cycle","enabled":true})"));
    EXPECT_FALSE(noId["success"].asBool());
    EXPECT_EQ("id", noId["field"].asString());
    EXPECT_EQ(0u, rig.stage.QueueCount());
}

TEST(ClimateCyclesCmdParams, TheReplyCarriesEffectiveDayAndVisibleDayFromTheDayProvider)
{
    CmdRig rig;
    rig.Step(0);
    rig.cmds.SetDayProvider([]() { CoW::Debug::ParamDayInfo d; d.effectiveDay = 42; d.deferLag = 3; return d; });
    const Json::Value r = rig.cmds.Params(Args(R"({"action":"cycle","id":"oscillation_4y","enabled":false})"));
    ASSERT_TRUE(r["success"].asBool());
    EXPECT_EQ(42u, r["effectiveDay"].asUInt());
    EXPECT_EQ(45u, r["visibleDay"].asUInt());

    rig.cmds.SetDayProvider([]() { CoW::Debug::ParamDayInfo d; d.effectiveDay = 42; d.deferLag = 0; return d; });
    const Json::Value flat = rig.cmds.Params(Args(R"({"action":"cycle","id":"oscillation_4y","enabled":true})"));
    EXPECT_EQ(42u, flat["effectiveDay"].asUInt());
    EXPECT_FALSE(flat.isMember("visibleDay")) << "no defer lag: visibleDay is omitted, like the set reply";
}

TEST(ClimateCyclesCmdReload, TargetCyclesQueuesAClimateReloadThatLatchesAtTheNextCapture)
{
    CmdRig rig;
    rig.Step(0);
    ASSERT_EQ(2u, rig.stage.ClimateCycleCount());
    rig.data.text = DataWithoutIceAge();
    const Json::Value r = rig.cmds.Params(Args(R"({"action":"reload","target":"cycles"})"));
    ASSERT_TRUE(r["success"].asBool()) << WeatherParamKit::DumpJson(r);
    EXPECT_TRUE(r["queued"].asBool());
    EXPECT_NE(std::string::npos, r["message"].asString().find("next Capture"));
    EXPECT_EQ(1u, rig.stage.QueueCount());
    EXPECT_EQ(2u, rig.stage.ClimateCycleCount()) << "applied at Capture, not at the call";
    rig.Step(7);
    EXPECT_EQ(1u, rig.stage.ClimateCycleCount());
    EXPECT_EQ(0u, rig.stage.QueueCount());
}

TEST(ClimateCyclesCmdReload, TargetParamsIsTheSameAsNoTargetAndNeverTouchesTheCycles)
{
    CmdRig rig;
    rig.Step(0);
    rig.data.text = DataWithoutIceAge();
    const Json::Value plain = rig.cmds.Params(Args(R"({"action":"reload"})"));
    const Json::Value named = rig.cmds.Params(Args(R"({"action":"reload","target":"params"})"));
    EXPECT_EQ(WeatherParamKit::DumpJson(plain), WeatherParamKit::DumpJson(named));
    EXPECT_FALSE(plain.isMember("target"));
    EXPECT_EQ(2u, rig.stage.ClimateCycleCount());
}

TEST(ClimateCyclesCmdReload, AnInvalidTargetIsAnErrorNamingItAndQueuesNothing)
{
    CmdRig rig;
    rig.Step(0);
    const Json::Value bad = rig.cmds.Params(Args(R"({"action":"reload","target":"bogus"})"));
    EXPECT_FALSE(bad["success"].asBool());
    EXPECT_EQ("target", bad["field"].asString());
    EXPECT_NE(std::string::npos, bad["error"].asString().find("bogus")) << WeatherParamKit::DumpJson(bad);
    const Json::Value notString = rig.cmds.Params(Args(R"({"action":"reload","target":5})"));
    EXPECT_FALSE(notString["success"].asBool());
    EXPECT_EQ("target", notString["field"].asString());
    EXPECT_EQ(0u, rig.stage.QueueCount());
}

TEST(ClimateCyclesCmdInfo, DefaultDayIsTheLatestCaptureAndEqualsPhaseAtAndWaveAt)
{
    CmdRig rig;
    rig.Step(100);
    const Json::Value r = rig.cmds.Info(Args(R"({"what":"cycles"})"));
    ASSERT_TRUE(r["success"].asBool()) << WeatherParamKit::DumpJson(r);
    EXPECT_EQ(100u, r["day"].asUInt());
    const Json::Value& rows = r["cycles"];
    ASSERT_EQ(2u, rows.size());
    const ClimateCycles& c = rig.stage.GetClimate();
    for (uint32_t i = 0; i < 2; ++i)
    {
        EXPECT_EQ(std::string(c.GetIdText(i)), rows[i]["id"].asString());
        EXPECT_EQ(c.PhaseAt(i, 100), rows[i]["u"].asDouble());
        EXPECT_EQ(c.WaveAt(i, 100), rows[i]["wave"].asDouble());
        EXPECT_EQ(c.GetPeriodDays(i), rows[i]["periodDays"].asUInt());
        EXPECT_TRUE(rows[i]["enabled"].asBool());
        EXPECT_FALSE(rows[i]["pinned"].asBool());
    }
    EXPECT_FALSE(r["hasCell"].asBool());
    EXPECT_FALSE(r.isMember("coldness"));
    const CycleReport direct = BuildCycleReport(c, 100, -1);
    EXPECT_EQ(direct.totalTemperature, r["totals"]["temperature"].asFloat());
    EXPECT_EQ(direct.rows[0u].temperature, rows[0u]["temperature"].asFloat());
}

TEST(ClimateCyclesCmdInfo, ADayScrubsToThatDayWhateverTheCurrentDay)
{
    CmdRig rig;
    rig.Step(100);
    const ClimateCycles& c = rig.stage.GetClimate();
    const uint32_t days[] = { 0, 5000, 90000 };
    for (uint32_t day : days)
    {
        char json[64];
        std::snprintf(json, sizeof(json), "{\"what\":\"cycles\",\"day\":%u}", day);
        const Json::Value r = rig.cmds.Info(Args(json));
        ASSERT_TRUE(r["success"].asBool()) << day;
        EXPECT_EQ(day, r["day"].asUInt());
        for (uint32_t i = 0; i < 2; ++i)
        {
            EXPECT_EQ(c.PhaseAt(i, day), r["cycles"][i]["u"].asDouble()) << day;
            EXPECT_EQ(c.WaveAt(i, day), r["cycles"][i]["wave"].asDouble()) << day;
        }
    }
    EXPECT_EQ(0u, rig.stage.QueueCount()) << "a query queues nothing";
}

TEST(ClimateCyclesCmdInfo, ACellAddsItsWeightedContributionsAndColdness)
{
    CmdRig rig;
    rig.Step(100);
    const ClimateCycles& c = rig.stage.GetClimate();
    const Json::Value r = rig.cmds.Info(Args(R"({"what":"cycles","day":900,"cell":5})"));
    ASSERT_TRUE(r["success"].asBool()) << WeatherParamKit::DumpJson(r);
    EXPECT_TRUE(r["hasCell"].asBool());
    EXPECT_EQ(5u, r["cell"].asUInt());
    EXPECT_EQ(c.Coldness(5, 900), r["coldness"].asFloat());
    const CycleReport direct = BuildCycleReport(c, 900, 5);
    EXPECT_EQ(direct.totalTemperature, r["totals"]["temperature"].asFloat());
    EXPECT_EQ(direct.rows[1u].temperature, r["cycles"][1u]["temperature"].asFloat());
    const Json::Value global = rig.cmds.Info(Args(R"({"what":"cycles","day":900})"));
    EXPECT_NE(global["cycles"][1u]["temperature"].asFloat(), r["cycles"][1u]["temperature"].asFloat());
}

TEST(ClimateCyclesCmdInfo, ReflectsAPinAfterTheCaptureThatAppliedIt)
{
    CmdRig rig;
    rig.Step(0);
    ASSERT_TRUE(rig.cmds.Params(Args(R"({"action":"cycle","id":"oscillation_4y","pin":364})"))["success"].asBool());
    EXPECT_FALSE(rig.cmds.Info(Args(R"({"what":"cycles"})"))["cycles"][0u]["pinned"].asBool());
    rig.Step(7);
    const Json::Value r = rig.cmds.Info(Args(R"({"what":"cycles","day":50000})"));
    EXPECT_TRUE(r["cycles"][0u]["pinned"].asBool());
    EXPECT_EQ(rig.stage.GetClimate().PhaseAt(0, 50000), r["cycles"][0u]["u"].asDouble());
}

TEST(ClimateCyclesCmdInfo, BadArgumentsNameTheField)
{
    CmdRig rig;
    rig.Step(0);
    const Json::Value badCell = rig.cmds.Info(Args(R"({"what":"cycles","cell":100000})"));
    EXPECT_FALSE(badCell["success"].asBool());
    EXPECT_EQ("cell", badCell["field"].asString());
    const Json::Value badDay = rig.cmds.Info(Args(R"({"what":"cycles","day":"soon"})"));
    EXPECT_FALSE(badDay["success"].asBool());
    EXPECT_EQ("day", badDay["field"].asString());
}

TEST(ClimateCyclesCmdInfo, NoCyclesLoadedIsAnEmptyListNotAnError)
{
    WeatherStage bare;   // never loaded a cycle file
    WeatherCommands cmds(bare);
    const Json::Value r = cmds.Info(Args(R"({"what":"cycles"})"));
    ASSERT_TRUE(r["success"].asBool()) << WeatherParamKit::DumpJson(r);
    ASSERT_TRUE(r.isMember("cycles"));
    EXPECT_TRUE(r["cycles"].isArray());
    EXPECT_EQ(0u, r["cycles"].size());
    EXPECT_FALSE(r["hasCell"].asBool());
}

TEST(ClimateCyclesCmdRegistration, NamesAreUnchangedAndTheHelpMentionsTheNewActions)
{
    CmdRig rig;
    RecordingHost host;
    ASSERT_TRUE(rig.cmds.Register(host));
    EXPECT_EQ(9u, host.live.size()) << "no new names";
    for (const auto& e : host.live) { EXPECT_FALSE(e.description.empty()) << e.name; }

    const RecordingHost::Entry* params = host.Find("cow.weather.params");
    const RecordingHost::Entry* info = host.Find("cow.weather.info");
    ASSERT_NE(nullptr, params);
    ASSERT_NE(nullptr, info);
    EXPECT_NE(std::string::npos, params->description.find("cycle"));
    EXPECT_NE(std::string::npos, params->description.find("cycles"));
    EXPECT_NE(std::string::npos, info->description.find("cycles"));
    for (const char* p : { "target", "id", "enabled", "pin", "unpin", "start" }) { EXPECT_TRUE(HasParam(*params, p)) << p; }
    for (const char* p : { "what", "day", "cell" }) { EXPECT_TRUE(HasParam(*info, p)) << p; }

    rig.Step(0);   // the registered names reach the real handlers
    EXPECT_TRUE(params->handler(Args(R"({"action":"cycle","id":"ice_age_40y","enabled":false})"))["success"].asBool());
    EXPECT_EQ(2u, info->handler(Args(R"({"what":"cycles"})"))["cycles"].size());
    rig.cmds.Unregister();
}
