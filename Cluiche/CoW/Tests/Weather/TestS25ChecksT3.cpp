// Weather testbed Test 3 check tests (Feature 2): the storm after release.
#include <gtest/gtest.h>

#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DraoiHexWorldSimRunner/CheckGuards.h>
#include <DraoiHexWorldSimRunner/Testing/CheckHarness.h>

#include "WeatherCheckRows.h"
#include <DraoiHexWorldSimRunner/Testing/ScriptedTrace.h>
#include <Testbeds/WeatherTestbed/WeatherTestbedReopen.h>
#include <Testbeds/WeatherTestbed/Testing/WeatherScriptedTrace.h>
#include <Testbeds/WeatherTestbed/WeatherTestbedChecksT3.h>

#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace
{
using namespace CoW::WeatherTestbed;
using namespace Draoi::HexWorld::SimRunner;
using CoW::WeatherTestbed::Testing::WeatherScriptedTrace;
using Dia::Geometry2D::HexTopology;

constexpr uint32_t kW = 16;
constexpr uint32_t kH = 16;
constexpr uint32_t kNone = 0xFFFFFFFFu;
constexpr uint32_t kWeeks = 26;
constexpr uint32_t kRelease = 4;
constexpr float kCalm = 0.9f;
constexpr double kPi = 3.14159265358979323846;

uint32_t Cell(uint32_t col, uint32_t row) { return row * kW + col; }

uint32_t Steps(uint32_t a, uint32_t b)
{
    HexTopology topo(static_cast<int>(kW), static_cast<int>(kH));
    return HexTopology::Distance(topo.ToCoord(a), topo.ToCoord(b));
}

// A storm scenario: one single-cell cluster per week (kNone = none that week), optional constant second cluster.
struct Scn
{
    uint32_t weeks = kWeeks;
    uint32_t release = kRelease;
    uint32_t spawn = 0;
    uint32_t second = kNone;            // constant second cluster cell (pressure 0.1)
    std::vector<uint32_t> centre;       // weeks entries
    std::vector<float>    pressure;     // weeks entries
};

// Held at col 2 through the release week, then one column east per week for ten weeks, then held at col 12.
// Pressure deepens from 0.2 to 0.05 (intensifies; the peak is the last week).
Scn BaseScn()
{
    Scn s;
    s.spawn = Cell(2, 8);
    for (uint32_t w = 1; w <= s.weeks; ++w)
    {
        uint32_t col = 2;
        if (w > kRelease) { col = 2 + std::min(w - kRelease, 10u); }
        s.centre.push_back(Cell(col, 8));
        s.pressure.push_back(0.2f - 0.15f * float(w - 1) / float(s.weeks - 1));
    }
    return s;
}

std::unique_ptr<WeatherScriptedTrace> Build(const Scn& s, bool withWind = true)
{
    auto t = std::make_unique<WeatherScriptedTrace>(CoW::WeatherTestbed::Testing::MakeFlatTerrain(kW, kH), s.weeks);
    auto& sc = t->Script();
    sc.DefineCellRange("all", 0, kW * kH);
    sc.SetRange(IdOf(WeatherLayer::Pressure), "all", 1, s.weeks, kCalm);
    for (uint32_t w = 1; w <= s.weeks; ++w)
    {
        if (s.centre[w - 1] != kNone)
        {
            const std::string name = "s" + std::to_string(w);
            sc.DefineCells(name, {s.centre[w - 1]});
            sc.Set(IdOf(WeatherLayer::Pressure), name, w, s.pressure[w - 1]);
        }
    }
    if (s.second != kNone)
    {
        sc.DefineCells("second", {s.second});
        sc.SetRange(IdOf(WeatherLayer::Pressure), "second", 1, s.weeks, 0.1f);
    }
    (void)withWind;
    t->MutableSetup().stormReleaseWeek = s.release;
    t->MutableSetup().stormSpawnCell = s.spawn;
    t->MutableSetup().holdWeeks = s.release - 1;
    return t;
}

// Sets `count` of the centre's neighbours (ascending direction) to wind that points at the centre, rotated by offsetDeg;
// the rest to wind pointing away.
void SetConvergence(WeatherScriptedTrace& t, uint32_t week, uint32_t centre, uint32_t count, double offsetDeg = 0.0)
{
    HexTopology topo(static_cast<int>(kW), static_cast<int>(kH));
    for (uint32_t d = 0; d < 6; ++d)
    {
        const uint32_t nb = topo.NeighbourAt(centre, d);
        ASSERT_NE(nb, Dia::Geometry2D::kNoCell);
        const uint32_t toward = (d + 3) % 6;
        double deg = 30.0 + 60.0 * double(toward);
        if (d < count) { deg += offsetDeg; } else { deg += 180.0; }
        const double rad = std::fmod(std::fmod(deg, 360.0) + 360.0, 360.0) * kPi / 180.0;
        const std::string name = "wn" + std::to_string(week) + "_" + std::to_string(d);
        t.Script().DefineCells(name, {nb});
        t.Script().Set(IdOf(WeatherLayer::WindDirection), name, week, static_cast<float>(rad));
    }
}

// Pass scenario with wind converging on the peak (last) week.
std::unique_ptr<WeatherScriptedTrace> PassTrace()
{
    const Scn s = BaseScn();
    auto t = Build(s);
    SetConvergence(*t, s.weeks, s.centre[s.weeks - 1], 6);
    return t;
}

CheckResult Eval(const ICheck& c, const WeatherScriptedTrace& t)
{
    const WorldInfo world;
    return EvaluateWithGuards(c, CheckInputs{t, nullptr, world});
}

CheckResult Direct(const ICheck& c, const WeatherScriptedTrace& t)
{
    const WorldInfo world;
    return c.Evaluate(CheckInputs{t, nullptr, world});
}

const char* IdStr(const ICheck& c) { return c.Id().AsChar(); }

// ---- structure ---------------------------------------------------------------------------------------------------

TEST(WeatherChecksT3, AllListsFiveChecksWithKinds)
{
    const auto& all = ChecksT3::All();
    ASSERT_EQ(all.size(), 5u);
    const char* ids[] = {"weather_testbed.t3.centre_moves", "weather_testbed.t3.wind_converges",
                         "weather_testbed.t3.not_stationary", "weather_testbed.t3.ends_or_intensifies",
                         "weather_testbed.t3.travel_5_cells"};
    for (size_t i = 0; i < 5; ++i)
    {
        EXPECT_EQ(all[i]->Id(), Dia::Core::StringCRC(ids[i]));
        EXPECT_EQ(all[i]->Test(), 3);
        EXPECT_EQ(all[i]->Kind(), i == 4 ? CheckKind::Default : CheckKind::Hard);
        const CheckRequirements r = all[i]->Requirements();
        EXPECT_EQ(r.minWeeks, 23u);
        EXPECT_EQ(r.firstWeek, 1u);
        EXPECT_FALSE(r.needsComparison);
        EXPECT_GE(r.layers.Size(), 1u);
    }
}

TEST(WeatherChecksT3, RequirementsLayers)
{
    const T3WindConverges wind;
    const T3CentreMoves moves;
    EXPECT_EQ(wind.Requirements().layers.Size(), 2u);
    EXPECT_EQ(moves.Requirements().layers.Size(), 1u);
    EXPECT_EQ(moves.Requirements().layers[0u], IdOf(WeatherLayer::Pressure));
}

TEST(WeatherChecksT3, EveryCheckHasAPassAndFailRowThatBehaves)
{
    ASSERT_EQ(ChecksT3::All().size(), 5u);
    const std::vector<std::string> problems = Draoi::HexWorld::SimRunner::Testing::HarnessProblems(ChecksT3::All(), RowsT3());
    for (const std::string& p : problems) ADD_FAILURE() << p;
    EXPECT_TRUE(problems.empty());
}

// ---- centre_moves ------------------------------------------------------------------------------------------------

TEST(WeatherChecksT3, CentreMovesPassesWhenHeldBeforeReleaseAndMovingAfter)
{
    const T3CentreMoves c;
    const CheckResult r = Eval(c, *PassTrace());
    EXPECT_EQ(r.state, CheckState::Pass) << r.detail.AsCStr();
    EXPECT_EQ(r.id, c.Id());
    EXPECT_EQ(r.test, 3);
}

TEST(WeatherChecksT3, CentreMovesFailsWhenStationaryAfterReleaseEvenIfItMovedBefore)
{
    Scn s = BaseScn();
    for (uint32_t w = 1; w <= s.weeks; ++w)
    {
        uint32_t col = (w <= kRelease) ? 2 + (w - 1) : 2 + (kRelease - 1);   // moves before release, frozen after
        s.centre[w - 1] = Cell(col, 8);
    }
    s.spawn = Cell(2 + kRelease - 1, 8);
    const T3CentreMoves c;
    const CheckResult r = Eval(c, *Build(s));
    EXPECT_EQ(r.state, CheckState::Fail) << r.detail.AsCStr();
    EXPECT_STREQ(r.reopenSection.AsCStr(), CoW::WeatherTestbed::Reopen::kA4S2);
    EXPECT_GT(r.detail.Length(), 0u);
}

TEST(WeatherChecksT3, CentreMovesBoundaryOneMoveInSixWeeksPasses)
{
    Scn s = BaseScn();
    for (uint32_t w = kRelease + 1; w <= s.weeks; ++w) { s.centre[w - 1] = Cell(2, 8); }
    s.centre[kRelease + 5] = Cell(3, 8);   // only week release+6 differs
    const T3CentreMoves c;
    EXPECT_EQ(Eval(c, *Build(s)).state, CheckState::Pass);
    s.centre[kRelease + 5] = Cell(2, 8);
    s.centre[kRelease + 6] = Cell(3, 8);   // release+7 is outside the six-week window
    EXPECT_EQ(Eval(c, *Build(s)).state, CheckState::Fail);
}

TEST(WeatherChecksT3, CentreMovesFollowsTheClusterNearestTheSpawnCell)
{
    Scn s = BaseScn();
    s.second = Cell(2, 14);   // constant, stationary second cluster far from the moving storm
    const T3CentreMoves c;
    s.spawn = Cell(2, 8);
    EXPECT_EQ(Eval(c, *Build(s)).state, CheckState::Pass);
    s.spawn = Cell(2, 13);    // nearest the stationary cluster
    EXPECT_EQ(Eval(c, *Build(s)).state, CheckState::Fail);
}

// ---- wind_converges ----------------------------------------------------------------------------------------------

TEST(WeatherChecksT3, WindConvergesPassesWhenAllSixPointAtCentre)
{
    const T3WindConverges c;
    const CheckResult r = Eval(c, *PassTrace());
    EXPECT_EQ(r.state, CheckState::Pass) << r.detail.AsCStr();
}

TEST(WeatherChecksT3, WindConvergesFailsOnUnscriptedWind)
{
    const T3WindConverges c;
    const CheckResult r = Eval(c, *Build(BaseScn()));
    EXPECT_EQ(r.state, CheckState::Fail) << r.detail.AsCStr();
    EXPECT_STREQ(r.reopenSection.AsCStr(), CoW::WeatherTestbed::Reopen::kA4S2);
}

TEST(WeatherChecksT3, WindConvergesBoundaryFourOfSixPassesThreeFails)
{
    const T3WindConverges c;
    const Scn s = BaseScn();
    auto four = Build(s);
    SetConvergence(*four, s.weeks, s.centre[s.weeks - 1], 4);
    EXPECT_EQ(Eval(c, *four).state, CheckState::Pass);
    auto three = Build(s);
    SetConvergence(*three, s.weeks, s.centre[s.weeks - 1], 3);
    EXPECT_EQ(Eval(c, *three).state, CheckState::Fail);
}

TEST(WeatherChecksT3, WindConvergesAngleBoundary)
{
    const T3WindConverges c;
    const Scn s = BaseScn();
    auto in = Build(s);
    SetConvergence(*in, s.weeks, s.centre[s.weeks - 1], 6, 55.0);
    EXPECT_EQ(Eval(c, *in).state, CheckState::Pass);
    auto out = Build(s);
    SetConvergence(*out, s.weeks, s.centre[s.weeks - 1], 6, 65.0);
    EXPECT_EQ(Eval(c, *out).state, CheckState::Fail);
}

TEST(WeatherChecksT3, WindConvergesUsesThePeakWeekNotTheLastWeek)
{
    // The deepest pressure is at release+5; wind converges there only.
    Scn s = BaseScn();
    for (uint32_t w = 1; w <= s.weeks; ++w) { s.pressure[w - 1] = 0.25f; }
    const uint32_t peak = kRelease + 5;
    s.pressure[peak - 1] = 0.05f;
    const T3WindConverges c;
    auto t = Build(s);
    SetConvergence(*t, peak, s.centre[peak - 1], 6);
    EXPECT_EQ(Eval(c, *t).state, CheckState::Pass);
    auto last = Build(s);
    SetConvergence(*last, s.weeks, s.centre[s.weeks - 1], 6);
    EXPECT_EQ(Eval(c, *last).state, CheckState::Fail);
}

TEST(WeatherChecksT3, WindConvergesPeakTiesGoToTheEarliestWeek)
{
    Scn s = BaseScn();
    for (uint32_t w = 1; w <= s.weeks; ++w) { s.pressure[w - 1] = 0.2f; }
    const T3WindConverges c;
    auto t = Build(s);
    SetConvergence(*t, kRelease + 1, s.centre[kRelease], 6);   // first post-release week
    EXPECT_EQ(Eval(c, *t).state, CheckState::Pass);
}

TEST(WeatherChecksT3, WindConvergesIgnoresPreReleasePressureDepth)
{
    // Deepest pressure of the whole trace is before release; the peak must still come from after release.
    Scn s = BaseScn();
    for (uint32_t w = 1; w <= s.weeks; ++w) { s.pressure[w - 1] = 0.25f; }
    s.pressure[0] = 0.01f;
    s.pressure[kRelease + 2] = 0.1f;   // post-release peak: week release+3
    const T3WindConverges c;
    auto t = Build(s);
    SetConvergence(*t, kRelease + 3, s.centre[kRelease + 2], 6);
    EXPECT_EQ(Eval(c, *t).state, CheckState::Pass);
}

// ---- not_stationary ----------------------------------------------------------------------------------------------

TEST(WeatherChecksT3, NotStationaryPassesWhenMoving)
{
    const T3NotStationary c;
    EXPECT_EQ(Eval(c, *PassTrace()).state, CheckState::Pass);
}

TEST(WeatherChecksT3, NotStationaryFailsWhenStayingWithinOneCellForTenWeeks)
{
    Scn s = BaseScn();
    for (uint32_t w = kRelease + 1; w <= s.weeks; ++w) { s.centre[w - 1] = Cell((w % 2) ? 2 : 3, 8); }
    const T3NotStationary c;
    const CheckResult r = Eval(c, *Build(s));
    EXPECT_EQ(r.state, CheckState::Fail) << r.detail.AsCStr();
    EXPECT_STREQ(r.reopenSection.AsCStr(), CoW::WeatherTestbed::Reopen::kA4S2);
}

TEST(WeatherChecksT3, NotStationaryBoundaryLeavingAtWeekTenPassesAtElevenFails)
{
    Scn s = BaseScn();
    for (uint32_t w = kRelease + 1; w <= s.weeks; ++w) { s.centre[w - 1] = Cell(2, 8); }
    const T3NotStationary c;
    s.centre[kRelease + 10 - 1] = Cell(4, 8);   // week release+10 is two cells away
    EXPECT_EQ(Eval(c, *Build(s)).state, CheckState::Pass);
    s.centre[kRelease + 10 - 1] = Cell(2, 8);
    s.centre[kRelease + 11 - 1] = Cell(4, 8);   // release+11 is outside the ten weeks
    EXPECT_EQ(Eval(c, *Build(s)).state, CheckState::Fail);
}

TEST(WeatherChecksT3, NotStationaryIgnoresMovementBeforeRelease)
{
    Scn s = BaseScn();
    for (uint32_t w = 1; w <= s.weeks; ++w)
    {
        s.centre[w - 1] = (w <= kRelease) ? Cell(2 + (w - 1), 8) : Cell(2 + (kRelease - 1), 8);
    }
    s.spawn = Cell(2 + kRelease - 1, 8);
    const T3NotStationary c;
    EXPECT_EQ(Eval(c, *Build(s)).state, CheckState::Fail);
}

// ---- ends_or_intensifies -----------------------------------------------------------------------------------------

TEST(WeatherChecksT3, EndsOrIntensifiesPassesWhenIntensifying)
{
    const T3EndsOrIntensifies c;
    EXPECT_EQ(Eval(c, *PassTrace()).state, CheckState::Pass);
}

TEST(WeatherChecksT3, EndsOrIntensifiesPassesWhenDissipated)
{
    Scn s = BaseScn();
    for (uint32_t w = 1; w <= s.weeks; ++w) { s.pressure[w - 1] = 0.1f; }   // not intensifying
    for (uint32_t w = kRelease + 9; w <= s.weeks; ++w) { s.centre[w - 1] = kNone; }   // gone before the end
    const T3EndsOrIntensifies c;
    const CheckResult r = Eval(c, *Build(s));
    EXPECT_EQ(r.state, CheckState::Pass) << r.detail.AsCStr();
}

TEST(WeatherChecksT3, EndsOrIntensifiesFailsWhenWeakeningButAlive)
{
    Scn s = BaseScn();
    for (uint32_t w = 1; w <= s.weeks; ++w) { s.pressure[w - 1] = 0.1f + 0.15f * float(w - 1) / float(s.weeks - 1); }
    const T3EndsOrIntensifies c;
    const CheckResult r = Eval(c, *Build(s));
    EXPECT_EQ(r.state, CheckState::Fail) << r.detail.AsCStr();
    EXPECT_STREQ(r.reopenSection.AsCStr(), CoW::WeatherTestbed::Reopen::kA4S2);
}

TEST(WeatherChecksT3, EndsOrIntensifiesBoundaryEqualPressureFails)
{
    Scn s = BaseScn();
    for (uint32_t w = 1; w <= s.weeks; ++w) { s.pressure[w - 1] = 0.1f; }
    const T3EndsOrIntensifies c;
    EXPECT_EQ(Eval(c, *Build(s)).state, CheckState::Fail);
}

// ---- travel_5_cells ----------------------------------------------------------------------------------------------

TEST(WeatherChecksT3, TravelPassesWhenFiveCells)
{
    const T3Travel5Cells c;
    const CheckResult r = Eval(c, *PassTrace());
    EXPECT_EQ(r.state, CheckState::Pass) << r.detail.AsCStr();
    EXPECT_EQ(r.measured, 5.0);
    EXPECT_EQ(r.threshold, 5.0);
}

TEST(WeatherChecksT3, TravelMissesWhenStationary)
{
    Scn s = BaseScn();
    for (uint32_t w = 1; w <= s.weeks; ++w) { s.centre[w - 1] = Cell(2, 8); }
    const T3Travel5Cells c;
    const CheckResult r = Eval(c, *Build(s));
    EXPECT_EQ(r.state, CheckState::MagnitudeMiss) << r.detail.AsCStr();
    EXPECT_EQ(r.measured, 0.0);
    EXPECT_EQ(r.threshold, 5.0);
    EXPECT_GT(r.detail.Length(), 0u);
}

TEST(WeatherChecksT3, TravelBoundaryFourMissesFivePasses)
{
    Scn s = BaseScn();
    const T3Travel5Cells c;
    s.centre[kRelease + 5 - 1] = Cell(6, 8);   // release+5 is 4 cells from col 2
    const CheckResult four = Eval(c, *Build(s));
    EXPECT_EQ(four.state, CheckState::MagnitudeMiss);
    EXPECT_EQ(four.measured, double(Steps(Cell(2, 8), Cell(6, 8))));
    s.centre[kRelease + 5 - 1] = Cell(7, 8);
    EXPECT_EQ(Eval(c, *Build(s)).state, CheckState::Pass);
}

// The carried anomaly decays, so the travel window is the storm's own life (at most 5 weeks) and the bar scales with it at
// 5 cells per 5 weeks, rounded up. A storm gone at release+4 has a 3-week window and a 3-cell bar.
TEST(WeatherChecksT3, TravelWindowFollowsTheStormsLifeAndTheBarScalesWithIt)
{
    Scn s = BaseScn();
    for (uint32_t w = kRelease + 4; w <= s.weeks; ++w) { s.centre[w - 1] = kNone; }
    const T3Travel5Cells c;
    const CheckResult moving = Eval(c, *Build(s));
    EXPECT_EQ(moving.state, CheckState::Pass) << moving.detail.AsCStr();
    EXPECT_EQ(moving.measured, 3.0);    // one column a week for the 3 weeks it lived
    EXPECT_EQ(moving.threshold, 3.0);   // ceil(5 * 3 / 5)

    s.centre[kRelease + 3 - 1] = Cell(3, 8);   // the same life but the centre only drifted one cell
    const CheckResult drifting = Eval(c, *Build(s));
    EXPECT_EQ(drifting.state, CheckState::MagnitudeMiss) << drifting.detail.AsCStr();
    EXPECT_EQ(drifting.measured, 1.0);
    EXPECT_EQ(drifting.threshold, 3.0);
}

TEST(WeatherChecksT3, TravelRoundsTheScaledBarUp)
{
    Scn s = BaseScn();
    for (uint32_t w = kRelease + 3; w <= s.weeks; ++w) { s.centre[w - 1] = kNone; }   // a 2-week life: ceil(5 * 2 / 5) = 2
    const T3Travel5Cells c;
    EXPECT_EQ(Eval(c, *Build(s)).threshold, 2.0);
    T3Thresholds t;
    t.travelCells = 4;   // ceil(4 * 2 / 5) = 2
    EXPECT_EQ(Eval(T3Travel5Cells(t), *Build(s)).threshold, 2.0);
    t.travelCells = 6;   // ceil(6 * 2 / 5) = 3: rounded up, never down
    EXPECT_EQ(Eval(T3Travel5Cells(t), *Build(s)).threshold, 3.0);
}

TEST(WeatherChecksT3, TravelMissesWhenTheStormIsGoneTheWeekAfterRelease)
{
    Scn s = BaseScn();
    for (uint32_t w = kRelease + 1; w <= s.weeks; ++w) { s.centre[w - 1] = kNone; }
    const T3Travel5Cells c;
    const CheckResult r = Eval(c, *Build(s));
    EXPECT_EQ(r.state, CheckState::MagnitudeMiss);
    EXPECT_EQ(r.measured, 0.0);
    EXPECT_EQ(r.threshold, 5.0);
    EXPECT_NE(std::string(r.detail.AsCStr()).find("gone the week after release"), std::string::npos) << r.detail.AsCStr();
}

TEST(WeatherChecksT3, ThresholdsAreData)
{
    T3Thresholds t;
    t.travelCells = 7;
    const T3Travel5Cells c(t);
    EXPECT_EQ(Eval(c, *PassTrace()).state, CheckState::MagnitudeMiss);
    EXPECT_EQ(Eval(c, *PassTrace()).threshold, 7.0);
}

// ---- shared behaviour --------------------------------------------------------------------------------------------

TEST(WeatherChecksT3, NoClusterAtReleaseIsInvalidWorldForEveryCheck)
{
    Scn s = BaseScn();
    for (uint32_t w = 1; w <= s.weeks; ++w) { s.centre[w - 1] = kNone; }
    auto t = Build(s);
    for (const ICheck* c : ChecksT3::All())
    {
        const CheckResult r = Eval(*c, *t);
        EXPECT_EQ(r.state, CheckState::InvalidWorld) << IdStr(*c);
        EXPECT_GT(r.detail.Length(), 0u) << IdStr(*c);
    }
}

TEST(WeatherChecksT3, ReleaseWeekZeroIsInvalidWorld)
{
    auto t = PassTrace();
    t->MutableSetup().stormReleaseWeek = 0;
    for (const ICheck* c : ChecksT3::All())
    {
        EXPECT_EQ(Eval(*c, *t).state, CheckState::InvalidWorld) << IdStr(*c);
    }
}

TEST(WeatherChecksT3, TooShortTraceIsPendingThroughTheGuards)
{
    auto t = PassTrace();
    t->Script().Truncate(10);
    for (const ICheck* c : ChecksT3::All())
    {
        EXPECT_EQ(Eval(*c, *t).state, CheckState::Pending) << IdStr(*c);
    }
}

TEST(WeatherChecksT3, MissingPressureLayerIsPendingThroughTheGuards)
{
    auto t = PassTrace();
    t->Script().RemoveLayer(IdOf(WeatherLayer::Pressure));
    for (const ICheck* c : ChecksT3::All())
    {
        EXPECT_EQ(Eval(*c, *t).state, CheckState::Pending) << IdStr(*c);
    }
}

TEST(WeatherChecksT3, ShortTraceCalledDirectlyIsPendingNotFail)
{
    // Only 8 weeks: release at 4 but the needed post-release weeks are not there.
    Scn s = BaseScn();
    s.weeks = 8;
    s.centre.resize(8);
    s.pressure.resize(8);
    auto t = Build(s);
    EXPECT_EQ(Direct(T3CentreMoves(), *t).state, CheckState::Pending);
    EXPECT_EQ(Direct(T3NotStationary(), *t).state, CheckState::Pending);
    EXPECT_EQ(Direct(T3Travel5Cells(), *t).state, CheckState::Pending);
    auto empty = std::make_unique<WeatherScriptedTrace>(CoW::WeatherTestbed::Testing::MakeFlatTerrain(kW, kH), 0);
    for (const ICheck* c : ChecksT3::All())
    {
        EXPECT_NE(Direct(*c, *empty).state, CheckState::Fail) << IdStr(*c);
        EXPECT_NE(Direct(*c, *empty).state, CheckState::Pass) << IdStr(*c);
    }
}

TEST(WeatherChecksT3, DeterministicBitIdentical)
{
    for (const ICheck* c : ChecksT3::All())
    {
        const CheckResult a = Eval(*c, *PassTrace());
        const CheckResult b = Eval(*c, *PassTrace());
        EXPECT_EQ(a.state, b.state) << IdStr(*c);
        EXPECT_EQ(0, std::memcmp(&a.measured, &b.measured, sizeof(double))) << IdStr(*c);
        EXPECT_STREQ(a.detail.AsCStr(), b.detail.AsCStr()) << IdStr(*c);
    }
}

TEST(WeatherChecksT3, NonWeatherTraceIsInvalidWorld)
{
    Draoi::HexWorld::SimRunner::Testing::ScriptedTrace plain(kW * kH, kWeeks);
    const WorldInfo world;
    for (const ICheck* c : ChecksT3::All())
    {
        EXPECT_EQ(c->Evaluate(CheckInputs{plain, nullptr, world}).state, CheckState::InvalidWorld) << IdStr(*c);
    }
}

}  // namespace

// Pass/fail rows for the shared harness (WeatherCheckRows.h).
std::vector<Draoi::HexWorld::SimRunner::Testing::CheckRow> RowsT3()
{
    using Draoi::HexWorld::SimRunner::Testing::CheckRow;
    auto frozen = [] {
        Scn s = BaseScn();
        for (uint32_t w = kRelease + 1; w <= s.weeks; ++w) { s.centre[w - 1] = Cell(2, 8); }
        return Build(s);
    };
    auto weakening = [] {
        Scn s = BaseScn();
        for (uint32_t w = 1; w <= s.weeks; ++w) { s.pressure[w - 1] = 0.1f + 0.15f * float(w - 1) / float(s.weeks - 1); }
        return Build(s);
    };
    auto pass = [] { return PassTrace(); };
    auto base = [] { return Build(BaseScn()); };
    return {
        CheckRow{"weather_testbed.t3.centre_moves", pass, frozen, nullptr, nullptr},
        CheckRow{"weather_testbed.t3.wind_converges", pass, base, nullptr, nullptr},
        CheckRow{"weather_testbed.t3.not_stationary", pass, frozen, nullptr, nullptr},
        CheckRow{"weather_testbed.t3.ends_or_intensifies", pass, weakening, nullptr, nullptr},
        CheckRow{"weather_testbed.t3.travel_5_cells", pass, frozen, nullptr, nullptr},
    };
}
