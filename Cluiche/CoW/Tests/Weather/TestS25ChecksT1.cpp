// Weather testbed Test 1 check tests (Feature 2).
#include <gtest/gtest.h>

#include <Testbeds/WeatherTestbed/Testing/WeatherScriptedTrace.h>
#include <Testbeds/WeatherTestbed/WeatherTestbedChecksT1.h>

#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DraoiHexWorldSimRunner/CheckGuards.h>
#include <DraoiHexWorldSimRunner/Testing/CheckHarness.h>
#include <DraoiHexWorldSimRunner/Testing/ScriptedTrace.h>

#include "WeatherCheckRows.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>

using namespace CoW::WeatherTestbed;
namespace WST = CoW::WeatherTestbed::Testing;
namespace HWW = Draoi::HexWorld::Weather;
using Draoi::HexWorld::SimRunner::CheckInputs;
using Draoi::HexWorld::SimRunner::CheckKind;
using Draoi::HexWorld::SimRunner::CheckResult;
using Draoi::HexWorld::SimRunner::CheckState;
using Draoi::HexWorld::SimRunner::ICheck;
using Draoi::HexWorld::SimRunner::WorldInfo;
using Trace = WST::WeatherScriptedTrace;

namespace
{
constexpr uint32_t kW = 24;
constexpr uint32_t kH = 8;
constexpr uint32_t kWeeks = 52;

Draoi::HexWorld::SimRunner::LayerId Moist() { return IdOf(WeatherLayer::Moisture); }
Draoi::HexWorld::SimRunner::LayerId Precip() { return IdOf(WeatherLayer::Precipitation); }

// Strip terrain: ocean column x=0, coast x=1..2, mid x=3..7, inland x>=8.
HWW::WeatherTerrain StripTerrain()
{
    HWW::WeatherTerrain t = WST::MakeFlatTerrain(kW, kH);
    for (uint32_t y = 0; y < kH; ++y) WST::SetOcean(t, 0, y);
    return t;
}

struct Values
{
    float ocean = 0.9f, coast = 0.7f, mid = 0.5f, inland = 0.3f;
    uint32_t coastWetWeeks = 40, inlandWetWeeks = 10;   // weeks (from week 1) with precipitation 0.5
};

// Scripts the strip by column (band sets from x).
std::unique_ptr<Trace> StripTrace(HWW::WeatherTerrain terrain, const Values& v, uint32_t weeks = kWeeks)
{
    std::vector<uint32_t> ocean, coast, mid, inland;
    for (uint32_t y = 0; y < kH; ++y)
        for (uint32_t x = 0; x < kW; ++x)
        {
            const uint32_t c = y * kW + x;
            (x == 0 ? ocean : x <= 2 ? coast : x <= 7 ? mid : inland).push_back(c);
        }
    auto tr = std::make_unique<Trace>(std::move(terrain), weeks);
    tr->Script().DefineCells("ocean", ocean).DefineCells("coast", coast).DefineCells("mid", mid).DefineCells("inland", inland);
    const uint32_t last = weeks < kWeeks ? weeks : kWeeks;
    if (last >= 1)
    {
        tr->Script().SetRange(Moist(), "ocean", 1, last, v.ocean).SetRange(Moist(), "coast", 1, last, v.coast)
            .SetRange(Moist(), "mid", 1, last, v.mid).SetRange(Moist(), "inland", 1, last, v.inland);
        if (v.coastWetWeeks > 0) tr->Script().SetRange(Precip(), "coast", 1, v.coastWetWeeks < last ? v.coastWetWeeks : last, 0.5f);
        if (v.inlandWetWeeks > 0) tr->Script().SetRange(Precip(), "inland", 1, v.inlandWetWeeks < last ? v.inlandWetWeeks : last, 0.5f);
    }
    return tr;
}

CheckResult RunCheck(const ICheck& c, const Trace& t)
{
    const WorldInfo world;
    const CheckInputs in{t, nullptr, world};
    return Draoi::HexWorld::SimRunner::EvaluateWithGuards(c, in);
}
CheckResult RunDirect(const ICheck& c, const Draoi::HexWorld::SimRunner::IWorldSimTrace& t)
{
    const WorldInfo world;
    const CheckInputs in{t, nullptr, world};
    return c.Evaluate(in);
}

bool Has(const CheckResult& r, const char* text) { return std::string(r.detail.AsCStr()).find(text) != std::string::npos; }
uint64_t Bits(double d) { uint64_t u; std::memcpy(&u, &d, sizeof u); return u; }

}  // namespace

// ---- moisture_monotonic -----------------------------------------------------------------------------------------
TEST(WeatherChecksT1, MonotonicPassReportsOrder)
{
    const MoistureMonotonicCheck c;
    const CheckResult r = RunCheck(c, *StripTrace(StripTerrain(), Values()));
    EXPECT_EQ(r.state, CheckState::Pass);
    EXPECT_EQ(r.kind, CheckKind::Hard);
    EXPECT_EQ(r.test, 1);
    EXPECT_TRUE(Has(r, "ocean 0.90 > coast 0.70 > inland 0.30")) << r.detail.AsCStr();
    EXPECT_EQ(r.reopenSection.Length(), 0u);
    EXPECT_NEAR(r.measured, 0.2, 1e-6);
}

TEST(WeatherChecksT1, MonotonicFailsWhenCoastAtOrAboveOcean)
{
    const MoistureMonotonicCheck c;
    Values v; v.coast = 0.95f;
    CheckResult r = RunCheck(c, *StripTrace(StripTerrain(), v));
    EXPECT_EQ(r.state, CheckState::Fail);
    EXPECT_GT(r.reopenSection.Length(), 0u);
    EXPECT_TRUE(Has(r, "coast 0.95 >= ocean 0.90")) << r.detail.AsCStr();
    EXPECT_FALSE(Has(r, "inland 0.30 >= coast"));
    v.coast = 0.9f;   // equal also fails
    EXPECT_EQ(RunCheck(c, *StripTrace(StripTerrain(), v)).state, CheckState::Fail);
}

TEST(WeatherChecksT1, MonotonicFailsWhenInlandAtOrAboveCoast)
{
    const MoistureMonotonicCheck c;
    Values v; v.inland = 0.8f;
    CheckResult r = RunCheck(c, *StripTrace(StripTerrain(), v));
    EXPECT_EQ(r.state, CheckState::Fail);
    EXPECT_GT(r.reopenSection.Length(), 0u);
    EXPECT_TRUE(Has(r, "inland 0.80 >= coast 0.70")) << r.detail.AsCStr();
    EXPECT_FALSE(Has(r, ">= ocean"));
    v.inland = 0.7f;   // equal also fails
    EXPECT_EQ(RunCheck(c, *StripTrace(StripTerrain(), v)).state, CheckState::Fail);
}

TEST(WeatherChecksT1, MonotonicReportsBothFailingOrders)
{
    const MoistureMonotonicCheck c;
    Values v; v.ocean = 0.4f; v.coast = 0.6f; v.inland = 0.9f;
    const CheckResult r = RunCheck(c, *StripTrace(StripTerrain(), v));
    EXPECT_EQ(r.state, CheckState::Fail);
    EXPECT_TRUE(Has(r, "coast 0.60 >= ocean 0.40")) << r.detail.AsCStr();
    EXPECT_TRUE(Has(r, "inland 0.90 >= coast 0.60")) << r.detail.AsCStr();
}

// ---- precip_weeks -----------------------------------------------------------------------------------------------
TEST(WeatherChecksT1, PrecipWeeksPassAndFail)
{
    const PrecipWeeksCheck c;
    CheckResult r = RunCheck(c, *StripTrace(StripTerrain(), Values()));
    EXPECT_EQ(r.state, CheckState::Pass);
    EXPECT_EQ(r.kind, CheckKind::Hard);
    EXPECT_TRUE(Has(r, "coast 40.00 > inland 10.00")) << r.detail.AsCStr();
    EXPECT_NEAR(r.measured, 30.0, 1e-9);
    EXPECT_EQ(r.reopenSection.Length(), 0u);

    Values v; v.coastWetWeeks = 10;   // equal fails
    r = RunCheck(c, *StripTrace(StripTerrain(), v));
    EXPECT_EQ(r.state, CheckState::Fail);
    EXPECT_GT(r.reopenSection.Length(), 0u);
    EXPECT_TRUE(Has(r, "coast 10.00 <= inland 10.00")) << r.detail.AsCStr();
    v.coastWetWeeks = 3;
    EXPECT_EQ(RunCheck(c, *StripTrace(StripTerrain(), v)).state, CheckState::Fail);
}

TEST(WeatherChecksT1, PrecipWetThresholdIsStrict)
{
    const PrecipWeeksCheck c;
    const float thr = 0.02f;
    // coast exactly at the threshold counts nothing; inland nothing: equal, Fail.
    {
        Values v; v.coastWetWeeks = 0; v.inlandWetWeeks = 0;
        auto tr = StripTrace(StripTerrain(), v);
        tr->Script().SetRange(Precip(), "coast", 1, kWeeks, thr);
        const CheckResult r = RunCheck(c, *tr);
        EXPECT_EQ(r.state, CheckState::Fail);
        EXPECT_NEAR(r.measured, 0.0, 1e-12);
    }
    // one ULP above counts every week.
    {
        Values v; v.coastWetWeeks = 0; v.inlandWetWeeks = 0;
        auto tr = StripTrace(StripTerrain(), v);
        tr->Script().SetRange(Precip(), "coast", 1, kWeeks, std::nextafter(thr, 1.0f));
        const CheckResult r = RunCheck(c, *tr);
        EXPECT_EQ(r.state, CheckState::Pass);
        EXPECT_NEAR(r.measured, 52.0, 1e-9);
    }
}

TEST(WeatherChecksT1, PrecipCountsPerCellMeanNotPerBand)
{
    // Only half of the coast cells are ever wet: mean count = 52 / 2.
    const PrecipWeeksCheck c;
    Values v; v.coastWetWeeks = 0; v.inlandWetWeeks = 0;
    auto tr = StripTrace(StripTerrain(), v);
    std::vector<uint32_t> half;
    for (uint32_t y = 0; y < kH; y += 2) { half.push_back(y * kW + 1); half.push_back(y * kW + 2); }
    tr->Script().DefineCells("half", half).SetRange(Precip(), "half", 1, kWeeks, 0.5f);
    const CheckResult r = RunCheck(c, *tr);
    EXPECT_EQ(r.state, CheckState::Pass);
    EXPECT_NEAR(r.measured, 26.0, 1e-9);
}

// ---- precip_weeks bands on real worlds (2026-12-14): windward coast, inland away from lakes and rivers --------------
namespace
{
constexpr float kWestward = 3.14159265f;   // wind blowing west: upwind is east, away from the x=0 ocean
Draoi::HexWorld::SimRunner::LayerId Wind() { return IdOf(WeatherLayer::WindDirection); }
std::vector<uint32_t> CoastRows(bool even)
{
    std::vector<uint32_t> out;
    for (uint32_t y = even ? 0u : 1u; y < kH; y += 2) { out.push_back(y * kW + 1); out.push_back(y * kW + 2); }
    return out;
}
}  // namespace

TEST(WeatherChecksT1, PrecipLeewardCoastCellsAreLeftOut)
{
    // Even rows: the wind blows off the land and those cells never rain. Only the odd (windward) rows count: 40, not 20.
    Values v; v.coastWetWeeks = 0;
    auto tr = StripTrace(StripTerrain(), v);
    tr->Script().DefineCells("lee", CoastRows(true)).DefineCells("windward", CoastRows(false));
    tr->Script().SetRange(Wind(), "lee", 1, kWeeks, kWestward).SetRange(Precip(), "windward", 1, 40, 0.5f);
    const CheckResult r = RunCheck(PrecipWeeksCheck(), *tr);
    EXPECT_EQ(r.state, CheckState::Pass) << r.detail.AsCStr();
    EXPECT_NEAR(r.measured, 40.0 - 10.0, 1e-9);
    // 7 of the 8 odd-row cells: the bottom-row x=2 cell's upwind walk leaves the grid before it reaches the ocean.
    EXPECT_TRUE(Has(r, "windward coast 40.00 > inland 10.00 (7 and")) << r.detail.AsCStr();
}

TEST(WeatherChecksT1, PrecipAllLeewardCoastIsInvalidWorld)
{
    auto tr = StripTrace(StripTerrain(), Values());
    tr->Script().DefineCells("all", [] { std::vector<uint32_t> a; for (uint32_t c = 0; c < kW * kH; ++c) a.push_back(c); return a; }());
    tr->Script().SetRange(Wind(), "all", 1, kWeeks, kWestward);
    const CheckResult r = RunCheck(PrecipWeeksCheck(), *tr);
    EXPECT_EQ(r.state, CheckState::InvalidWorld);
    EXPECT_TRUE(Has(r, "windward coast band is empty")) << r.detail.AsCStr();
}

TEST(WeatherChecksT1, PrecipWindwardShareBoundaryIsInclusive)
{
    // Leeward rows keep 52 wet weeks, so including them lifts the coast mean above 40.
    for (const uint32_t leeWeeks : {26u, 27u})
    {
        Values v; v.coastWetWeeks = 40;
        auto tr = StripTrace(StripTerrain(), v);
        tr->Script().DefineCells("lee", CoastRows(true));
        tr->Script().SetRange(Wind(), "lee", 1, leeWeeks, kWestward).SetRange(Precip(), "lee", 1, kWeeks, 0.5f);
        const CheckResult r = RunCheck(PrecipWeeksCheck(), *tr);
        ASSERT_EQ(r.state, CheckState::Pass) << r.detail.AsCStr();
        // 26 of 52 leeward weeks is still windward half the time (kept): (8*52 + 8*40)/16 = 46. 27 drops them: 40.
        EXPECT_NEAR(r.measured + 10.0, leeWeeks == 26u ? 46.0 : 40.0, 1e-9) << "leeward weeks " << leeWeeks;
    }
}

TEST(WeatherChecksT1, PrecipInlandCellsNearLakesAreLeftOut)
{
    // Lake column x=16: inland cells within 2 steps (x=14..18) rain every week; the check must not count them.
    HWW::WeatherTerrain t = StripTerrain();
    for (uint32_t y = 0; y < kH; ++y) WST::SetLake(t, 16, y);
    Values v;
    auto tr = StripTrace(std::move(t), v);
    std::vector<uint32_t> shore;
    for (uint32_t y = 0; y < kH; ++y)
        for (uint32_t x : {14u, 15u, 17u, 18u}) shore.push_back(y * kW + x);
    tr->Script().DefineCells("shore", shore).SetRange(Precip(), "shore", 1, kWeeks, 0.5f);
    const CheckResult r = RunCheck(PrecipWeeksCheck(), *tr);
    EXPECT_EQ(r.state, CheckState::Pass) << r.detail.AsCStr();
    EXPECT_NEAR(r.measured, 40.0 - 10.0, 1e-9) << r.detail.AsCStr();
}

TEST(WeatherChecksT1, PrecipMissingWindWeekIsPending)
{
    auto tr = StripTrace(StripTerrain(), Values());
    tr->Script().RemoveWeek(Wind(), 30);
    EXPECT_EQ(RunCheck(PrecipWeeksCheck(), *tr).state, CheckState::Pending);
    EXPECT_EQ(RunDirect(PrecipWeeksCheck(), *tr).state, CheckState::Pending);
}

// ---- default band-mean checks -----------------------------------------------------------------------------------
TEST(WeatherChecksT1, OceanMoistureMeetsAndMissesDefault)
{
    const OceanMoistureCheck c;
    CheckResult r = RunCheck(c, *StripTrace(StripTerrain(), Values()));
    EXPECT_EQ(r.state, CheckState::Pass);
    EXPECT_EQ(r.kind, CheckKind::Default);
    EXPECT_NEAR(r.measured, 0.9, 1e-6);
    EXPECT_DOUBLE_EQ(r.threshold, 0.6);
    EXPECT_GT(r.detail.Length(), 0u);
    Values v; v.ocean = 0.5f;
    r = RunCheck(c, *StripTrace(StripTerrain(), v));
    EXPECT_EQ(r.state, CheckState::MagnitudeMiss);
    EXPECT_NEAR(r.measured, 0.5, 1e-6);
    EXPECT_EQ(r.reopenSection.Length(), 0u);
}

TEST(WeatherChecksT1, CoastMoistureMeetsAndMissesDefault)
{
    const CoastMoistureCheck c;
    EXPECT_EQ(RunCheck(c, *StripTrace(StripTerrain(), Values())).state, CheckState::Pass);
    Values v; v.coast = 0.1f;
    const CheckResult r = RunCheck(c, *StripTrace(StripTerrain(), v));
    EXPECT_EQ(r.state, CheckState::MagnitudeMiss);
    EXPECT_NEAR(r.measured, 0.1, 1e-6);
    EXPECT_DOUBLE_EQ(r.threshold, 0.2);
}

TEST(WeatherChecksT1, InlandMoistureMeetsAndMissesDefault)
{
    const InlandMoistureCheck c;
    EXPECT_EQ(RunCheck(c, *StripTrace(StripTerrain(), Values())).state, CheckState::Pass);
    Values v; v.inland = 0.45f;
    const CheckResult r = RunCheck(c, *StripTrace(StripTerrain(), v));
    EXPECT_EQ(r.state, CheckState::MagnitudeMiss);
    EXPECT_NEAR(r.measured, 0.45, 1e-6);
    EXPECT_DOUBLE_EQ(r.threshold, 0.4);
}

TEST(WeatherChecksT1, DefaultThresholdBoundariesAreInclusive)
{
    T1Thresholds t;
    t.oceanMoistureMin = 0.5; t.coastMoistureMin = 0.5; t.inlandMoistureMax = 0.5;
    const float just_below = std::nextafter(0.5f, 0.0f), just_above = std::nextafter(0.5f, 1.0f);
    Values v; v.ocean = 0.5f; v.coast = 0.5f; v.inland = 0.5f;
    auto exact = StripTrace(StripTerrain(), v);
    EXPECT_EQ(RunCheck(OceanMoistureCheck(t), *exact).state, CheckState::Pass);
    EXPECT_EQ(RunCheck(CoastMoistureCheck(t), *exact).state, CheckState::Pass);
    EXPECT_EQ(RunCheck(InlandMoistureCheck(t), *exact).state, CheckState::Pass);
    v.ocean = just_below; v.coast = just_below; v.inland = just_above;
    auto miss = StripTrace(StripTerrain(), v);
    EXPECT_EQ(RunCheck(OceanMoistureCheck(t), *miss).state, CheckState::MagnitudeMiss);
    EXPECT_EQ(RunCheck(CoastMoistureCheck(t), *miss).state, CheckState::MagnitudeMiss);
    EXPECT_EQ(RunCheck(InlandMoistureCheck(t), *miss).state, CheckState::MagnitudeMiss);
}

// ---- bands ------------------------------------------------------------------------------------------------------
TEST(WeatherChecksT1, OnlyWeeksOneToFiftyTwoAreAveraged)
{
    const CoastMoistureCheck c;
    auto tr = StripTrace(StripTerrain(), Values(), 65);
    tr->Script().SetRange(Moist(), "coast", 53, 65, 0.0f);
    const CheckResult r = RunCheck(c, *tr);
    EXPECT_EQ(r.state, CheckState::Pass);
    EXPECT_NEAR(r.measured, 0.7, 1e-6);
}

TEST(WeatherChecksT1, LakesAndRiversAreNotOceanSourcesNorLandBands)
{
    // Lake column at x=20 (not an ocean source): the inland band stays x>=8 including x=21..23 next to the lake.
    HWW::WeatherTerrain t = StripTerrain();
    for (uint32_t y = 0; y < kH; ++y) WST::SetLake(t, 20, y);
    WST::SetLake(t, 2, 3);    // lake inside the coast zone: not land, not ocean
    WST::SetRiver(t, 1, 4);   // river inside the coast zone: not land
    auto tr = StripTrace(std::move(t), Values());
    tr->Script().DefineCells("beyond", {21, 22, 23, kW + 21, kW + 22, kW + 23, 2 * kW + 21, 2 * kW + 22, 2 * kW + 23,
                                        3 * kW + 21, 3 * kW + 22, 3 * kW + 23, 4 * kW + 21, 4 * kW + 22, 4 * kW + 23,
                                        5 * kW + 21, 5 * kW + 22, 5 * kW + 23, 6 * kW + 21, 6 * kW + 22, 6 * kW + 23,
                                        7 * kW + 21, 7 * kW + 22, 7 * kW + 23});
    tr->Script().SetRange(Moist(), "beyond", 1, kWeeks, 0.9f);
    tr->Script().DefineCells("wet", {3 * kW + 2, 4 * kW + 1}).SetRange(Moist(), "wet", 1, kWeeks, 0.0f);
    // 8 cells x 12 columns (x=8..19 land minus lake column) = 96 at 0.3 + 24 at 0.9 -> but column 20 is lake.
    const CheckResult in = RunCheck(InlandMoistureCheck(), *tr);
    EXPECT_NEAR(in.measured, (96 * 0.3 + 24 * 0.9) / 120.0, 1e-6) << in.detail.AsCStr();
    // Coast: 16 cells, minus the lake and river cells = 14 at 0.7 (the zeroed ones are excluded).
    const CheckResult co = RunCheck(CoastMoistureCheck(), *tr);
    EXPECT_NEAR(co.measured, 0.7, 1e-6) << co.detail.AsCStr();
}

TEST(WeatherChecksT1, LakeOnlyWorldHasNoOceanBand)
{
    HWW::WeatherTerrain t = WST::MakeFlatTerrain(kW, kH);
    for (uint32_t y = 0; y < kH; ++y) WST::SetLake(t, 0, y);
    auto tr = StripTrace(std::move(t), Values());
    const CheckResult r = RunCheck(OceanMoistureCheck(), *tr);
    EXPECT_EQ(r.state, CheckState::InvalidWorld);
    EXPECT_TRUE(Has(r, "ocean band")) << r.detail.AsCStr();
    EXPECT_EQ(RunCheck(MoistureMonotonicCheck(), *tr).state, CheckState::InvalidWorld);
    EXPECT_EQ(RunCheck(CoastMoistureCheck(), *tr).state, CheckState::InvalidWorld);
    EXPECT_EQ(RunCheck(InlandMoistureCheck(), *tr).state, CheckState::InvalidWorld);
    EXPECT_EQ(RunCheck(PrecipWeeksCheck(), *tr).state, CheckState::InvalidWorld);
}

TEST(WeatherChecksT1, EmptyBandsReturnInvalidWorldNamingTheBand)
{
    // Narrow world: no land at distance >= 8, so no inland band.
    HWW::WeatherTerrain narrow = WST::MakeFlatTerrain(6, 4);
    for (uint32_t y = 0; y < 4; ++y) WST::SetOcean(narrow, 0, y);
    Trace nt(std::move(narrow), kWeeks);
    CheckResult r = RunCheck(InlandMoistureCheck(), nt);
    EXPECT_EQ(r.state, CheckState::InvalidWorld);
    EXPECT_TRUE(Has(r, "inland band")) << r.detail.AsCStr();
    r = RunCheck(MoistureMonotonicCheck(), nt);
    EXPECT_EQ(r.state, CheckState::InvalidWorld);
    EXPECT_TRUE(Has(r, "inland band")) << r.detail.AsCStr();
    EXPECT_EQ(RunCheck(PrecipWeeksCheck(), nt).state, CheckState::InvalidWorld);
    EXPECT_EQ(RunCheck(OceanMoistureCheck(), nt).state, CheckState::MagnitudeMiss);   // ocean band exists (unscripted moisture is 0)

    // Lake belt at x=1..2: no land at distance 1..2, so no coast band.
    HWW::WeatherTerrain belt = StripTerrain();
    for (uint32_t y = 0; y < kH; ++y) { WST::SetLake(belt, 1, y); WST::SetLake(belt, 2, y); }
    auto bt = StripTrace(std::move(belt), Values());
    r = RunCheck(CoastMoistureCheck(), *bt);
    EXPECT_EQ(r.state, CheckState::InvalidWorld);
    EXPECT_TRUE(Has(r, "coast band")) << r.detail.AsCStr();
    r = RunCheck(PrecipWeeksCheck(), *bt);
    EXPECT_EQ(r.state, CheckState::InvalidWorld);
    EXPECT_TRUE(Has(r, "coast band")) << r.detail.AsCStr();
    EXPECT_EQ(RunCheck(MoistureMonotonicCheck(), *bt).state, CheckState::InvalidWorld);
}

namespace
{
// Single ocean cell on a 25x25 grid; bands scripted from an independent cube-distance reference.
void ExpectParityBands(uint32_t ox, uint32_t oy)
{
    constexpr uint32_t n = 25;
    HWW::WeatherTerrain t = WST::MakeFlatTerrain(n, n);
    WST::SetOcean(t, ox, oy);
    Dia::Geometry2D::HexTopology topo(n, n);
    std::vector<uint32_t> coast, inland;
    const uint32_t oc = oy * n + ox;
    for (uint32_t c = 0; c < n * n; ++c)
    {
        if (c == oc) continue;
        const uint32_t d = Dia::Geometry2D::HexTopology::Distance(topo.ToCoord(c), topo.ToCoord(oc));
        if (d >= 1 && d <= 2) coast.push_back(c);
        else if (d >= 8) inland.push_back(c);
    }
    ASSERT_EQ(coast.size(), 18u);   // 6 + 12 away from the edges
    Trace tr(std::move(t), kWeeks);
    tr.Script().DefineCells("coast", coast).DefineCells("inland", inland).DefineCells("ocean", {oc});
    tr.Script().SetRange(Moist(), "ocean", 1, kWeeks, 0.9f).SetRange(Moist(), "coast", 1, kWeeks, 0.7f)
        .SetRange(Moist(), "inland", 1, kWeeks, 0.3f);
    // Unscripted cells (distance 3..7) stay 0.0: any misclassified cell would move a mean.
    EXPECT_NEAR(RunCheck(OceanMoistureCheck(), tr).measured, 0.9, 1e-6);
    EXPECT_NEAR(RunCheck(CoastMoistureCheck(), tr).measured, 0.7, 1e-6);
    EXPECT_NEAR(RunCheck(InlandMoistureCheck(), tr).measured, 0.3, 1e-6);
    EXPECT_EQ(RunCheck(MoistureMonotonicCheck(), tr).state, CheckState::Pass);
}
}  // namespace

TEST(WeatherChecksT1, BandsExactForOddColumnOcean) { ExpectParityBands(13, 12); }
TEST(WeatherChecksT1, BandsExactForEvenColumnOcean) { ExpectParityBands(12, 12); }

// ---- guards, determinism, requirements --------------------------------------------------------------------------
TEST(WeatherChecksT1, ShortTraceIsPendingThroughGuards)
{
    for (const ICheck* c : ChecksT1::All())
    {
        auto tr = StripTrace(StripTerrain(), Values(), 10);
        const CheckResult r = RunCheck(*c, *tr);
        EXPECT_EQ(r.state, CheckState::Pending) << c->Id().AsChar();
        EXPECT_GT(r.detail.Length(), 0u);
    }
}

TEST(WeatherChecksT1, ShortTraceDirectCallIsPendingNeverFailOrPass)
{
    for (const ICheck* c : ChecksT1::All())
    {
        auto tr = StripTrace(StripTerrain(), Values(), 10);
        EXPECT_EQ(RunDirect(*c, *tr).state, CheckState::Pending) << c->Id().AsChar();
        auto missing = StripTrace(StripTerrain(), Values());
        missing->Script().RemoveWeek(Moist(), 30).RemoveWeek(Precip(), 30);
        EXPECT_EQ(RunDirect(*c, *missing).state, CheckState::Pending) << c->Id().AsChar();
    }
}

TEST(WeatherChecksT1, MissingLayerIsPendingThroughGuards)
{
    auto tr = StripTrace(StripTerrain(), Values());
    tr->Script().RemoveLayer(Moist());
    EXPECT_EQ(RunCheck(MoistureMonotonicCheck(), *tr).state, CheckState::Pending);
    EXPECT_EQ(RunCheck(PrecipWeeksCheck(), *tr).state, CheckState::Pass);   // precipitation is still there
}

TEST(WeatherChecksT1, NonWeatherTraceIsInvalidWorld)
{
    Draoi::HexWorld::SimRunner::Testing::ScriptedTrace plain(kW * kH, kWeeks);
    EXPECT_EQ(RunDirect(MoistureMonotonicCheck(), plain).state, CheckState::InvalidWorld);
}

TEST(WeatherChecksT1, EvaluatingTwiceIsBitIdentical)
{
    auto tr = StripTrace(StripTerrain(), Values());
    // Non-trivial per-week variation so the sums are not exact.
    tr->Script().Ramp(Moist(), "coast", 1, kWeeks, 0.31f, 0.93f).Ramp(Moist(), "inland", 1, kWeeks, 0.07f, 0.19f)
        .Ramp(Moist(), "ocean", 1, kWeeks, 0.77f, 0.97f);
    for (const ICheck* c : ChecksT1::All())
    {
        const CheckResult a = RunCheck(*c, *tr);
        const CheckResult b = RunCheck(*c, *tr);
        EXPECT_EQ(Bits(a.measured), Bits(b.measured)) << c->Id().AsChar();
        EXPECT_EQ(Bits(a.threshold), Bits(b.threshold));
        EXPECT_EQ(a.state, b.state);
        EXPECT_STREQ(a.detail.AsCStr(), b.detail.AsCStr());
    }
}

TEST(WeatherChecksT1, RequirementsMatchSpec)
{
    const std::vector<const ICheck*>& all = ChecksT1::All();
    ASSERT_EQ(all.size(), 5u);
    for (const ICheck* c : all)
    {
        const auto req = c->Requirements();
        EXPECT_EQ(req.minWeeks, 52u);
        EXPECT_EQ(req.firstWeek, 1u);
        EXPECT_FALSE(req.needsComparison);
        EXPECT_EQ(c->Test(), 1);
        const bool precip = c->Id() == Dia::Core::StringCRC("weather_testbed.t1.precip_weeks");
        ASSERT_EQ(req.layers.Size(), precip ? 2u : 1u) << c->Id().AsChar();   // precip_weeks also reads the wind
        EXPECT_TRUE(req.layers[0] == (precip ? Precip() : Moist())) << c->Id().AsChar();
        if (precip) EXPECT_TRUE(req.layers[1] == IdOf(WeatherLayer::WindDirection));
        const bool hard = precip || c->Id() == Dia::Core::StringCRC("weather_testbed.t1.moisture_monotonic");
        EXPECT_EQ(c->Kind(), hard ? CheckKind::Hard : CheckKind::Default);
    }
}

// Pass/fail rows for the shared harness (WeatherCheckRows.h).
std::vector<Draoi::HexWorld::SimRunner::Testing::CheckRow> RowsT1()
{
    using Draoi::HexWorld::SimRunner::Testing::CheckRow;
    auto pass = [] { return StripTrace(StripTerrain(), Values()); };
    return {
        CheckRow{"weather_testbed.t1.moisture_monotonic", pass, [] { Values v; v.coast = 0.95f; return StripTrace(StripTerrain(), v); }, nullptr, nullptr},
        CheckRow{"weather_testbed.t1.precip_weeks", pass, [] { Values v; v.coastWetWeeks = 5; return StripTrace(StripTerrain(), v); }, nullptr, nullptr},
        CheckRow{"weather_testbed.t1.ocean_moisture", pass, [] { Values v; v.ocean = 0.5f; return StripTrace(StripTerrain(), v); }, nullptr, nullptr},
        CheckRow{"weather_testbed.t1.coast_moisture", pass, [] { Values v; v.coast = 0.1f; return StripTrace(StripTerrain(), v); }, nullptr, nullptr},
        CheckRow{"weather_testbed.t1.inland_moisture", pass, [] { Values v; v.inland = 0.6f; return StripTrace(StripTerrain(), v); }, nullptr, nullptr},
    };
}

TEST(WeatherChecksT1, EveryIdHasAPassAndFailRowThatBehaves)
{
    const std::vector<std::string> problems = Draoi::HexWorld::SimRunner::Testing::HarnessProblems(ChecksT1::All(), RowsT1());
    for (const std::string& p : problems) ADD_FAILURE() << p;
    EXPECT_TRUE(problems.empty());
}
