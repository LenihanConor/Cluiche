// Weather testbed Test 5 check tests (Feature 2): snow builds in winter, melts in the following Spring.
#include <gtest/gtest.h>

#include <DraoiHexWorldSimRunner/CheckGuards.h>
#include <DraoiHexWorldSimRunner/Testing/ScriptedTrace.h>
#include <Shared/Weather/WeatherTestbed/Testing/WeatherScriptedTrace.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedChecksT5.h>

#include <cmath>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace
{
using namespace CoW::WeatherTestbed;
using namespace Draoi::HexWorld::SimRunner;
using CoW::WeatherTestbed::Testing::WeatherScriptedTrace;
using Fn = std::function<double(uint32_t)>;

constexpr uint32_t kW = 6;
constexpr uint32_t kH = 6;
constexpr uint32_t kN = kW * kH;
constexpr uint32_t kWeeks = 65;
const char* const kReopen = "A4 \xC2\xA7" "7";

Fn Const(double v) { return [v](uint32_t) { return v; }; }

// Mountain snow: 0.2 up to week 40, 0.6 at week 52, falling to 0.1 at week 65 (linear between those points).
double MtnSnow(uint32_t w)
{
    if (w <= 40) return 0.2;
    if (w <= 52) return 0.2 + 0.4 * double(w - 40) / 12.0;
    return 0.6 - 0.5 * double(w - 52) / 13.0;
}
// Mountain waterToGround: a pulse peaking at `peak` (0.8), shoulders 0.4, 0.05 elsewhere.
Fn Pulse(uint32_t peak) { return [peak](uint32_t w) { return (w == peak) ? 0.8 : (w + 1 == peak || w == peak + 1) ? 0.4 : 0.05; }; }

// Cells 0..3 are mountain (elevation 0.7). Lowland (all other cells) gets values that contradict the mountain, so a check
// that wrongly averaged the whole world would fail the pass trace.
std::unique_ptr<WeatherScriptedTrace> Build(uint32_t weeks, const Fn& mtnSnow, const Fn& mtnWtg, bool mountain = true)
{
    auto t = std::make_unique<WeatherScriptedTrace>(CoW::WeatherTestbed::Testing::MakeFlatTerrain(kW, kH), weeks);
    if (mountain) { for (uint32_t c = 0; c < 4; ++c) { CoW::WeatherTestbed::Testing::SetElevation(t->MutableTerrain(), c, 0, 0.7f); } }
    auto& sc = t->Script();
    sc.DefineCellRange("all", 0, kN);
    sc.DefineCells("mtn", {0, 1, 2, 3});
    for (uint32_t w = 1; w <= weeks; ++w)
    {
        // lowland: snow falls through winter and rises in spring; waterToGround spikes in week 45 (outside the melt window)
        sc.Set(IdOf(WeatherLayer::SnowPack), "all", w, (w <= 52) ? float(0.9 - 0.8 * double(w) / 52.0) : float(0.1 + 0.8 * double(w - 52) / 13.0));
        sc.Set(IdOf(WeatherLayer::WaterToGround), "all", w, (w == 45) ? 5.0f : 0.0f);
        sc.Set(IdOf(WeatherLayer::SnowPack), "mtn", w, float(mtnSnow(w)));
        sc.Set(IdOf(WeatherLayer::WaterToGround), "mtn", w, float(mtnWtg(w)));
    }
    return t;
}
std::unique_ptr<WeatherScriptedTrace> PassTrace(uint32_t weeks = kWeeks) { return Build(weeks, MtnSnow, Pulse(58)); }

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

TEST(WeatherChecksT5, AllListsFourChecksWithKindsAndRequirements)
{
    const auto& all = ChecksT5::All();
    ASSERT_EQ(all.size(), 4u);
    const char* ids[] = {"weather_testbed.t5.snow_builds_winter", "weather_testbed.t5.snow_falls_spring",
                         "weather_testbed.t5.flood_follows_melt", "weather_testbed.t5.gw_peak_week"};
    for (size_t i = 0; i < 4; ++i)
    {
        EXPECT_EQ(all[i]->Id(), Dia::Core::StringCRC(ids[i]));
        EXPECT_EQ(all[i]->Test(), 5);
        EXPECT_EQ(all[i]->Kind(), i == 3 ? CheckKind::Default : CheckKind::Hard);
        const CheckRequirements r = all[i]->Requirements();
        EXPECT_EQ(r.minWeeks, 65u);
        EXPECT_EQ(r.firstWeek, 40u);
        EXPECT_FALSE(r.needsComparison);
        EXPECT_GE(r.layers.Size(), 1u);
    }
    EXPECT_EQ(all[0]->Requirements().layers.Size(), 1u);
    EXPECT_EQ(all[0]->Requirements().layers[0u], IdOf(WeatherLayer::SnowPack));
    EXPECT_EQ(all[2]->Requirements().layers.Size(), 2u);
    EXPECT_EQ(all[3]->Requirements().layers[0u], IdOf(WeatherLayer::WaterToGround));
}

// Same contract as the Draoi CheckHarness row table, over WeatherScriptedTrace (the harness builds Draoi ScriptedTraces).
TEST(WeatherChecksT5, EveryCheckHasAPassAndFailRowThatBehaves)
{
    struct Row { const char* id; std::unique_ptr<WeatherScriptedTrace> fail; };
    Row rows[] = {
        {"weather_testbed.t5.snow_builds_winter", Build(kWeeks, Const(0.3), Pulse(58))},
        {"weather_testbed.t5.snow_falls_spring", Build(kWeeks, [](uint32_t w) { return w <= 52 ? MtnSnow(w) : 0.9; }, Pulse(58))},
        {"weather_testbed.t5.flood_follows_melt", Build(kWeeks, MtnSnow, Pulse(45))},
        {"weather_testbed.t5.gw_peak_week", Build(kWeeks, MtnSnow, Pulse(48))},
    };
    for (const ICheck* c : ChecksT5::All())
    {
        const Row* row = nullptr;
        for (const Row& r : rows) if (Dia::Core::StringCRC(r.id) == c->Id()) row = &r;
        ASSERT_NE(row, nullptr) << IdStr(*c);
        const CheckResult pass = Eval(*c, *PassTrace());
        EXPECT_EQ(pass.state, CheckState::Pass) << IdStr(*c) << ": " << pass.detail.AsCStr();
        EXPECT_GT(pass.detail.Length(), 0u) << IdStr(*c);
        EXPECT_EQ(pass.id, c->Id());
        EXPECT_EQ(pass.test, 5);
        const CheckResult fail = Eval(*c, *row->fail);
        EXPECT_EQ(fail.state, c->Kind() == CheckKind::Hard ? CheckState::Fail : CheckState::MagnitudeMiss) << IdStr(*c) << ": " << fail.detail.AsCStr();
        EXPECT_GT(fail.detail.Length(), 0u) << IdStr(*c);
        if (c->Kind() == CheckKind::Hard) { EXPECT_STREQ(fail.reopenSection.AsCStr(), kReopen) << IdStr(*c); }
        else { EXPECT_FALSE(std::isnan(fail.measured)) << IdStr(*c); }
    }
}

TEST(WeatherChecksT5, PendingForAShortTraceThroughTheGuardsAndDirectly)
{
    auto shortTrace = PassTrace(64);
    for (const ICheck* c : ChecksT5::All())
    {
        EXPECT_EQ(Eval(*c, *shortTrace).state, CheckState::Pending) << IdStr(*c);
        const CheckResult d = Direct(*c, *shortTrace);
        EXPECT_EQ(d.state, CheckState::Pending) << IdStr(*c);
        EXPECT_GT(d.detail.Length(), 0u) << IdStr(*c);
    }
}

TEST(WeatherChecksT5, NoMountainIsInvalidWorldForEveryCheck)
{
    auto t = Build(kWeeks, MtnSnow, Pulse(58), false);
    for (const ICheck* c : ChecksT5::All())
    {
        const CheckResult r = Eval(*c, *t);
        EXPECT_EQ(r.state, CheckState::InvalidWorld) << IdStr(*c);
        EXPECT_NE(std::string(r.detail.AsCStr()).find("mountain"), std::string::npos) << IdStr(*c) << ": " << r.detail.AsCStr();
    }
}

TEST(WeatherChecksT5, DeterministicBitIdentical)
{
    for (const ICheck* c : ChecksT5::All())
    {
        auto t = Build(kWeeks, MtnSnow, Pulse(60));
        const CheckResult a = Eval(*c, *t);
        const CheckResult b = Eval(*c, *t);
        EXPECT_EQ(a.state, b.state) << IdStr(*c);
        if (std::isnan(a.measured)) { EXPECT_TRUE(std::isnan(b.measured)) << IdStr(*c); }
        else { EXPECT_EQ(std::memcmp(&a.measured, &b.measured, sizeof(double)), 0) << IdStr(*c); }
    }
}

TEST(WeatherChecksT5, NonWeatherTraceIsInvalidWorld)
{
    Draoi::HexWorld::SimRunner::Testing::ScriptedTrace other(kN, kWeeks, {"weather.snow_pack"});
    const WorldInfo world;
    const T5SnowBuildsWinter c;
    EXPECT_EQ(c.Evaluate(CheckInputs{other, nullptr, world}).state, CheckState::InvalidWorld);
}

// ---- snow_builds_winter / snow_falls_spring ----------------------------------------------------------------------

TEST(WeatherChecksT5, SnowBuildsIsStrictAndUsesWeeks40And52)
{
    const T5SnowBuildsWinter c;
    EXPECT_EQ(Eval(c, *Build(kWeeks, [](uint32_t w) { return w == 52 ? 0.5 : 0.4; }, Pulse(58))).state, CheckState::Pass);
    EXPECT_EQ(Eval(c, *Build(kWeeks, Const(0.4), Pulse(58))).state, CheckState::Fail);                       // equal is not building
    EXPECT_EQ(Eval(c, *Build(kWeeks, [](uint32_t w) { return w == 40 ? 0.5 : 0.4; }, Pulse(58))).state, CheckState::Fail);
    // only weeks 40 and 52 matter: a spike in week 41 changes nothing
    EXPECT_EQ(Eval(c, *Build(kWeeks, [](uint32_t w) { return w == 52 ? 0.5 : (w == 41 ? 9.0 : 0.4); }, Pulse(58))).state, CheckState::Pass);
    // week 39 is not week 40
    EXPECT_EQ(Eval(c, *Build(kWeeks, [](uint32_t w) { return w == 39 ? 0.0 : (w == 52 ? 0.5 : 0.6); }, Pulse(58))).state, CheckState::Fail);
}

TEST(WeatherChecksT5, SnowFallsIsStrictAndUsesWeeks52And65)
{
    const T5SnowFallsSpring c;
    EXPECT_EQ(Eval(c, *Build(kWeeks, [](uint32_t w) { return w == 65 ? 0.3 : 0.4; }, Pulse(58))).state, CheckState::Pass);
    EXPECT_EQ(Eval(c, *Build(kWeeks, Const(0.4), Pulse(58))).state, CheckState::Fail);
    EXPECT_EQ(Eval(c, *Build(kWeeks, [](uint32_t w) { return w == 65 ? 0.5 : 0.4; }, Pulse(58))).state, CheckState::Fail);
    // week 64 low does not rescue week 65 high
    EXPECT_EQ(Eval(c, *Build(kWeeks, [](uint32_t w) { return w == 64 ? 0.0 : (w == 65 ? 0.5 : 0.4); }, Pulse(58))).state, CheckState::Fail);
}

TEST(WeatherChecksT5, SnowChecksAverageMountainCellsOnly)
{
    // Lowland snow falls through winter and rises in spring (see Build); only the mountain series should decide.
    const T5SnowBuildsWinter builds;
    const T5SnowFallsSpring falls;
    EXPECT_EQ(Eval(builds, *PassTrace()).state, CheckState::Pass);
    EXPECT_EQ(Eval(falls, *PassTrace()).state, CheckState::Pass);
}

// ---- flood_follows_melt ------------------------------------------------------------------------------------------

TEST(WeatherChecksT5, FloodPassesWhenThePeakIsInTheWindowWithLessSnowAndMoreWater)
{
    const T5FloodFollowsMelt c;
    const CheckResult r = Eval(c, *PassTrace());
    EXPECT_EQ(r.state, CheckState::Pass) << r.detail.AsCStr();
    EXPECT_NE(std::string(r.detail.AsCStr()).find("58"), std::string::npos) << r.detail.AsCStr();
}

TEST(WeatherChecksT5, FloodPeakWindowBoundaries)
{
    const T5FloodFollowsMelt c;
    EXPECT_EQ(Eval(c, *Build(kWeeks, MtnSnow, Pulse(53))).state, CheckState::Pass);
    EXPECT_EQ(Eval(c, *Build(kWeeks, MtnSnow, Pulse(65))).state, CheckState::Pass);
    EXPECT_EQ(Eval(c, *Build(kWeeks, MtnSnow, Pulse(52))).state, CheckState::Fail);
    const CheckResult r = Eval(c, *Build(kWeeks, MtnSnow, Pulse(41)));
    EXPECT_EQ(r.state, CheckState::Fail);
    EXPECT_NE(std::string(r.detail.AsCStr()).find("41"), std::string::npos) << "reports the actual week: " << r.detail.AsCStr();
    EXPECT_STREQ(r.reopenSection.AsCStr(), kReopen);
}

TEST(WeatherChecksT5, FloodFailsWhenSnowDidNotDropAtThePeak)
{
    const T5FloodFollowsMelt c;
    // snow at the peak week (58) as high as week 52's
    const Fn snow = [](uint32_t w) { return (w <= 52 || w == 58) ? MtnSnow(52) : 0.1; };
    EXPECT_EQ(Eval(c, *Build(kWeeks, snow, Pulse(58))).state, CheckState::Fail);
    const Fn lower = [](uint32_t w) { return (w <= 52) ? MtnSnow(52) : 0.1; };
    EXPECT_EQ(Eval(c, *Build(kWeeks, lower, Pulse(58))).state, CheckState::Pass);
}

TEST(WeatherChecksT5, FloodFailsWhenThePeakDoesNotExceedWeek52)
{
    const T5FloodFollowsMelt c;
    // flat waterToGround: no pulse above week 52's value
    EXPECT_EQ(Eval(c, *Build(kWeeks, MtnSnow, Const(0.3))).state, CheckState::Fail);
    // week 52 holds the highest value of all: the peak is week 52, outside the window
    EXPECT_EQ(Eval(c, *Build(kWeeks, MtnSnow, [](uint32_t w) { return w == 52 ? 0.9 : (w == 60 ? 0.8 : 0.05); })).state, CheckState::Fail);
}

TEST(WeatherChecksT5, FloodUsesMountainWaterToGroundNotLowland)
{
    // Lowland waterToGround spikes at week 58 (a lowland flood) while the mountain pulse is in week 45: still a fail.
    const T5FloodFollowsMelt c;
    auto t = Build(kWeeks, MtnSnow, Pulse(45));
    t->Script().DefineCells("low", {10, 11, 12});
    t->Script().Set(IdOf(WeatherLayer::WaterToGround), "low", 58, 90.0f);
    EXPECT_EQ(Eval(c, *t).state, CheckState::Fail);
}

// ---- gw_peak_week ------------------------------------------------------------------------------------------------

TEST(WeatherChecksT5, GwPeakWeekMeasuresTheWeekAndJudgesTheWindow)
{
    const T5GwPeakWeek c;
    const CheckResult r = Eval(c, *PassTrace());
    EXPECT_EQ(r.state, CheckState::Pass) << r.detail.AsCStr();
    EXPECT_DOUBLE_EQ(r.measured, 58.0);
    EXPECT_DOUBLE_EQ(r.threshold, 65.0);
    const CheckResult first = Eval(c, *Build(kWeeks, MtnSnow, Pulse(53)));
    EXPECT_EQ(first.state, CheckState::Pass);
    EXPECT_DOUBLE_EQ(first.measured, 53.0);
    EXPECT_EQ(Eval(c, *Build(kWeeks, MtnSnow, Pulse(65))).state, CheckState::Pass);
    const CheckResult early = Eval(c, *Build(kWeeks, MtnSnow, Pulse(52)));
    EXPECT_EQ(early.state, CheckState::MagnitudeMiss);
    EXPECT_DOUBLE_EQ(early.measured, 52.0);
    const CheckResult winter = Eval(c, *Build(kWeeks, MtnSnow, Pulse(44)));
    EXPECT_EQ(winter.state, CheckState::MagnitudeMiss);
    EXPECT_DOUBLE_EQ(winter.measured, 44.0);
    EXPECT_EQ(winter.reopenSection.Length(), 0u);
}

TEST(WeatherChecksT5, GwPeakWeekTiesTakeTheFirstWeek)
{
    const T5GwPeakWeek c;
    const CheckResult r = Eval(c, *Build(kWeeks, MtnSnow, [](uint32_t w) { return (w == 57 || w == 61) ? 0.8 : 0.05; }));
    EXPECT_DOUBLE_EQ(r.measured, 57.0);
}

TEST(WeatherChecksT5, ThresholdsAreData)
{
    T5Thresholds t;
    t.meltFirstWeek = 60;
    const T5GwPeakWeek c(t);
    EXPECT_EQ(Eval(c, *PassTrace()).state, CheckState::MagnitudeMiss);   // peak week 58 is before the moved window
}

}  // namespace
