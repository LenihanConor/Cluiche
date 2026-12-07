// Weather testbed Test 8 check tests (Feature 2): boundary inflow toggle (on = primary, off = comparison).
#include <gtest/gtest.h>

#include <Shared/Weather/WeatherTestbed/Testing/WeatherScriptedTrace.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedChecksT8.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedDistance.h>

#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DraoiHexWorldSimRunner/CheckGuards.h>
#include <DraoiHexWorldSimRunner/Testing/CheckHarness.h>

#include "WeatherCheckRows.h"

#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

using namespace CoW::WeatherTestbed;
using namespace CoW::WeatherTestbed::Testing;
namespace SR = Draoi::HexWorld::SimRunner;
using Dia::Geometry2D::kNoCell;

namespace
{
constexpr uint32_t kW = 21;
constexpr uint32_t kH = 21;
constexpr uint32_t kWeeks = 52;
constexpr float kNorth = 1.5707964f;       // direction 1: downwind = row - 1, upwind = row + 1
constexpr float kSouth = 4.712389f;        // direction 4: upwind = row - 1
constexpr float kSouthWest = 3.6651914f;   // direction 3 (210 deg)

uint32_t Idx(uint32_t x, uint32_t y) { return y * kW + x; }

std::vector<uint32_t> EdgeDistance(const Draoi::HexWorld::Weather::WeatherTerrain& t)
{
    Dia::Core::Containers::DynamicArray<uint32_t> d;
    EXPECT_TRUE(ComputeDistance(t, SourcePredicate::MapEdge, d));
    std::vector<uint32_t> v;
    for (uint32_t i = 0; i < d.Size(); ++i) v.push_back(d[i]);
    return v;
}

struct Spec
{
    float edgeValue = 0.5f;       // moisture of the bottom row (the upwind edge under a north wind), weeks 27..52
    float interiorValue = 0.5f;   // moisture of cells >= 8 from the edge, weeks 27..52
    float restValue = 0.5f;       // everything else
    float earlyEdge = 0.5f;       // bottom row, weeks 1..26
    float windAngle = kNorth;
    uint32_t w = kW, h = kH, weeks = kWeeks;
};

std::unique_ptr<WeatherScriptedTrace> MakeTrace(const Spec& s)
{
    auto trace = std::make_unique<WeatherScriptedTrace>(MakeFlatTerrain(s.w, s.h), s.weeks);
    const std::vector<uint32_t> dist = EdgeDistance(trace->Terrain());
    std::vector<uint32_t> all, edge, interior;
    for (uint32_t c = 0; c < s.w * s.h; ++c)
    {
        all.push_back(c);
        if (c / s.w == s.h - 1) edge.push_back(c);
        else if (dist[c] >= 8) interior.push_back(c);
    }
    trace->Script().DefineCells("all", all);
    trace->Script().DefineCells("edge", edge);
    trace->Script().DefineCells("interior", interior);
    const SR::LayerId m = IdOf(WeatherLayer::Moisture);
    trace->Script().SetRange(m, "all", 1, s.weeks, s.restValue);
    trace->Script().SetRange(m, "interior", 1, s.weeks, s.interiorValue);
    if (!edge.empty())
    {
        trace->Script().SetRange(m, "edge", 1, s.weeks, s.edgeValue);
        trace->Script().SetRange(m, "edge", 1, std::min<uint32_t>(26, s.weeks), s.earlyEdge);
    }
    trace->Script().SetRange(IdOf(WeatherLayer::WindDirection), "all", 1, s.weeks, s.windAngle);
    return trace;
}

SR::CheckResult Eval(const SR::ICheck& c, const WeatherScriptedTrace& on, const WeatherScriptedTrace* off)
{
    const SR::WorldInfo world;
    const SR::CheckInputs in{on, off, world};
    return SR::EvaluateWithGuards(c, in);
}
SR::CheckResult EvalDirect(const SR::ICheck& c, const WeatherScriptedTrace& on, const WeatherScriptedTrace* off)
{
    const SR::WorldInfo world;
    const SR::CheckInputs in{on, off, world};
    return c.Evaluate(in);
}

std::vector<uint32_t> Upwind(const IWeatherTrace& t, uint32_t band = 2)
{
    Dia::Core::Containers::DynamicArray<uint32_t> out;
    const bool ok = ChecksT8::FindUpwindEdgeCells(t, band, out);
    EXPECT_TRUE(ok);
    std::vector<uint32_t> v;
    for (uint32_t i = 0; i < out.Size(); ++i) v.push_back(out[i]);
    return v;
}

const ChecksT8::ToggleEffective   kToggle;
const ChecksT8::EdgeOnGtOff       kGt;
const ChecksT8::InteriorTolerance kInterior;

// on edge 0.75 vs off edge 0.5: the pass case for the two Hard checks.
Spec OnHigh() { Spec s; s.edgeValue = 0.75f; return s; }
}  // namespace

// --- upwind-edge set ------------------------------------------------------------------------------------------------

TEST(WeatherChecksT8, UpwindEdgeSetUnderANorthWindIsTheBottomRow)
{
    auto on = MakeTrace(Spec());
    const std::vector<uint32_t> cells = Upwind(*on);
    ASSERT_EQ(cells.size(), kW);
    for (uint32_t x = 0; x < kW; ++x) EXPECT_EQ(cells[x], Idx(x, kH - 1));
}

TEST(WeatherChecksT8, UpwindEdgeSetUsesTheFinalWeekOfTheOnRun)
{
    auto on = MakeTrace(Spec());
    std::vector<uint32_t> all;
    for (uint32_t c = 0; c < kW * kH; ++c) all.push_back(c);
    on->Script().DefineCells("all2", all);
    on->Script().Set(IdOf(WeatherLayer::WindDirection), "all2", kWeeks, kSouth);   // weeks 1..51 stay north
    const std::vector<uint32_t> cells = Upwind(*on);
    ASSERT_EQ(cells.size(), kW);
    for (uint32_t x = 0; x < kW; ++x) EXPECT_EQ(cells[x], Idx(x, 0));
}

TEST(WeatherChecksT8, UpwindEdgeSetIsExactlyTheNearEdgeCellsWithAnOffMapUpwindNeighbour)
{
    Spec s;
    s.windAngle = kSouthWest;   // direction 3: upwind is NE (0)
    auto on = MakeTrace(s);
    const std::vector<uint32_t> cells = Upwind(*on);
    const Dia::Geometry2D::HexTopology topo(kW, kH);
    const std::vector<uint32_t> dist = EdgeDistance(on->Terrain());
    std::vector<uint32_t> expected;
    for (uint32_t c = 0; c < kW * kH; ++c)
        if (dist[c] <= 2 && topo.NeighbourAt(c, (3 + 3) % 6) == kNoCell) expected.push_back(c);
    EXPECT_FALSE(expected.empty());
    EXPECT_EQ(cells, expected);
}

TEST(WeatherChecksT8, UpwindEdgeBandComesFromTheParameter)
{
    Spec s;
    s.windAngle = kSouthWest;
    auto on = MakeTrace(s);
    const std::vector<uint32_t> narrow = Upwind(*on, 0);
    const std::vector<uint32_t> wide = Upwind(*on, 2);
    EXPECT_LE(narrow.size(), wide.size());
}

TEST(WeatherChecksT8, UpwindEdgeFinderRejectsMissingWindOrInconsistentTerrain)
{
    auto on = MakeTrace(Spec());
    on->Script().RemoveWeek(IdOf(WeatherLayer::WindDirection), kWeeks);
    Dia::Core::Containers::DynamicArray<uint32_t> out;
    EXPECT_FALSE(ChecksT8::FindUpwindEdgeCells(*on, 2, out));
    EXPECT_EQ(out.Size(), 0u);

    auto bad = MakeTrace(Spec());
    bad->MutableTerrain().elevation.RemoveAll();
    EXPECT_FALSE(ChecksT8::FindUpwindEdgeCells(*bad, 2, out));
}

// --- t8.toggle_effective --------------------------------------------------------------------------------------------

TEST(WeatherChecksT8, ToggleEffectivePassesWhenTheMeansDiffer)
{
    auto on = MakeTrace(OnHigh());
    auto off = MakeTrace(Spec());
    const SR::CheckResult r = Eval(kToggle, *on, off.get());
    EXPECT_EQ(r.state, SR::CheckState::Pass);
    EXPECT_NEAR(r.measured, 0.25, 1e-9);
    EXPECT_EQ(r.threshold, 0.01);
    EXPECT_GT(r.detail.Length(), 0u);
    EXPECT_EQ(r.kind, SR::CheckKind::Hard);
    EXPECT_EQ(r.test, 8);
}

TEST(WeatherChecksT8, ToggleEffectiveFailsWhenTheRunsAreIdentical)
{
    auto on = MakeTrace(Spec());
    auto off = MakeTrace(Spec());
    const SR::CheckResult r = Eval(kToggle, *on, off.get());
    EXPECT_EQ(r.state, SR::CheckState::Fail);
    EXPECT_EQ(r.measured, 0.0);
    EXPECT_STREQ(r.reopenSection.AsCStr(), ChecksT8::kReopen);
    EXPECT_GT(r.detail.Length(), 0u);
}

TEST(WeatherChecksT8, ToggleEffectiveIsSignInsensitive)
{
    Spec lower;
    lower.edgeValue = 0.25f;
    auto on = MakeTrace(lower);
    auto off = MakeTrace(Spec());
    EXPECT_EQ(Eval(kToggle, *on, off.get()).state, SR::CheckState::Pass);
}

TEST(WeatherChecksT8, ToggleEffectiveBoundaryIsInclusive)
{
    ChecksT8::T8Thresholds th;
    th.toggleMinDifference = 0.25;   // exactly the difference of 0.75 vs 0.5
    auto on = MakeTrace(OnHigh());
    auto off = MakeTrace(Spec());
    EXPECT_EQ(Eval(ChecksT8::ToggleEffective(th), *on, off.get()).state, SR::CheckState::Pass);
    th.toggleMinDifference = 0.2500001;
    EXPECT_EQ(Eval(ChecksT8::ToggleEffective(th), *on, off.get()).state, SR::CheckState::Fail);
}

TEST(WeatherChecksT8, ToggleEffectiveOnlyLooksAtWeeks27To52)
{
    Spec early = OnHigh();
    early.earlyEdge = 0.0f;   // weeks 1..26 differ a lot, weeks 27..52 identical below
    early.edgeValue = 0.5f;
    Spec offSpec;
    offSpec.earlyEdge = 1.0f;
    auto on = MakeTrace(early);
    auto off = MakeTrace(offSpec);
    EXPECT_EQ(Eval(kToggle, *on, off.get()).state, SR::CheckState::Fail);
}

TEST(WeatherChecksT8, ToggleEffectiveUsesTheEdgeSetOfTheOnRunForBothRuns)
{
    // The off run has a south wind (its own edge set would be the top row); the on run's set (bottom row) is used.
    Spec offSpec;
    offSpec.windAngle = kSouth;
    offSpec.edgeValue = 0.5f;
    auto on = MakeTrace(OnHigh());
    auto off = MakeTrace(offSpec);
    const SR::CheckResult r = Eval(kToggle, *on, off.get());
    EXPECT_EQ(r.state, SR::CheckState::Pass);
    EXPECT_NEAR(r.measured, 0.25, 1e-9);
}

// --- t8.edge_on_gt_off ----------------------------------------------------------------------------------------------

TEST(WeatherChecksT8, EdgeOnGtOffPassesWhenOnIsHigher)
{
    auto on = MakeTrace(OnHigh());
    auto off = MakeTrace(Spec());
    const SR::CheckResult r = Eval(kGt, *on, off.get());
    EXPECT_EQ(r.state, SR::CheckState::Pass);
    EXPECT_NEAR(r.measured, 0.25, 1e-9);
    EXPECT_GT(r.detail.Length(), 0u);
}

TEST(WeatherChecksT8, EdgeOnGtOffFailsWhenOffIsHigher)
{
    Spec low;
    low.edgeValue = 0.25f;
    auto on = MakeTrace(low);
    auto off = MakeTrace(Spec());
    const SR::CheckResult r = Eval(kGt, *on, off.get());
    EXPECT_EQ(r.state, SR::CheckState::Fail);
    EXPECT_LT(r.measured, 0.0);
    EXPECT_STREQ(r.reopenSection.AsCStr(), ChecksT8::kReopen);
}

TEST(WeatherChecksT8, EdgeOnGtOffEqualMeansFail)
{
    auto on = MakeTrace(Spec());
    auto off = MakeTrace(Spec());
    const SR::CheckResult r = Eval(kGt, *on, off.get());
    EXPECT_EQ(r.state, SR::CheckState::Fail);
    EXPECT_EQ(r.measured, 0.0);
}

// --- t8.interior_tolerance ------------------------------------------------------------------------------------------

TEST(WeatherChecksT8, InteriorTolerancePassesWhenInteriorIsUnchanged)
{
    auto on = MakeTrace(OnHigh());   // only the edge differs
    auto off = MakeTrace(Spec());
    const SR::CheckResult r = Eval(kInterior, *on, off.get());
    EXPECT_EQ(r.state, SR::CheckState::Pass);
    EXPECT_EQ(r.measured, 0.0);
    EXPECT_EQ(r.threshold, 0.05);
    EXPECT_EQ(r.kind, SR::CheckKind::Default);
    EXPECT_EQ(r.reopenSection.Length(), 0u);
    EXPECT_GT(r.detail.Length(), 0u);
}

TEST(WeatherChecksT8, InteriorToleranceMagnitudeMissWhenInteriorDiffers)
{
    Spec s;
    s.interiorValue = 0.75f;
    auto on = MakeTrace(s);
    auto off = MakeTrace(Spec());
    const SR::CheckResult r = Eval(kInterior, *on, off.get());
    EXPECT_EQ(r.state, SR::CheckState::MagnitudeMiss);
    EXPECT_NEAR(r.measured, 0.25, 1e-9);
    EXPECT_EQ(r.threshold, 0.05);
    EXPECT_EQ(r.reopenSection.Length(), 0u);
}

TEST(WeatherChecksT8, InteriorToleranceUsesAbsoluteDifferenceAndInclusiveBoundary)
{
    Spec s;
    s.interiorValue = 0.25f;   // on lower than off: the absolute difference is still 0.25
    auto on = MakeTrace(s);
    auto off = MakeTrace(Spec());
    ChecksT8::T8Thresholds th;
    th.interiorTolerance = 0.25;
    EXPECT_EQ(Eval(ChecksT8::InteriorTolerance(th), *on, off.get()).state, SR::CheckState::Pass);
    th.interiorTolerance = 0.2499;
    EXPECT_EQ(Eval(ChecksT8::InteriorTolerance(th), *on, off.get()).state, SR::CheckState::MagnitudeMiss);
}

TEST(WeatherChecksT8, InteriorToleranceIgnoresNonInteriorCells)
{
    Spec s;
    s.restValue = 0.75f;   // everything outside the interior band differs, interior equal
    s.interiorValue = 0.5f;
    auto on = MakeTrace(s);
    auto off = MakeTrace(Spec());
    EXPECT_EQ(Eval(kInterior, *on, off.get()).state, SR::CheckState::Pass);
}

TEST(WeatherChecksT8, InteriorBandComesFromTheParameter)
{
    Spec s;
    s.restValue = 0.75f;
    s.interiorValue = 0.5f;
    auto on = MakeTrace(s);
    auto off = MakeTrace(Spec());
    ChecksT8::T8Thresholds th;
    th.interiorMinDistance = 1;   // now includes cells with a difference
    EXPECT_EQ(Eval(ChecksT8::InteriorTolerance(th), *on, off.get()).state, SR::CheckState::MagnitudeMiss);
}

// --- empty bands, Pending, direct calls ----------------------------------------------------------------------------

TEST(WeatherChecksT8, SmallMapHasNoInteriorBandSoInteriorToleranceIsInvalidWorld)
{
    Spec s;
    s.w = 9;
    s.h = 9;
    auto on = MakeTrace(s);
    auto off = MakeTrace(s);
    const SR::CheckResult r = Eval(kInterior, *on, off.get());
    EXPECT_EQ(r.state, SR::CheckState::InvalidWorld);
    EXPECT_GT(r.detail.Length(), 0u);
    EXPECT_EQ(r.reopenSection.Length(), 0u);
}

TEST(WeatherChecksT8, NoUpwindEdgeCellsIsInvalidWorldForTheHardChecks)
{
    // Every cell within 2 of the edge gets a direction whose upwind neighbour is on the map.
    auto on = MakeTrace(OnHigh());
    auto off = MakeTrace(Spec());
    const Dia::Geometry2D::HexTopology topo(kW, kH);
    const std::vector<uint32_t> dist = EdgeDistance(on->Terrain());
    for (uint32_t c = 0; c < kW * kH; ++c)
    {
        if (dist[c] > 2) continue;
        for (uint32_t d = 0; d < 6; ++d)
        {
            if (topo.NeighbourAt(c, (d + 3) % 6) == kNoCell) continue;
            const std::string set = "wind" + std::to_string(c);
            on->Script().DefineCells(set, {c});
            const float angle = static_cast<float>((30.0 + 60.0 * d) * 3.14159265358979323846 / 180.0);
            on->Script().Set(IdOf(WeatherLayer::WindDirection), set, kWeeks, angle);
            break;
        }
    }
    EXPECT_TRUE(Upwind(*on).empty());
    for (const SR::ICheck* c : {static_cast<const SR::ICheck*>(&kToggle), static_cast<const SR::ICheck*>(&kGt)})
    {
        const SR::CheckResult r = Eval(*c, *on, off.get());
        EXPECT_EQ(r.state, SR::CheckState::InvalidWorld);
        EXPECT_GT(r.detail.Length(), 0u);
        EXPECT_EQ(r.reopenSection.Length(), 0u);
    }
}

TEST(WeatherChecksT8, ShortTraceIsPendingThroughTheGuards)
{
    Spec shortSpec = OnHigh();
    shortSpec.weeks = 30;
    auto shortOn = MakeTrace(shortSpec);
    auto full = MakeTrace(Spec());
    for (const SR::ICheck* c : ChecksT8::All())
    {
        EXPECT_EQ(Eval(*c, *shortOn, full.get()).state, SR::CheckState::Pending) << c->Id().AsChar();
        EXPECT_EQ(EvalDirect(*c, *shortOn, full.get()).state == SR::CheckState::Fail, false);
    }
}

TEST(WeatherChecksT8, MissingMoistureOrWindLayerIsPendingThroughTheGuards)
{
    auto off = MakeTrace(Spec());
    auto noMoisture = MakeTrace(Spec());
    noMoisture->Script().RemoveLayer(IdOf(WeatherLayer::Moisture));
    auto noWind = MakeTrace(Spec());
    noWind->Script().RemoveLayer(IdOf(WeatherLayer::WindDirection));
    for (const SR::ICheck* c : ChecksT8::All())
    {
        EXPECT_EQ(Eval(*c, *noMoisture, off.get()).state, SR::CheckState::Pending);
        EXPECT_EQ(Eval(*c, *noWind, off.get()).state, SR::CheckState::Pending);
    }
}

TEST(WeatherChecksT8, MissingComparisonIsPending)
{
    auto on = MakeTrace(OnHigh());
    for (const SR::ICheck* c : ChecksT8::All())
    {
        EXPECT_EQ(Eval(*c, *on, nullptr).state, SR::CheckState::Pending);
        EXPECT_EQ(EvalDirect(*c, *on, nullptr).state, SR::CheckState::Pending);
    }
}

TEST(WeatherChecksT8, DirectCallsOnMissingDataAreInvalidWorldNotFail)
{
    auto on = MakeTrace(OnHigh());
    auto noMoisture = MakeTrace(Spec());
    noMoisture->Script().RemoveLayer(IdOf(WeatherLayer::Moisture));
    auto noWind = MakeTrace(OnHigh());
    noWind->Script().RemoveLayer(IdOf(WeatherLayer::WindDirection));
    for (const SR::ICheck* c : ChecksT8::All())
    {
        EXPECT_EQ(EvalDirect(*c, *on, noMoisture.get()).state, SR::CheckState::InvalidWorld) << c->Id().AsChar();
        // interior_tolerance does not use the wind field.
        if (c->Kind() == SR::CheckKind::Hard)
            EXPECT_EQ(EvalDirect(*c, *noWind, on.get()).state, SR::CheckState::InvalidWorld) << c->Id().AsChar();
    }
}

TEST(WeatherChecksT8, MismatchedTerrainSizesAreInvalidWorld)
{
    auto on = MakeTrace(OnHigh());
    Spec small;
    small.w = 15;
    small.h = 15;
    auto off = MakeTrace(small);
    for (const SR::ICheck* c : ChecksT8::All())
        EXPECT_EQ(EvalDirect(*c, *on, off.get()).state, SR::CheckState::InvalidWorld) << c->Id().AsChar();
}

TEST(WeatherChecksT8, ResultsAreBitIdenticalAcrossEvaluations)
{
    Spec a;
    a.edgeValue = 0.71f;
    a.interiorValue = 0.53f;
    Spec b;
    b.edgeValue = 0.37f;
    auto on = MakeTrace(a);
    auto off = MakeTrace(b);
    for (const SR::ICheck* c : ChecksT8::All())
    {
        const SR::CheckResult r1 = Eval(*c, *on, off.get());
        const SR::CheckResult r2 = Eval(*c, *on, off.get());
        EXPECT_EQ(r1.state, r2.state);
        EXPECT_EQ(std::memcmp(&r1.measured, &r2.measured, sizeof(double)), 0);
    }
}

TEST(WeatherChecksT8, IdsKindsAndRequirements)
{
    const auto& all = ChecksT8::All();
    ASSERT_EQ(all.size(), 3u);
    const char* ids[] = {"weather_testbed.t8.toggle_effective", "weather_testbed.t8.edge_on_gt_off",
                         "weather_testbed.t8.interior_tolerance"};
    for (size_t i = 0; i < 3; ++i)
    {
        EXPECT_EQ(all[i]->Id(), Dia::Core::StringCRC(ids[i]));
        EXPECT_EQ(all[i]->Test(), 8);
        EXPECT_EQ(all[i]->Kind(), i == 2 ? SR::CheckKind::Default : SR::CheckKind::Hard);
        const SR::CheckRequirements req = all[i]->Requirements();
        EXPECT_EQ(req.minWeeks, 52u);
        EXPECT_EQ(req.firstWeek, 27u);
        EXPECT_TRUE(req.needsComparison);
        bool moisture = false, wind = false;
        for (unsigned l = 0; l < req.layers.Size(); ++l)
        {
            moisture |= req.layers[l] == IdOf(WeatherLayer::Moisture);
            wind |= req.layers[l] == IdOf(WeatherLayer::WindDirection);
        }
        EXPECT_TRUE(moisture);
        EXPECT_TRUE(wind);
    }
}

TEST(WeatherChecksT8, NonWeatherTraceIsInvalidWorld)
{
    SR::Testing::ScriptedTrace scripted(4, 52);
    const SR::WorldInfo world;
    const SR::CheckInputs in{scripted, &scripted, world};
    EXPECT_EQ(kToggle.Evaluate(in).state, SR::CheckState::InvalidWorld);
}

// Pass/fail rows for the shared harness (WeatherCheckRows.h). The primary is the "on" run, the comparison the "off" run.
// CheckRow order: id, passTrace (on), failTrace (on), passComparison (off), failComparison (off).
std::vector<Draoi::HexWorld::SimRunner::Testing::CheckRow> RowsT8()
{
    using SR::Testing::CheckRow;
    Spec interiorOff;
    interiorOff.interiorValue = 0.75f;
    Spec low;
    low.edgeValue = 0.25f;
    auto make = [](Spec s) { return [s] { return MakeTrace(s); }; };
    return {
        CheckRow{"weather_testbed.t8.toggle_effective", make(OnHigh()), make(Spec()), make(Spec()), make(Spec())},
        CheckRow{"weather_testbed.t8.edge_on_gt_off", make(OnHigh()), make(low), make(Spec()), make(Spec())},
        CheckRow{"weather_testbed.t8.interior_tolerance", make(OnHigh()), make(interiorOff), make(Spec()), make(Spec())},
    };
}

TEST(WeatherChecksT8, EveryCheckHasAPassAndFailRowThatBehaves)
{
    const std::vector<std::string> problems = SR::Testing::HarnessProblems(ChecksT8::All(), RowsT8());
    for (const std::string& p : problems) ADD_FAILURE() << p;
    EXPECT_TRUE(problems.empty());
}

TEST(WeatherChecksT8, HardFailCarriesTheSpecReopenSection)
{
    for (const SR::ICheck* c : ChecksT8::All())
    {
        if (c->Kind() != SR::CheckKind::Hard) continue;
        Spec low;
        low.edgeValue = 0.25f;
        auto on = MakeTrace(c->Id() == Dia::Core::StringCRC("weather_testbed.t8.toggle_effective") ? Spec() : low);
        auto off = MakeTrace(Spec());
        const SR::CheckResult fail = Eval(*c, *on, off.get());
        EXPECT_EQ(fail.state, SR::CheckState::Fail) << c->Id().AsChar();
        EXPECT_STREQ(fail.reopenSection.AsCStr(), ChecksT8::kReopen);
    }
}
