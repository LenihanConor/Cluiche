// Weather testbed Test 4 check tests (Feature 2): the seasonal cycle.
#include <gtest/gtest.h>

#include <DraoiHexWorldSimRunner/CheckGuards.h>
#include <DraoiHexWorldSimRunner/Testing/ScriptedTrace.h>
#include <Shared/Weather/WeatherTestbed/Testing/WeatherScriptedTrace.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedChecksT4.h>

#include <cmath>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <utility>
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
constexpr double kPi = 3.14159265358979323846;
constexpr float kMelt = 0.5f;
const char* const kReopen = "A4 \xC2\xA7" "3";

// 0.5 + 0.2 cos(2 pi (w - peak) / 52): one peak at `peak`, one trough 26 weeks later.
Fn Cosine(double peak)
{
    return [peak](uint32_t w) { return 0.5 + 0.2 * std::cos(2.0 * kPi * (double(w) - peak) / 52.0); };
}

Fn Const(double v) { return [v](uint32_t) { return v; }; }

// Winter (40-52) value `winter`, Summer (14-26) value `summer`, else 0.2.
Fn Seasonal(double winter, double summer)
{
    return [=](uint32_t w) { return (w >= 40) ? winter : (w >= 14 && w <= 26) ? summer : 0.2; };
}

// Piecewise-linear through (week, value) points.
Fn Piecewise(std::vector<std::pair<double, double>> pts)
{
    return [pts](uint32_t w) {
        for (size_t i = 1; i < pts.size(); ++i)
        {
            if (double(w) <= pts[i].first)
            {
                const double t = (double(w) - pts[i - 1].first) / (pts[i].first - pts[i - 1].first);
                return pts[i - 1].second + t * (pts[i].second - pts[i - 1].second);
            }
        }
        return pts.back().second;
    };
}

// Cells 0..3 are mountain (elevation 0.7); the rest flat land 0.5. mountain = false: all land at 0.5.
std::unique_ptr<WeatherScriptedTrace> Build(uint32_t weeks, const Fn& temp, const Fn& precip, bool mountain = true)
{
    auto t = std::make_unique<WeatherScriptedTrace>(CoW::WeatherTestbed::Testing::MakeFlatTerrain(kW, kH), weeks);
    if (mountain) { for (uint32_t c = 0; c < 4; ++c) { CoW::WeatherTestbed::Testing::SetElevation(t->MutableTerrain(), c, 0, 0.7f); } }
    t->MutableParameters().meltThreshold = kMelt;
    auto& sc = t->Script();
    sc.DefineCellRange("all", 0, kN);
    for (uint32_t w = 1; w <= weeks; ++w)
    {
        sc.Set(IdOf(WeatherLayer::Temperature), "all", w, float(temp(w)));
        sc.Set(IdOf(WeatherLayer::Precipitation), "all", w, float(precip(w)));
    }
    return t;
}

std::unique_ptr<WeatherScriptedTrace> PassTrace(uint32_t weeks = 52)
{
    return Build(weeks, Cosine(20), Seasonal(0.6, 0.3));
}

// Mountain cells (0..3) get `mt(w)` temperature; lowland stays at `low` (contradicts the mountain).
std::unique_ptr<WeatherScriptedTrace> MeltTrace(uint32_t weeks, const Fn& mt, double low = 0.9)
{
    auto t = Build(weeks, Const(low), Const(0.3));
    t->Script().DefineCells("mtn", {0, 1, 2, 3});
    for (uint32_t w = 1; w <= weeks; ++w) { t->Script().Set(IdOf(WeatherLayer::Temperature), "mtn", w, float(mt(w))); }
    return t;
}
Fn Warming() { return [](uint32_t w) { return 0.3 + 0.4 * double(w - 1) / 12.0; }; }   // 0.3 -> 0.7 over weeks 1..13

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

bool IsMelt(const ICheck& c) { return c.Id() == Dia::Core::StringCRC("weather_testbed.t4.melt_crossing"); }

// ---- structure ---------------------------------------------------------------------------------------------------

TEST(WeatherChecksT4, AllListsFiveChecksWithKindsAndRequirements)
{
    const auto& all = ChecksT4::All();
    ASSERT_EQ(all.size(), 5u);
    const char* ids[] = {"weather_testbed.t4.temp_extremes", "weather_testbed.t4.temp_smooth", "weather_testbed.t4.winter_wetter",
                         "weather_testbed.t4.melt_crossing", "weather_testbed.t4.winter_summer_ratio"};
    for (size_t i = 0; i < 5; ++i)
    {
        EXPECT_EQ(all[i]->Id(), Dia::Core::StringCRC(ids[i]));
        EXPECT_EQ(all[i]->Test(), 4);
        EXPECT_EQ(all[i]->Kind(), i == 4 ? CheckKind::Default : CheckKind::Hard);
        const CheckRequirements r = all[i]->Requirements();
        EXPECT_EQ(r.minWeeks, i == 3 ? 13u : 52u) << ids[i];
        EXPECT_EQ(r.firstWeek, 1u);
        EXPECT_FALSE(r.needsComparison);
        EXPECT_GE(r.layers.Size(), 1u);
    }
    EXPECT_EQ(all[0]->Requirements().layers[0u], IdOf(WeatherLayer::Temperature));
    EXPECT_EQ(all[2]->Requirements().layers[0u], IdOf(WeatherLayer::Precipitation));
    EXPECT_EQ(all[3]->Requirements().layers[0u], IdOf(WeatherLayer::Temperature));
    EXPECT_EQ(all[4]->Requirements().layers[0u], IdOf(WeatherLayer::Precipitation));
}

// Weather traces cannot go through Draoi's CheckHarness (its builders return the Draoi ScriptedTrace, whose SimKind is not
// the weather kind), so this is the same contract over WeatherScriptedTrace: a pass and a fail row per id.
TEST(WeatherChecksT4, EveryCheckHasAPassAndFailRowThatBehaves)
{
    struct Row { const char* id; std::unique_ptr<WeatherScriptedTrace> pass; std::unique_ptr<WeatherScriptedTrace> fail; };
    const Fn saw = [](uint32_t w) { return (w % 2 == 0) ? 0.7 : 0.3; };
    Row rows[] = {
        {"weather_testbed.t4.temp_extremes", PassTrace(), Build(52, Cosine(40), Seasonal(0.6, 0.3))},
        {"weather_testbed.t4.temp_smooth", PassTrace(), Build(52, saw, Seasonal(0.6, 0.3))},
        {"weather_testbed.t4.winter_wetter", PassTrace(), Build(52, Cosine(20), Seasonal(0.3, 0.6))},
        {"weather_testbed.t4.melt_crossing", MeltTrace(13, Warming()), MeltTrace(13, Const(0.3))},
        {"weather_testbed.t4.winter_summer_ratio", PassTrace(), Build(52, Cosine(20), Seasonal(0.4, 0.3))},
    };
    for (const ICheck* c : ChecksT4::All())
    {
        const Row* row = nullptr;
        for (const Row& r : rows) if (Dia::Core::StringCRC(r.id) == c->Id()) row = &r;
        ASSERT_NE(row, nullptr) << IdStr(*c);
        const CheckResult pass = Eval(*c, *row->pass);
        EXPECT_EQ(pass.state, CheckState::Pass) << IdStr(*c) << ": " << pass.detail.AsCStr();
        EXPECT_GT(pass.detail.Length(), 0u) << IdStr(*c);
        EXPECT_EQ(pass.id, c->Id());
        EXPECT_EQ(pass.test, 4);
        const CheckResult fail = Eval(*c, *row->fail);
        EXPECT_EQ(fail.state, c->Kind() == CheckKind::Hard ? CheckState::Fail : CheckState::MagnitudeMiss) << IdStr(*c) << ": " << fail.detail.AsCStr();
        EXPECT_GT(fail.detail.Length(), 0u) << IdStr(*c);
        if (c->Kind() == CheckKind::Hard) { EXPECT_STREQ(fail.reopenSection.AsCStr(), kReopen) << IdStr(*c); }
        else { EXPECT_FALSE(std::isnan(fail.measured)) << IdStr(*c); }
    }
}

TEST(WeatherChecksT4, PendingForAShortTraceThroughTheGuardsAndDirectly)
{
    auto shortTrace = PassTrace(51);
    auto meltShort = MeltTrace(12, Warming());
    for (const ICheck* c : ChecksT4::All())
    {
        const WeatherScriptedTrace& t = IsMelt(*c) ? *meltShort : *shortTrace;
        EXPECT_EQ(Eval(*c, t).state, CheckState::Pending) << IdStr(*c);
        const CheckResult d = Direct(*c, t);
        EXPECT_EQ(d.state, CheckState::Pending) << IdStr(*c);
        EXPECT_GT(d.detail.Length(), 0u) << IdStr(*c);
    }
}

TEST(WeatherChecksT4, DeterministicBitIdentical)
{
    for (const ICheck* c : ChecksT4::All())
    {
        auto t = IsMelt(*c) ? MeltTrace(13, Warming()) : Build(52, Cosine(40), Seasonal(0.4, 0.3));
        const CheckResult a = Eval(*c, *t);
        const CheckResult b = Eval(*c, *t);
        EXPECT_EQ(a.state, b.state) << IdStr(*c);
        if (std::isnan(a.measured)) { EXPECT_TRUE(std::isnan(b.measured)) << IdStr(*c); }
        else { EXPECT_EQ(std::memcmp(&a.measured, &b.measured, sizeof(double)), 0) << IdStr(*c); }
    }
}

TEST(WeatherChecksT4, ZeroCellWorldIsInvalidWorldForEveryCheck)
{
    WeatherScriptedTrace t(CoW::WeatherTestbed::Testing::MakeFlatTerrain(0, 0), 52);
    for (const ICheck* c : ChecksT4::All())
    {
        const CheckResult r = Direct(*c, t);
        EXPECT_EQ(r.state, CheckState::InvalidWorld) << IdStr(*c);
        EXPECT_GT(r.detail.Length(), 0u) << IdStr(*c);
    }
}

TEST(WeatherChecksT4, NonWeatherTraceIsInvalidWorld)
{
    Draoi::HexWorld::SimRunner::Testing::ScriptedTrace other(kN, 52, {"weather.temperature"});
    const WorldInfo world;
    const T4TempExtremes c;
    EXPECT_EQ(c.Evaluate(CheckInputs{other, nullptr, world}).state, CheckState::InvalidWorld);
}

// ---- temp_extremes -----------------------------------------------------------------------------------------------

TEST(WeatherChecksT4, ExtremesPeakBoundaries)
{
    const T4TempExtremes c;
    EXPECT_EQ(Eval(c, *Build(52, Cosine(14), Const(0.3))).state, CheckState::Pass);
    EXPECT_EQ(Eval(c, *Build(52, Cosine(26), Const(0.3))).state, CheckState::Pass);
    const CheckResult early = Eval(c, *Build(52, Cosine(13), Const(0.3)));
    EXPECT_EQ(early.state, CheckState::Fail);
    EXPECT_NE(std::string(early.detail.AsCStr()).find("13"), std::string::npos) << early.detail.AsCStr();
    EXPECT_EQ(Eval(c, *Build(52, Cosine(27), Const(0.3))).state, CheckState::Fail);
}

TEST(WeatherChecksT4, ExtremesTroughMustBeInWinter)
{
    const T4TempExtremes c;
    EXPECT_EQ(Eval(c, *Build(52, Piecewise({{1, 0.4}, {20, 0.8}, {40, 0.2}, {52, 0.4}}), Const(0.3))).state, CheckState::Pass);
    const CheckResult r = Eval(c, *Build(52, Piecewise({{1, 0.4}, {20, 0.8}, {38, 0.2}, {52, 0.4}}), Const(0.3)));
    EXPECT_EQ(r.state, CheckState::Fail);
    EXPECT_STREQ(r.reopenSection.AsCStr(), kReopen);
}

TEST(WeatherChecksT4, ExtremesUsesTheGlobalMeanNotOneCell)
{
    // Cell 0 follows a winter-peaking curve, the other 35 cells a summer-peaking one: the global mean decides.
    auto t = Build(52, Cosine(20), Const(0.3));
    t->Script().DefineCells("one", {0});
    for (uint32_t w = 1; w <= 52; ++w) { t->Script().Set(IdOf(WeatherLayer::Temperature), "one", w, float(Cosine(46)(w))); }
    const T4TempExtremes c;
    EXPECT_EQ(Eval(c, *t).state, CheckState::Pass);
}

TEST(WeatherChecksT4, ExtremesIgnoresWeeksBeyondTheFirstYear)
{
    auto t = Build(65, Cosine(20), Const(0.3));
    for (uint32_t w = 53; w <= 65; ++w) { t->Script().Set(IdOf(WeatherLayer::Temperature), "all", w, 5.0f); }
    const T4TempExtremes c;
    EXPECT_EQ(Eval(c, *t).state, CheckState::Pass);
}

// ---- temp_smooth -------------------------------------------------------------------------------------------------

TEST(WeatherChecksT4, DirectionChangeCounting)
{
    const double up[] = {0, 1, 2, 3};
    EXPECT_EQ(CountDirectionChanges(up, 4, 1e-4), 0u);
    const double hill[] = {0, 1, 2, 1, 0};
    EXPECT_EQ(CountDirectionChanges(hill, 5, 1e-4), 1u);
    const double wave[] = {0, 1, 0, 1, 0};
    EXPECT_EQ(CountDirectionChanges(wave, 5, 1e-4), 3u);
    EXPECT_EQ(CountDirectionChanges(wave, 0, 1e-4), 0u);
    EXPECT_EQ(CountDirectionChanges(wave, 1, 1e-4), 0u);
}

TEST(WeatherChecksT4, DirectionChangesBelowEpsilonAreIgnoredAndAboveAreCounted)
{
    const double small[] = {0.0, 1.0, 1.0 - 0.9e-4, 1.0, 1.0 - 0.9e-4, 2.0};   // wiggle of 0.9e-4 on a rising curve
    EXPECT_EQ(CountDirectionChanges(small, 6, 1e-4), 0u);
    const double large[] = {0.0, 1.0, 1.0 - 1.1e-4, 1.0, 1.0 - 1.1e-4, 2.0};
    EXPECT_EQ(CountDirectionChanges(large, 6, 1e-4), 4u);
    const double flat[] = {0.5, 0.5 + 0.9e-4, 0.5, 0.5 + 0.9e-4, 0.5};
    EXPECT_EQ(CountDirectionChanges(flat, 5, 1e-4), 0u);
    const double flatLarge[] = {0.5, 0.5 + 1.1e-4, 0.5, 0.5 + 1.1e-4, 0.5};
    EXPECT_EQ(CountDirectionChanges(flatLarge, 5, 1e-4), 3u);
}

TEST(WeatherChecksT4, SmoothPassesAtTwoChangesAndFailsAtThree)
{
    const T4TempSmooth c;
    const CheckResult two = Eval(c, *Build(52, Cosine(20), Const(0.3)));
    EXPECT_EQ(two.state, CheckState::Pass) << two.detail.AsCStr();
    const Fn threeChanges = [](uint32_t w) { return 0.5 + 0.2 * std::sin(2.0 * kPi * 1.5 * double(w - 1) / 51.0); };
    const CheckResult r = Eval(c, *Build(52, threeChanges, Const(0.3)));
    EXPECT_EQ(r.state, CheckState::Fail) << r.detail.AsCStr();
    EXPECT_STREQ(r.reopenSection.AsCStr(), kReopen);
}

TEST(WeatherChecksT4, SmoothSawToothFails)
{
    const T4TempSmooth c;
    const Fn saw = [](uint32_t w) { return (w % 2 == 0) ? 0.7 : 0.3; };
    EXPECT_EQ(Eval(c, *Build(52, saw, Const(0.3))).state, CheckState::Fail);
}

TEST(WeatherChecksT4, SmoothHysteresisThroughTheCheck)
{
    // Alternating raw weeks a, a+d smooth to steps of d/3: 0.9e-4 is ignored (Pass), 1.1e-4 counts (Fail).
    const T4TempSmooth c;
    auto zig = [](double d) { return [d](uint32_t w) { return 0.5 + ((w % 2 == 0) ? d : 0.0); }; };
    EXPECT_EQ(Eval(c, *Build(52, zig(2.7e-4), Const(0.3))).state, CheckState::Pass);
    EXPECT_EQ(Eval(c, *Build(52, zig(3.3e-4), Const(0.3))).state, CheckState::Fail);
}

// ---- winter_wetter -----------------------------------------------------------------------------------------------

TEST(WeatherChecksT4, WinterWetterIsStrict)
{
    const T4WinterWetter c;
    EXPECT_EQ(Eval(c, *Build(52, Cosine(20), Seasonal(0.6, 0.3))).state, CheckState::Pass);
    EXPECT_EQ(Eval(c, *Build(52, Cosine(20), Seasonal(0.3, 0.6))).state, CheckState::Fail);
    EXPECT_EQ(Eval(c, *Build(52, Cosine(20), Seasonal(0.5, 0.5))).state, CheckState::Fail);
    EXPECT_EQ(Eval(c, *Build(52, Cosine(20), Seasonal(0.5, 0.0))).state, CheckState::Pass);
}

TEST(WeatherChecksT4, WinterWetterUsesOnlyWinterAndSummerWeeks)
{
    // Spring and Autumn are very wet and must not change the winter/summer comparison.
    const Fn wetShoulders = [](uint32_t w) { return (w >= 40) ? 0.3 : (w >= 14 && w <= 26) ? 0.6 : 9.0; };
    const T4WinterWetter c;
    EXPECT_EQ(Eval(c, *Build(52, Cosine(20), wetShoulders)).state, CheckState::Fail);
}

// ---- melt_crossing -----------------------------------------------------------------------------------------------

TEST(WeatherChecksT4, MeltCrossingPassesWhenMountainWarmsThroughTheThreshold)
{
    const T4MeltCrossing c;
    const CheckResult r = Eval(c, *MeltTrace(13, Warming()));
    EXPECT_EQ(r.state, CheckState::Pass) << r.detail.AsCStr();
}

TEST(WeatherChecksT4, MeltCrossingFailsWithoutACrossing)
{
    const T4MeltCrossing c;
    EXPECT_EQ(Eval(c, *MeltTrace(13, Const(0.3))).state, CheckState::Fail);                                       // always below
    EXPECT_EQ(Eval(c, *MeltTrace(13, Const(0.7))).state, CheckState::Fail);                                       // always above
    EXPECT_EQ(Eval(c, *MeltTrace(13, [](uint32_t w) { return 0.7 - 0.4 * double(w - 1) / 12.0; })).state, CheckState::Fail);   // above to below
    EXPECT_EQ(Eval(c, *MeltTrace(13, Const(double(kMelt)))).state, CheckState::Fail);                             // sits on the threshold
}

TEST(WeatherChecksT4, MeltCrossingNeedsStrictlyAboveAfterBelow)
{
    const T4MeltCrossing c;
    // below, then exactly the threshold for the rest: never above
    EXPECT_EQ(Eval(c, *MeltTrace(13, [](uint32_t w) { return w < 5 ? 0.3 : double(kMelt); })).state, CheckState::Fail);
    // below, touches the threshold, then above: crosses
    EXPECT_EQ(Eval(c, *MeltTrace(13, [](uint32_t w) { return w < 5 ? 0.3 : (w == 5 ? double(kMelt) : 0.7); })).state, CheckState::Pass);
}

TEST(WeatherChecksT4, MeltCrossingMustHappenInWeeksOneToThirteen)
{
    // crosses only in week 14 of a 20-week trace
    const T4MeltCrossing c;
    EXPECT_EQ(Eval(c, *MeltTrace(20, [](uint32_t w) { return w < 14 ? 0.3 : 0.7; })).state, CheckState::Fail);
}

TEST(WeatherChecksT4, MeltCrossingReadsTheThresholdFromTheParameters)
{
    const T4MeltCrossing c;
    auto t = MeltTrace(13, Warming());
    EXPECT_EQ(Eval(c, *t).state, CheckState::Pass);
    t->MutableParameters().meltThreshold = 0.8f;   // mountain never reaches it
    EXPECT_EQ(Eval(c, *t).state, CheckState::Fail);
    t->MutableParameters().meltThreshold = 0.1f;   // mountain starts above it
    EXPECT_EQ(Eval(c, *t).state, CheckState::Fail);
}

TEST(WeatherChecksT4, MeltCrossingUsesMountainCellsOnly)
{
    // lowland is above the threshold all along; the mountain crosses: pass. Mountain flat below: fail whatever the lowland does.
    const T4MeltCrossing c;
    EXPECT_EQ(Eval(c, *MeltTrace(13, Warming(), 0.9)).state, CheckState::Pass);
    EXPECT_EQ(Eval(c, *MeltTrace(13, Const(0.3), 0.9)).state, CheckState::Fail);
}

TEST(WeatherChecksT4, MeltCrossingElevationBoundary)
{
    const T4MeltCrossing c;
    auto t = MeltTrace(13, Warming());
    for (uint32_t i = 0; i < 4; ++i) { CoW::WeatherTestbed::Testing::SetElevation(t->MutableTerrain(), i, 0, 0.6f); }
    EXPECT_EQ(Eval(c, *t).state, CheckState::Pass);   // exactly 0.6 is mountain
    for (uint32_t i = 0; i < 4; ++i) { CoW::WeatherTestbed::Testing::SetElevation(t->MutableTerrain(), i, 0, 0.59f); }
    EXPECT_EQ(Eval(c, *t).state, CheckState::InvalidWorld);
}

TEST(WeatherChecksT4, MeltCrossingWaterCellsAreNotMountain)
{
    const T4MeltCrossing c;
    auto t = MeltTrace(13, Warming());
    for (uint32_t i = 0; i < 4; ++i) { CoW::WeatherTestbed::Testing::SetLake(t->MutableTerrain(), i, 0); }
    EXPECT_EQ(Eval(c, *t).state, CheckState::InvalidWorld);
}

TEST(WeatherChecksT4, MeltCrossingNoMountainIsInvalidWorld)
{
    const T4MeltCrossing c;
    auto t = Build(13, Warming(), Const(0.3), false);
    const CheckResult r = Eval(c, *t);
    EXPECT_EQ(r.state, CheckState::InvalidWorld);
    EXPECT_NE(std::string(r.detail.AsCStr()).find("mountain"), std::string::npos) << r.detail.AsCStr();
}

// ---- winter_summer_ratio -----------------------------------------------------------------------------------------

TEST(WeatherChecksT4, RatioPassesAtAndAboveAndMissesBelow)
{
    const T4WinterSummerRatio c;
    const CheckResult pass = Eval(c, *Build(52, Cosine(20), Seasonal(0.6, 0.3)));
    EXPECT_EQ(pass.state, CheckState::Pass);
    EXPECT_NEAR(pass.measured, 2.0, 1e-6);
    EXPECT_NEAR(pass.threshold, 1.5, 1e-12);
    const CheckResult exact = Eval(c, *Build(52, Cosine(20), Seasonal(0.75, 0.5)));
    EXPECT_EQ(exact.state, CheckState::Pass) << exact.detail.AsCStr();
    EXPECT_DOUBLE_EQ(exact.measured, 1.5);
    const CheckResult miss = Eval(c, *Build(52, Cosine(20), Seasonal(0.7, 0.5)));
    EXPECT_EQ(miss.state, CheckState::MagnitudeMiss);
    EXPECT_NEAR(miss.measured, 1.4, 1e-6);
    EXPECT_NEAR(miss.threshold, 1.5, 1e-12);
    EXPECT_EQ(miss.reopenSection.Length(), 0u);
}

TEST(WeatherChecksT4, RatioWithZeroSummerIsInvalidWorld)
{
    const T4WinterSummerRatio c;
    const CheckResult r = Eval(c, *Build(52, Cosine(20), Seasonal(0.5, 0.0)));
    EXPECT_EQ(r.state, CheckState::InvalidWorld);
    EXPECT_NE(std::string(r.detail.AsCStr()).find("Summer"), std::string::npos) << r.detail.AsCStr();
}

TEST(WeatherChecksT4, ThresholdsAreData)
{
    T4Thresholds t;
    t.winterSummerRatio = 2.5;
    const T4WinterSummerRatio c(t);
    EXPECT_EQ(Eval(c, *Build(52, Cosine(20), Seasonal(0.6, 0.3))).state, CheckState::MagnitudeMiss);
}

}  // namespace
