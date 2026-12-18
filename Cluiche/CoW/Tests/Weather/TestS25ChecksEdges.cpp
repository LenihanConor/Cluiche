// Weather testbed checks, exhaustive edge pass (Feature 2, plan row 22): non-finite data, single-cell bands, absent
// regions and the season-week boundaries. Whole-registry sweeps are registry-driven: a newly registered check is covered
// the moment it has a pass and a fail row. The per-test boundaries that already have tests live in TestS25ChecksT1..T9.cpp.
#include <gtest/gtest.h>

#include <Testbeds/WeatherTestbed/Testing/WeatherScriptedTrace.h>
#include <Testbeds/WeatherTestbed/WeatherTestbedChecksT8.h>
#include <Testbeds/WeatherTestbed/WeatherTestbedReopen.h>
#include <Testbeds/WeatherTestbed/WeatherTestbedWeatherChecks.h>

#include <DraoiHexWorldSimRunner/CheckGuards.h>
#include <DraoiHexWorldSimRunner/Testing/CheckHarness.h>

#include "WeatherCheckRows.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace
{
using namespace CoW::WeatherTestbed;
using namespace CoW::WeatherTestbed::Testing;
namespace SR = Draoi::HexWorld::SimRunner;
using SR::CheckKind;
using SR::CheckResult;
using SR::CheckState;
using SR::ICheck;
using SR::Testing::CheckRow;
using Trace = WeatherScriptedTrace;

constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();

std::vector<CheckRow> AllRows()
{
    std::vector<CheckRow> rows;
    for (auto fn : {&RowsT1, &RowsT2, &RowsT3, &RowsT4, &RowsT5, &RowsT6, &RowsT7, &RowsT8, &RowsT9})
    {
        std::vector<CheckRow> part = fn();
        for (CheckRow& r : part) rows.push_back(std::move(r));
    }
    return rows;
}

const CheckRow* FindRow(const std::vector<CheckRow>& rows, const ICheck& check)
{
    for (const CheckRow& r : rows)
        if (Dia::Core::StringCRC(r.id.c_str()) == check.Id()) return &r;
    return nullptr;
}

CheckResult Eval(const ICheck& check, const SR::IWorldSimTrace& primary, const SR::IWorldSimTrace* comparison)
{
    SR::WorldInfo world;
    world.view = &primary.World();
    return SR::EvaluateWithGuards(check, SR::CheckInputs{primary, comparison, world});
}

uint64_t Bits(double d) { uint64_t u; std::memcpy(&u, &d, sizeof u); return u; }

bool Same(const CheckResult& a, const CheckResult& b)
{
    return a.state == b.state && Bits(a.measured) == Bits(b.measured) && Bits(a.threshold) == Bits(b.threshold) &&
           std::string(a.detail.AsCStr()) == std::string(b.detail.AsCStr());
}

// Every row trace is a WeatherScriptedTrace (SimKind is the weather kind); the cast is the one the checks themselves use.
Trace& AsWeather(SR::IWorldSimTrace& t) { return static_cast<Trace&>(t); }

// Writes NaN into every weather layer, every week, for the given cells.
void Poison(SR::IWorldSimTrace& t, const std::vector<uint32_t>& cells)
{
    Trace& w = AsWeather(t);
    w.Script().DefineCells("__nan", cells);
    for (const char* name : kWeatherLayerNames) w.Script().SetRange(SR::LayerId(name), "__nan", 1, w.WeekCount(), kNaN);
}

std::vector<uint32_t> AllCells(const SR::IWorldSimTrace& t)
{
    std::vector<uint32_t> v;
    for (uint32_t c = 0; c < t.World().CellCount(); ++c) v.push_back(c);
    return v;
}

const ICheck& Find(const char* id)
{
    for (const ICheck* c : WeatherTestbedWeatherChecks::AllChecks())
        if (std::string(c->Id().AsChar()) == id) return *c;
    ADD_FAILURE() << "unregistered id " << id;
    return *WeatherTestbedWeatherChecks::AllChecks()[0];
}

const char* kDeterminismId = "weather_testbed.t9.determinism";
}  // namespace

// ---- non-finite data sweeps -------------------------------------------------------------------------------------------

// A layer full of NaN is broken data from the sim: no check may report it as a Pass, and none may report an infinite measured.
// t9.determinism is the one exception by definition: two traces with the same NaN bytes ARE byte-identical.
TEST(WeatherChecksEdges, EveryCheckNeverPassesOnAllNaNData)
{
    const std::vector<CheckRow> rows = AllRows();
    for (const ICheck* check : WeatherTestbedWeatherChecks::AllChecks())
    {
        const CheckRow* row = FindRow(rows, *check);
        ASSERT_NE(row, nullptr) << check->Id().AsChar();
        for (int which = 0; which < 2; ++which)
        {
            auto primary = (which == 0 ? row->passTrace : row->failTrace)();
            const SR::Testing::TraceBuilder& cb = which == 0 ? row->passComparison : row->failComparison;
            auto comparison = cb ? cb() : nullptr;
            Poison(*primary, AllCells(*primary));
            if (comparison) Poison(*comparison, AllCells(*comparison));
            const CheckResult r = Eval(*check, *primary, comparison.get());
            const std::string label = std::string(check->Id().AsChar()) + (which == 0 ? " (pass row)" : " (fail row)");
            EXPECT_FALSE(std::isinf(r.measured)) << label << ": " << r.detail.AsCStr();
            EXPECT_GT(r.detail.Length(), 0u) << label;
            const std::string id = check->Id().AsChar();
            // Two identical NaN traces are identical (determinism), and two empty shadow sets are the same set (the
            // existing BothEmptyShadowSetsAreRepeatable rule; t2.shadow_present is what reports the empty set).
            if (id != kDeterminismId && id != "weather_testbed.t2.shadow_repeatable")
                EXPECT_NE(r.state, CheckState::Pass) << label << " passed on all-NaN data: " << r.detail.AsCStr();
        }
    }
}

// One NaN cell (all layers, all weeks) in the primary trace: never turns a failing trace into a pass, never an infinite
// measured, and the verdict is bit-reproducible. Cells 0, a middle cell and the last cell cover edge, interior and corner.
TEST(WeatherChecksEdges, OneNaNCellNeverTurnsAFailIntoAPassAndIsReproducible)
{
    const std::vector<CheckRow> rows = AllRows();
    for (const ICheck* check : WeatherTestbedWeatherChecks::AllChecks())
    {
        const CheckRow* row = FindRow(rows, *check);
        ASSERT_NE(row, nullptr) << check->Id().AsChar();
        for (int which = 0; which < 2; ++which)
        {
            const SR::Testing::TraceBuilder& pb = which == 0 ? row->passTrace : row->failTrace;
            const SR::Testing::TraceBuilder& cb = which == 0 ? row->passComparison : row->failComparison;
            for (int pos = 0; pos < 3; ++pos)
            {
                auto primary = pb();
                auto comparison = cb ? cb() : nullptr;
                const uint32_t n = primary->World().CellCount();
                ASSERT_GT(n, 0u);
                const uint32_t cell = pos == 0 ? 0 : (pos == 1 ? n / 2 : n - 1);
                Poison(*primary, {cell});
                const std::string label = std::string(check->Id().AsChar()) + (which == 0 ? " pass row" : " fail row") +
                                          " NaN at cell " + std::to_string(cell);
                const CheckResult a = Eval(*check, *primary, comparison.get());
                const CheckResult b = Eval(*check, *primary, comparison.get());
                EXPECT_TRUE(Same(a, b)) << label;
                EXPECT_FALSE(std::isinf(a.measured)) << label << ": " << a.detail.AsCStr();
                EXPECT_GT(a.detail.Length(), 0u) << label;
                if (which == 1)
                    EXPECT_NE(a.state, CheckState::Pass) << label << " passed: " << a.detail.AsCStr();
            }
        }
    }
}

// A trace of single-cell and one-row worlds: nothing crashes, nothing reports an infinite measured, and the guard's
// Pending/InvalidWorld/Pass/Fail verdict is bit-reproducible.
TEST(WeatherChecksEdges, TinyWorldsNeverCrashAndAreReproducible)
{
    for (const ICheck* check : WeatherTestbedWeatherChecks::AllChecks())
    {
        for (uint32_t shape = 0; shape < 3; ++shape)
        {
            const uint32_t w = shape == 0 ? 1 : (shape == 1 ? 1 : 9);
            const uint32_t h = shape == 0 ? 1 : (shape == 1 ? 7 : 1);
            const uint32_t weeks = check->Requirements().minWeeks;
            Trace a(MakeFlatTerrain(w, h), weeks);
            Trace b(MakeFlatTerrain(w, h), weeks);
            const bool cmp = check->Requirements().needsComparison;
            const CheckResult r1 = Eval(*check, a, cmp ? &b : nullptr);
            const CheckResult r2 = Eval(*check, a, cmp ? &b : nullptr);
            EXPECT_TRUE(Same(r1, r2)) << check->Id().AsChar() << " " << w << "x" << h;
            EXPECT_FALSE(std::isinf(r1.measured)) << check->Id().AsChar() << " " << w << "x" << h << ": " << r1.detail.AsCStr();
            EXPECT_GT(r1.detail.Length(), 0u) << check->Id().AsChar() << " " << w << "x" << h;
        }
    }
}

// ---- targeted non-finite cases ----------------------------------------------------------------------------------------

TEST(WeatherChecksEdges, TempSmoothFailsOnNaNTemperatureInsteadOfPassingWithZeroChanges)
{
    Trace t(MakeFlatTerrain(4, 4), 52);
    t.Script().DefineCellRange("all", 0, 16);
    t.Script().SetRange(IdOf(WeatherLayer::Temperature), "all", 1, 52, kNaN);
    const CheckResult r = Eval(Find("weather_testbed.t4.temp_smooth"), t, nullptr);
    EXPECT_EQ(r.state, CheckState::Fail);
    EXPECT_STREQ(r.reopenSection.AsCStr(), Reopen::kA4S3);
}

TEST(WeatherChecksEdges, SeasonalShapeNeverReportsAnInfiniteCorrelationOnNaN)
{
    Trace t(MakeFlatTerrain(4, 4), 208);
    t.Script().DefineCellRange("all", 0, 16);
    t.Script().SetRange(IdOf(WeatherLayer::Precipitation), "all", 1, 208, kNaN);
    const CheckResult r = Eval(Find("weather_testbed.t7.seasonal_shape"), t, nullptr);
    EXPECT_NE(r.state, CheckState::Pass) << r.detail.AsCStr();
    EXPECT_FALSE(std::isinf(r.measured));
}

// One NaN week must not be skipped by the pairwise comparison: years_differ would otherwise pass on the other years.
TEST(WeatherChecksEdges, YearsDifferFailsOnOneNaNWeekWithNoReopenSection)
{
    Trace t(MakeFlatTerrain(4, 4), 208);
    t.Script().DefineCellRange("all", 0, 16);
    for (uint32_t y = 0; y < 4; ++y)
        t.Script().SetRange(IdOf(WeatherLayer::Precipitation), "all", y * 52 + 1, y * 52 + 52, 0.1f + 0.05f * float(y));   // years differ a lot
    const ICheck& c = Find("weather_testbed.t7.years_differ");
    EXPECT_EQ(Eval(c, t, nullptr).state, CheckState::Pass);
    t.Script().Set(IdOf(WeatherLayer::Precipitation), "all", 70, kNaN);
    const CheckResult r = Eval(c, t, nullptr);
    EXPECT_EQ(r.state, CheckState::Fail) << r.detail.AsCStr();
    EXPECT_EQ(r.reopenSection.Length(), 0u);
    EXPECT_NE(std::string(r.detail.AsCStr()).find("not finite in week 70"), std::string::npos) << r.detail.AsCStr();
}

// SnapWindDirection casts a NaN angle to an int; the upwind-edge finder must not hand it one.
TEST(WeatherChecksEdges, UpwindEdgeFinderTreatsANonFiniteWindAsNotUpwindOffMap)
{
    Trace t(MakeFlatTerrain(21, 21), 52);
    t.Script().DefineCellRange("all", 0, 21 * 21);
    t.Script().SetRange(IdOf(WeatherLayer::WindDirection), "all", 1, 52, 1.5707964f);
    t.Script().Set(IdOf(WeatherLayer::WindDirection), "all", 52, kNaN);
    Dia::Core::Containers::DynamicArray<uint32_t> cells;
    EXPECT_TRUE(ChecksT8::FindUpwindEdgeCells(t, 2, cells));
    EXPECT_EQ(cells.Size(), 0u);
}

// ---- single-cell bands (Test 1) ---------------------------------------------------------------------------------------

namespace
{
// A 10 x 1 strip: x0 ocean, x1 coast (distance 1), x2 lake (excluded), x3..x7 unbanded, x8 inland (distance 8), x9 river.
// Each of the three bands is exactly one cell. withRiver = false leaves x9 land, so the inland cell is far from any water
// (t1.precip_weeks drops inland cells within 2 steps of a lake or river).
std::unique_ptr<Trace> OneCellBands(float ocean, float coast, float inland, float coastPrecip, float inlandPrecip, bool withRiver = true)
{
    auto terrain = MakeFlatTerrain(10, 1);
    SetOcean(terrain, 0, 0);
    SetLake(terrain, 2, 0);
    if (withRiver) SetRiver(terrain, 9, 0);
    auto t = std::make_unique<Trace>(std::move(terrain), 52);
    if (!withRiver)
    {
        // On a one-row strip the coast cell's upwind step must stay in the row: a wind just below east snaps (odd column)
        // to direction 5, whose reverse reaches the ocean cell at x0.
        t->Script().DefineCellRange("all", 0, 10);
        t->Script().SetRange(IdOf(WeatherLayer::WindDirection), "all", 1, 52, -0.35f);
    }
    t->Script().DefineCells("ocean", {0});
    t->Script().DefineCells("coast", {1});
    t->Script().DefineCells("inland", {8});
    t->Script().SetRange(IdOf(WeatherLayer::Moisture), "ocean", 1, 52, ocean);
    t->Script().SetRange(IdOf(WeatherLayer::Moisture), "coast", 1, 52, coast);
    t->Script().SetRange(IdOf(WeatherLayer::Moisture), "inland", 1, 52, inland);
    t->Script().SetRange(IdOf(WeatherLayer::Precipitation), "coast", 1, 52, coastPrecip);
    t->Script().SetRange(IdOf(WeatherLayer::Precipitation), "inland", 1, 52, inlandPrecip);
    return t;
}

}  // namespace

TEST(WeatherChecksEdges, SingleCellBandsPassTheMonotonicCheckAndNameTheOrder)
{
    auto t = OneCellBands(0.9f, 0.6f, 0.2f, 0.5f, 0.0f);
    const CheckResult r = Eval(Find("weather_testbed.t1.moisture_monotonic"), *t, nullptr);
    EXPECT_EQ(r.state, CheckState::Pass) << r.detail.AsCStr();
    EXPECT_STREQ(r.detail.AsCStr(), "ocean 0.90 > coast 0.60 > inland 0.20");
}

TEST(WeatherChecksEdges, SingleCellBandsFailTheMonotonicCheckWhenTheOneCoastCellIsWetterThanTheOcean)
{
    auto t = OneCellBands(0.6f, 0.9f, 0.2f, 0.5f, 0.0f);
    const CheckResult r = Eval(Find("weather_testbed.t1.moisture_monotonic"), *t, nullptr);
    EXPECT_EQ(r.state, CheckState::Fail) << r.detail.AsCStr();
    EXPECT_STREQ(r.reopenSection.AsCStr(), Reopen::kA4S3ToS4);
}

TEST(WeatherChecksEdges, SingleCellBandsJudgeThePrecipWeeksAndTheDefaultMagnitudes)
{
    auto t = OneCellBands(0.9f, 0.6f, 0.2f, 0.5f, 0.0f);
    // The river beside the one inland cell removes it from the precip_weeks inland band.
    EXPECT_EQ(Eval(Find("weather_testbed.t1.precip_weeks"), *t, nullptr).state, CheckState::InvalidWorld);
    EXPECT_EQ(Eval(Find("weather_testbed.t1.precip_weeks"), *OneCellBands(0.9f, 0.6f, 0.2f, 0.5f, 0.0f, false), nullptr).state, CheckState::Pass);
    EXPECT_EQ(Eval(Find("weather_testbed.t1.ocean_moisture"), *t, nullptr).state, CheckState::Pass);
    EXPECT_EQ(Eval(Find("weather_testbed.t1.coast_moisture"), *t, nullptr).state, CheckState::Pass);
    EXPECT_EQ(Eval(Find("weather_testbed.t1.inland_moisture"), *t, nullptr).state, CheckState::Pass);
    auto wetInland = OneCellBands(0.9f, 0.6f, 0.2f, 0.0f, 0.5f, false);
    EXPECT_EQ(Eval(Find("weather_testbed.t1.precip_weeks"), *wetInland, nullptr).state, CheckState::Fail);
}

TEST(WeatherChecksEdges, OneNaNCellInASingleCellBandIsNotAPass)
{
    auto t = OneCellBands(0.9f, kNaN, 0.2f, 0.5f, 0.0f);   // the whole coast band is one NaN cell
    EXPECT_NE(Eval(Find("weather_testbed.t1.moisture_monotonic"), *t, nullptr).state, CheckState::Pass);
    EXPECT_NE(Eval(Find("weather_testbed.t1.coast_moisture"), *t, nullptr).state, CheckState::Pass);
}

// ---- regions (Test 6) -------------------------------------------------------------------------------------------------

namespace
{
// A weather trace whose region map is broken (count 0, against the "always >= 1" contract): nothing may crash and a
// check that needs a region must not pass or fail.
class ZeroRegionTrace final : public IWeatherTrace
{
public:
    explicit ZeroRegionTrace(Trace& inner) : mInner(inner) {}
    const Draoi::HexWorld::Weather::WeatherTerrain&    Terrain() const override { return mInner.Terrain(); }
    const Draoi::HexWorld::Weather::WeatherParameters& Parameters() const override { return mInner.Parameters(); }
    const WeatherSetupInfo&                            Setup() const override { return mInner.Setup(); }
    uint32_t WeekCount() const override { return mInner.WeekCount(); }
    bool Has(SR::LayerId l, uint32_t w) const override { return mInner.Has(l, w); }
    float Cell(SR::LayerId l, uint32_t w, uint32_t c) const override { return mInner.Cell(l, w, c); }
    const char* LayerName(SR::LayerId l) const override { return mInner.LayerName(l); }
    const SR::IWorldView& World() const override { return mInner.World(); }
    const SR::IRegionMap& Regions() const override { return mNone; }

private:
    class NoRegions final : public SR::IRegionMap
    {
    public:
        uint32_t RegionCount() const override { return 0; }
        uint32_t RegionOf(uint32_t) const override { return 0; }
    };
    Trace&    mInner;
    NoRegions mNone;
};

std::unique_ptr<Trace> DryWorld(float precipitation)
{
    auto t = std::make_unique<Trace>(MakeFlatTerrain(4, 4), 52);
    t->Script().DefineCellRange("all", 0, 16);
    t->Script().SetRange(IdOf(WeatherLayer::Precipitation), "all", 1, 52, precipitation);
    return t;
}
}  // namespace

TEST(WeatherChecksEdges, AbsentRegionsMeanOneRegionAndTheDryChecksStillEvaluate)
{
    auto t = DryWorld(0.5f);   // the default scripted trace reports a single region
    ASSERT_EQ(t->Regions().RegionCount(), 1u);
    t->Script().DefineCells("dry", {3});
    t->Script().SetRange(IdOf(WeatherLayer::Precipitation), "dry", 14, 17, 0.0f);   // 4 dry weeks starting at week 14
    EXPECT_EQ(Eval(Find("weather_testbed.t6.droughts_found"), *t, nullptr).state, CheckState::Pass);
    EXPECT_EQ(Eval(Find("weather_testbed.t6.dry_spell_4w"), *t, nullptr).state, CheckState::Pass);
}

TEST(WeatherChecksEdges, ABrokenZeroRegionMapIsInvalidWorldNotAPassOrFail)
{
    auto inner = DryWorld(0.0f);
    ZeroRegionTrace t(*inner);
    for (const char* id : {"weather_testbed.t6.droughts_found", "weather_testbed.t6.dry_spell_4w"})
    {
        const CheckResult r = Eval(Find(id), t, nullptr);
        EXPECT_EQ(r.state, CheckState::InvalidWorld) << id << ": " << r.detail.AsCStr();
        EXPECT_GT(r.detail.Length(), 0u) << id;
    }
}

TEST(WeatherChecksEdges, ADrySpellInASecondRegionIsFound)
{
    auto t = DryWorld(0.5f);
    t->Script().SetRegion(5, 1);   // one cell is region 1 and is the only dry one
    t->Script().DefineCells("dry", {5});
    t->Script().SetRange(IdOf(WeatherLayer::Precipitation), "dry", 20, 23, 0.0f);   // weeks 20-23: 4 dry weeks, starts in window
    EXPECT_EQ(Eval(Find("weather_testbed.t6.droughts_found"), *t, nullptr).state, CheckState::Pass);
    const CheckResult spell = Eval(Find("weather_testbed.t6.dry_spell_4w"), *t, nullptr);
    EXPECT_EQ(spell.state, CheckState::Pass) << spell.detail.AsCStr();
    EXPECT_EQ(spell.measured, 4.0);
}

// ---- season-week boundaries (Test 4 winter_wetter, Test 8 window) -----------------------------------------------------

namespace
{
// 4 x 4 world; every cell gets `base(w)` precipitation, with `spikeWeek` raised to `spike`.
std::unique_ptr<Trace> Rain(uint32_t weeks, float spring, float summer, float autumn, float winter, uint32_t spikeWeek, float spike)
{
    auto t = std::make_unique<Trace>(MakeFlatTerrain(4, 4), weeks);
    t->Script().DefineCellRange("all", 0, 16);
    for (uint32_t w = 1; w <= weeks; ++w)
    {
        float v = w <= 13 ? spring : w <= 26 ? summer : w <= 39 ? autumn : w <= 52 ? winter : 0.0f;
        if (w == spikeWeek) v = spike;
        t->Script().Set(IdOf(WeatherLayer::Precipitation), "all", w, v);
    }
    return t;
}
}  // namespace

// Winter 0.05, Summer 0, everything else 0, then ONE week spiked to 1.0. The spike is in Summer or Winter only when the
// week number is in that season; a spike in Spring or Autumn must not move the verdict. Winter 0.05 > Summer 0 passes
// unless the spike lands in Summer (summer mean 1/13 = 0.077 > 0.05).
TEST(WeatherChecksEdges, WinterWetterSeasonEdgesAreWeeks13_14_26_27_39_40_52)
{
    const ICheck& c = Find("weather_testbed.t4.winter_wetter");
    struct Row { uint32_t week; bool summerSpike; };
    const Row rows[] = {{13, false}, {14, true}, {26, true}, {27, false}, {39, false}, {40, false}, {52, false}, {53, false}};
    for (const Row& r : rows)
    {
        auto t = Rain(60, 0.0f, 0.0f, 0.0f, 0.05f, r.week, 1.0f);
        const CheckResult res = Eval(c, *t, nullptr);
        EXPECT_EQ(res.state, r.summerSpike ? CheckState::Fail : CheckState::Pass) << "spike in week " << r.week << ": " << res.detail.AsCStr();
    }
}

// Summer 0.05, Winter 0, one week spiked to 1.0: the verdict flips to Pass only when the spike lands in Winter (40..52).
TEST(WeatherChecksEdges, WinterWetterWinterEdgesAreWeeks39_40_52_53)
{
    const ICheck& c = Find("weather_testbed.t4.winter_wetter");
    struct Row { uint32_t week; bool winterSpike; };
    const Row rows[] = {{39, false}, {40, true}, {52, true}, {53, false}};
    for (const Row& r : rows)
    {
        auto t = Rain(60, 0.0f, 0.05f, 0.0f, 0.0f, r.week, 1.0f);
        const CheckResult res = Eval(c, *t, nullptr);
        EXPECT_EQ(res.state, r.winterSpike ? CheckState::Pass : CheckState::Fail) << "spike in week " << r.week << ": " << res.detail.AsCStr();
    }
}

namespace
{
constexpr uint32_t kEdgeSize = 21;

// 21 x 21, north wind in every week; the bottom row is the upwind edge. `edgeWeek` raises the edge moisture of that one
// week to 1.0 in the on run; the off run stays at 0.5.
std::unique_ptr<Trace> EdgeRun(uint32_t weeks, uint32_t edgeWeek)
{
    auto t = std::make_unique<Trace>(MakeFlatTerrain(kEdgeSize, kEdgeSize), weeks);
    std::vector<uint32_t> edge;
    for (uint32_t x = 0; x < kEdgeSize; ++x) edge.push_back((kEdgeSize - 1) * kEdgeSize + x);
    t->Script().DefineCellRange("all", 0, kEdgeSize * kEdgeSize);
    t->Script().DefineCells("edge", edge);
    t->Script().SetRange(IdOf(WeatherLayer::Moisture), "all", 1, weeks, 0.5f);
    t->Script().SetRange(IdOf(WeatherLayer::WindDirection), "all", 1, weeks, 1.5707964f);
    if (edgeWeek >= 1 && edgeWeek <= weeks) t->Script().Set(IdOf(WeatherLayer::Moisture), "edge", edgeWeek, 1.0f);
    return t;
}
}  // namespace

// One week of +0.5 over 26 weeks is a 0.019 mean difference, above the 0.01 bar: it counts only inside weeks 27..52.
TEST(WeatherChecksEdges, ToggleEffectiveWindowEdgesAreWeeks26_27_52_53)
{
    const ICheck& toggle = Find("weather_testbed.t8.toggle_effective");
    const ICheck& gt = Find("weather_testbed.t8.edge_on_gt_off");
    struct Row { uint32_t week; bool inWindow; };
    const Row rows[] = {{26, false}, {27, true}, {52, true}, {53, false}};
    for (const Row& r : rows)
    {
        auto on = EdgeRun(56, r.week);
        auto off = EdgeRun(56, 0);
        EXPECT_EQ(Eval(toggle, *on, off.get()).state, r.inWindow ? CheckState::Pass : CheckState::Fail) << "week " << r.week;
        EXPECT_EQ(Eval(gt, *on, off.get()).state, r.inWindow ? CheckState::Pass : CheckState::Fail) << "week " << r.week;
    }
}
