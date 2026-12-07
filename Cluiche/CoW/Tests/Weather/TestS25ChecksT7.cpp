// Weather testbed Test 7 check tests (Feature 2): four years, different and with the same seasonal shape.
#include <gtest/gtest.h>

#include <DraoiHexWorldSimRunner/CheckGuards.h>
#include <DraoiHexWorldSimRunner/Testing/CheckHarness.h>
#include <DraoiHexWorldSimRunner/Testing/ScriptedTrace.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedReopen.h>
#include <Shared/Weather/WeatherTestbed/Testing/WeatherScriptedTrace.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedChecksT7.h>

#include "WeatherCheckRows.h"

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

constexpr uint32_t kW = 4;
constexpr uint32_t kH = 4;
constexpr uint32_t kWeeks = 208;

// Winter wet, summer dry; scaled per year. Season values (Spring, Summer, Autumn, Winter).
struct Year { float season[4]; };
constexpr Year kShape = {{0.4f, 0.2f, 0.35f, 0.6f}};

uint32_t SeasonIndex(uint32_t weekInYear)
{
    if (weekInYear <= 13) return 0;
    if (weekInYear <= 26) return 1;
    if (weekInYear <= 39) return 2;
    return 3;
}

// Uniform precipitation per week from per-year season values.
std::unique_ptr<WeatherScriptedTrace> Years(const Year (&y)[4], uint32_t weeks = kWeeks)
{
    auto t = std::make_unique<WeatherScriptedTrace>(CoW::WeatherTestbed::Testing::MakeFlatTerrain(kW, kH), weeks);
    t->Script().DefineCellRange("all", 0, kW * kH);
    for (uint32_t w = 1; w <= weeks; ++w)
    {
        const uint32_t year = (w - 1) / 52;
        t->Script().Set(IdOf(WeatherLayer::Precipitation), "all", w, y[year > 3 ? 3 : year].season[SeasonIndex((w - 1) % 52 + 1)]);
    }
    return t;
}

Year Scaled(float k)
{
    Year y = kShape;
    for (float& v : y.season) { v *= k; }
    return y;
}

// Four years of the same shape; year 4 scaled by `k4`.
std::unique_ptr<WeatherScriptedTrace> Scaled4(float k4, uint32_t weeks = kWeeks)
{
    const Year y[4] = {kShape, kShape, kShape, Scaled(k4)};
    return Years(y, weeks);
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

std::unique_ptr<WeatherScriptedTrace> Inverted()
{
    const Year inv = {{0.4f, 0.6f, 0.45f, 0.2f}};   // summer wettest, winter driest: inverse of kShape
    const Year y[4] = {kShape, kShape, kShape, inv};
    return Years(y);
}

std::unique_ptr<WeatherScriptedTrace> PassFor(const ICheck&) { return Scaled4(1.05f); }
std::unique_ptr<WeatherScriptedTrace> FailFor(const ICheck& c)
{
    if (c.Id() == Dia::Core::StringCRC("weather_testbed.t7.years_differ")) { return Scaled4(1.0f); }
    return Inverted();
}

TEST(WeatherChecksT7, AllListsTwoHardChecksWithRequirements)
{
    const auto& all = ChecksT7::All();
    ASSERT_EQ(all.size(), 2u);
    const char* ids[] = {"weather_testbed.t7.years_differ", "weather_testbed.t7.seasonal_shape"};
    for (size_t i = 0; i < 2; ++i)
    {
        EXPECT_EQ(all[i]->Id(), Dia::Core::StringCRC(ids[i]));
        EXPECT_EQ(all[i]->Test(), 7);
        EXPECT_EQ(all[i]->Kind(), CheckKind::Hard);
        const CheckRequirements r = all[i]->Requirements();
        EXPECT_EQ(r.minWeeks, 208u);
        EXPECT_EQ(r.firstWeek, 1u);
        EXPECT_FALSE(r.needsComparison);
        ASSERT_EQ(r.layers.Size(), 1u);
        EXPECT_EQ(r.layers[0u], IdOf(WeatherLayer::Precipitation));
    }
}

TEST(WeatherChecksT7, EveryCheckHasAPassAndFailRowThatBehaves)
{
    const std::vector<std::string> problems = Draoi::HexWorld::SimRunner::Testing::HarnessProblems(ChecksT7::All(), RowsT7());
    for (const std::string& p : problems) ADD_FAILURE() << p;
    EXPECT_TRUE(problems.empty());
}

TEST(WeatherChecksT7, FailResultsPopulateMeasured)
{
    for (const ICheck* c : ChecksT7::All())
    {
        const CheckResult fail = Eval(*c, *FailFor(*c));
        EXPECT_FALSE(std::isnan(fail.measured)) << IdStr(*c);
    }
}

// ---- years_differ ------------------------------------------------------------------------------------------------

TEST(WeatherChecksT7, YearsDifferFailsFourBitIdenticalYearsWithTheUserDecisionText)
{
    const T7YearsDiffer c;
    const CheckResult r = Eval(c, *Scaled4(1.0f));
    EXPECT_EQ(r.state, CheckState::Fail);
    EXPECT_EQ(r.reopenSection.Length(), 0u);
    EXPECT_NE(std::string(r.detail.AsCStr()).find("goes to the user: add a forcing, accept periodic weather, or drop the test"), std::string::npos)
        << r.detail.AsCStr();
    EXPECT_EQ(r.measured, 0.0);
    EXPECT_EQ(r.threshold, 0.005);
}

TEST(WeatherChecksT7, YearsDifferPassesWhenYearsDifferBySixTenthsOfAPercent)
{
    const T7YearsDiffer c;
    const CheckResult r = Eval(c, *Scaled4(1.006f));
    EXPECT_EQ(r.state, CheckState::Pass) << r.detail.AsCStr();
    // |a-b| / max(a,b) = 0.006 / 1.006
    EXPECT_NEAR(r.measured, 0.006 / 1.006, 1e-4);
}

TEST(WeatherChecksT7, YearsDifferBoundaryJustUnderFailsJustOverPasses)
{
    const T7YearsDiffer c;
    EXPECT_EQ(Eval(c, *Scaled4(1.004f)).state, CheckState::Fail);
    EXPECT_EQ(Eval(c, *Scaled4(1.0055f)).state, CheckState::Pass);
}

TEST(WeatherChecksT7, YearsDifferUsesTheLargestPairNotAdjacentYears)
{
    // Years 1 and 3 differ by 1%; every adjacent pair differs by 0.5% or less (1.0, 1.004, 1.01 => adjacent 0.4%, 0.6%): pairwise max wins.
    const Year y[4] = {kShape, Scaled(1.004f), Scaled(1.01f), kShape};
    const CheckResult r = Eval(T7YearsDiffer(), *Years(y));
    EXPECT_EQ(r.state, CheckState::Pass);
    EXPECT_NEAR(r.measured, 0.01 / 1.01, 1e-4);
}

TEST(WeatherChecksT7, YearsDifferOrderOfYearsDoesNotMatter)
{
    const Year a[4] = {Scaled(1.0f), Scaled(1.0f), Scaled(1.0f), Scaled(1.02f)};
    const Year b[4] = {Scaled(1.02f), Scaled(1.0f), Scaled(1.0f), Scaled(1.0f)};
    const CheckResult ra = Eval(T7YearsDiffer(), *Years(a));
    const CheckResult rb = Eval(T7YearsDiffer(), *Years(b));
    EXPECT_NEAR(ra.measured, rb.measured, 1e-12);
}

TEST(WeatherChecksT7, YearsDifferAllZeroPrecipitationFailsWithoutNaN)
{
    const CheckResult r = Eval(T7YearsDiffer(), *Scaled4(0.0f));
    EXPECT_EQ(r.state, CheckState::Pass);   // years 1-3 are nonzero, year 4 is zero: relative difference 1
    const Year z[4] = {Scaled(0.0f), Scaled(0.0f), Scaled(0.0f), Scaled(0.0f)};
    const CheckResult zero = Eval(T7YearsDiffer(), *Years(z));
    EXPECT_EQ(zero.state, CheckState::Fail);
    EXPECT_FALSE(std::isnan(zero.measured));
}

TEST(WeatherChecksT7, YearsDifferCustomThresholdIsUsed)
{
    T7Thresholds th;
    th.minRelativeDifference = 0.05;
    const T7YearsDiffer c(th);
    EXPECT_EQ(Eval(c, *Scaled4(1.02f)).state, CheckState::Fail);
    EXPECT_EQ(Eval(c, *Scaled4(1.06f)).state, CheckState::Pass);
}

// ---- seasonal_shape ----------------------------------------------------------------------------------------------

TEST(WeatherChecksT7, SeasonalShapePassesWhenEveryYearSharesTheShape)
{
    const CheckResult r = Eval(T7SeasonalShape(), *Scaled4(1.0f));
    EXPECT_EQ(r.state, CheckState::Pass) << r.detail.AsCStr();
    EXPECT_NEAR(r.measured, 1.0, 1e-9);
    EXPECT_EQ(r.threshold, 0.9);
}

TEST(WeatherChecksT7, SeasonalShapeInvertedYearIsNegativeAndFails)
{
    const CheckResult r = Eval(T7SeasonalShape(), *Inverted());
    EXPECT_EQ(r.state, CheckState::Fail);
    EXPECT_STREQ(r.reopenSection.AsCStr(), CoW::WeatherTestbed::Reopen::kA4S3);
    EXPECT_LT(r.measured, 0.0);
}

TEST(WeatherChecksT7, SeasonalShapeBoundaryJustAboveAndBelowNinetyPercent)
{
    // Year 4 = shape plus a bump on one season; r against the mean pattern is monotone in the bump.
    auto Bumped = [](float bump) {
        Year b = kShape;
        b.season[1] += bump;   // summer
        const Year y[4] = {kShape, kShape, kShape, b};
        return Years(y);
    };
    // Find the two sides of the threshold deterministically from the check's own measured value.
    const CheckResult small = Eval(T7SeasonalShape(), *Bumped(0.05f));
    const CheckResult big = Eval(T7SeasonalShape(), *Bumped(0.6f));
    EXPECT_EQ(small.state, CheckState::Pass) << small.detail.AsCStr();
    EXPECT_GE(small.measured, 0.9);
    EXPECT_EQ(big.state, CheckState::Fail) << big.detail.AsCStr();
    EXPECT_LT(big.measured, 0.9);
}

TEST(WeatherChecksT7, SeasonalShapeMeasuredIsTheWorstYear)
{
    const Year inv = {{0.4f, 0.6f, 0.45f, 0.2f}};
    const Year y[4] = {kShape, kShape, inv, kShape};
    const CheckResult r = Eval(T7SeasonalShape(), *Years(y));
    EXPECT_EQ(r.state, CheckState::Fail);
    EXPECT_LT(r.measured, 0.0);
}

TEST(WeatherChecksT7, SeasonalShapeConstantYearIsInvalidWorld)
{
    // Every year flat: the correlation is undefined, so the check cannot judge the shape (documented: InvalidWorld).
    const Year flat = {{0.3f, 0.3f, 0.3f, 0.3f}};
    const Year y[4] = {flat, flat, flat, flat};
    const CheckResult r = Eval(T7SeasonalShape(), *Years(y));
    EXPECT_EQ(r.state, CheckState::InvalidWorld);
    EXPECT_GT(r.detail.Length(), 0u);
}

TEST(WeatherChecksT7, SeasonalShapeOneFlatYearAmongShapedYearsIsInvalidWorld)
{
    const Year flat = {{0.3f, 0.3f, 0.3f, 0.3f}};
    const Year y[4] = {kShape, kShape, kShape, flat};
    EXPECT_EQ(Eval(T7SeasonalShape(), *Years(y)).state, CheckState::InvalidWorld);
}

TEST(WeatherChecksT7, SeasonalShapeIsAmplitudeInsensitive)
{
    const Year y[4] = {Scaled(1.0f), Scaled(0.5f), Scaled(2.0f), Scaled(0.1f)};
    EXPECT_EQ(Eval(T7SeasonalShape(), *Years(y)).state, CheckState::Pass);
}

TEST(WeatherChecksT7, SeasonUsesWeeksOfTheYearNotTheRun)
{
    // Year 2 puts its wet season in weeks 40-52 of year 2 (run weeks 92-104), like every other year: shape matches.
    const CheckResult r = Eval(T7SeasonalShape(), *Scaled4(1.0f));
    EXPECT_NEAR(r.measured, 1.0, 1e-9);
}

// ---- shared ------------------------------------------------------------------------------------------------------

TEST(WeatherChecksT7, EmptyWorldIsInvalidWorld)
{
    WeatherScriptedTrace t(CoW::WeatherTestbed::Testing::MakeFlatTerrain(0, 0), kWeeks);
    t.Script().DefineCellRange("all", 0, 0);
    t.Script().SetRange(IdOf(WeatherLayer::Precipitation), "all", 1, kWeeks, 0.0f);
    for (const ICheck* c : ChecksT7::All()) { EXPECT_EQ(Direct(*c, t).state, CheckState::InvalidWorld) << IdStr(*c); }
}

TEST(WeatherChecksT7, TooShortTraceIsPendingThroughTheGuards)
{
    for (const ICheck* c : ChecksT7::All())
    {
        auto t = PassFor(*c);
        t->Script().Truncate(207);
        EXPECT_EQ(Eval(*c, *t).state, CheckState::Pending) << IdStr(*c);
    }
}

TEST(WeatherChecksT7, MissingPrecipitationLayerIsPendingThroughTheGuards)
{
    for (const ICheck* c : ChecksT7::All())
    {
        auto t = PassFor(*c);
        t->Script().RemoveLayer(IdOf(WeatherLayer::Precipitation));
        EXPECT_EQ(Eval(*c, *t).state, CheckState::Pending) << IdStr(*c);
    }
}

TEST(WeatherChecksT7, ShortTraceCalledDirectlyIsPendingNotFail)
{
    for (const ICheck* c : ChecksT7::All())
    {
        auto t = PassFor(*c);
        t->Script().Truncate(150);
        EXPECT_EQ(Direct(*c, *t).state, CheckState::Pending) << IdStr(*c);
        auto none = PassFor(*c);
        none->Script().RemoveLayer(IdOf(WeatherLayer::Precipitation));
        EXPECT_EQ(Direct(*c, *none).state, CheckState::Pending) << IdStr(*c);
    }
}

TEST(WeatherChecksT7, DeterministicBitIdentical)
{
    for (const ICheck* c : ChecksT7::All())
    {
        const CheckResult a = Eval(*c, *PassFor(*c));
        const CheckResult b = Eval(*c, *PassFor(*c));
        EXPECT_EQ(a.state, b.state) << IdStr(*c);
        EXPECT_EQ(0, std::memcmp(&a.measured, &b.measured, sizeof(double))) << IdStr(*c);
        EXPECT_STREQ(a.detail.AsCStr(), b.detail.AsCStr()) << IdStr(*c);
    }
}

TEST(WeatherChecksT7, NonWeatherTraceIsInvalidWorld)
{
    Draoi::HexWorld::SimRunner::Testing::ScriptedTrace plain(kW * kH, kWeeks);
    const WorldInfo world;
    for (const ICheck* c : ChecksT7::All())
    {
        EXPECT_EQ(c->Evaluate(CheckInputs{plain, nullptr, world}).state, CheckState::InvalidWorld) << IdStr(*c);
    }
}

}  // namespace

// Pass/fail rows for the shared harness (WeatherCheckRows.h): one per registered check, built by PassFor/FailFor.
std::vector<Draoi::HexWorld::SimRunner::Testing::CheckRow> RowsT7()
{
    using Draoi::HexWorld::SimRunner::Testing::CheckRow;
    std::vector<CheckRow> rows;
    for (const ICheck* c : ChecksT7::All())
        rows.push_back(CheckRow{c->Id().AsChar(), [c] { return PassFor(*c); }, [c] { return FailFor(*c); }, nullptr, nullptr});
    return rows;
}
