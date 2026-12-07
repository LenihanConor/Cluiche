// Weather testbed Test 9 check tests (Feature 2): determinism between run A (primary) and run B (comparison).
#include <gtest/gtest.h>

#include <Shared/Weather/WeatherTestbed/Testing/WeatherScriptedTrace.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedChecksT9.h>

#include <DraoiHexWorldSimRunner/CheckGuards.h>
#include <DraoiHexWorldSimRunner/Testing/CheckHarness.h>

#include "WeatherCheckRows.h"

#include <cstring>
#include <memory>
#include <string>
#include <vector>

using namespace CoW::WeatherTestbed;
using namespace CoW::WeatherTestbed::Testing;
namespace SR = Draoi::HexWorld::SimRunner;

namespace
{
constexpr uint32_t kW = 5;
constexpr uint32_t kH = 4;
constexpr uint32_t kCells = kW * kH;
constexpr uint32_t kWeeks = 52;

// Every layer gets a distinct, week- and cell-dependent value so any swap or shift would be seen.
std::unique_ptr<WeatherScriptedTrace> MakeTrace(uint32_t weeks = kWeeks)
{
    auto t = std::make_unique<WeatherScriptedTrace>(MakeFlatTerrain(kW, kH), weeks);
    for (uint32_t l = 0; l < kWeatherLayerCount; ++l)
    {
        for (uint32_t c = 0; c < kCells; ++c)
        {
            const std::string set = "c" + std::to_string(c);
            t->Script().DefineCells(set, {c});
            for (uint32_t w = 1; w <= weeks; ++w)
                t->Script().Set(SR::LayerId(kWeatherLayerNames[l]), set, w,
                                0.01f * static_cast<float>(l + 1) + 0.001f * static_cast<float>(c) + 0.0001f * static_cast<float>(w));
        }
    }
    return t;
}

SR::CheckResult Eval(const WeatherScriptedTrace& a, const WeatherScriptedTrace* b)
{
    const SR::WorldInfo world;
    const SR::CheckInputs in{a, b, world};
    return SR::EvaluateWithGuards(ChecksT9::Determinism(), in);
}
SR::CheckResult EvalDirect(const WeatherScriptedTrace& a, const WeatherScriptedTrace* b)
{
    const SR::WorldInfo world;
    const SR::CheckInputs in{a, b, world};
    return ChecksT9::Determinism().Evaluate(in);
}
bool Contains(const SR::CheckResult& r, const std::string& s) { return std::string(r.detail.AsCStr()).find(s) != std::string::npos; }
}  // namespace

TEST(WeatherChecksT9, IdenticalTracesPass)
{
    auto a = MakeTrace();
    auto b = MakeTrace();
    const SR::CheckResult r = Eval(*a, b.get());
    EXPECT_EQ(r.state, SR::CheckState::Pass) << r.detail.AsCStr();
    EXPECT_EQ(r.kind, SR::CheckKind::Hard);
    EXPECT_EQ(r.test, 9);
    EXPECT_EQ(r.reopenSection.Length(), 0u);
    EXPECT_GT(r.detail.Length(), 0u);
    EXPECT_TRUE(Contains(r, "13")) << r.detail.AsCStr();   // says what was compared
    EXPECT_TRUE(Contains(r, "52")) << r.detail.AsCStr();
}

TEST(WeatherChecksT9, OneUlpInOneCellFailsAndNamesWeekFieldAndCell)
{
    auto a = MakeTrace();
    auto b = MakeTrace();
    b->Script().Perturb(IdOf(WeatherLayer::Moisture), 26, 7);
    const SR::CheckResult r = Eval(*a, b.get());
    EXPECT_EQ(r.state, SR::CheckState::Fail);
    EXPECT_STREQ(r.reopenSection.AsCStr(), ChecksT9::kReopen);
    EXPECT_TRUE(Contains(r, "week 26")) << r.detail.AsCStr();
    EXPECT_TRUE(Contains(r, "weather.moisture")) << r.detail.AsCStr();
    EXPECT_TRUE(Contains(r, "cell 7")) << r.detail.AsCStr();
}

TEST(WeatherChecksT9, EachSampledWeekIsCompared)
{
    for (uint32_t week : {13u, 26u, 39u, 52u})
    {
        auto a = MakeTrace();
        auto b = MakeTrace();
        b->Script().Perturb(IdOf(WeatherLayer::SnowPack), week, 0);
        const SR::CheckResult r = Eval(*a, b.get());
        EXPECT_EQ(r.state, SR::CheckState::Fail) << week;
        EXPECT_TRUE(Contains(r, "week " + std::to_string(week))) << r.detail.AsCStr();
    }
}

TEST(WeatherChecksT9, UnsampledWeeksAreNotCompared)
{
    auto a = MakeTrace();
    auto b = MakeTrace();
    b->Script().Perturb(IdOf(WeatherLayer::Moisture), 14, 3);
    EXPECT_EQ(Eval(*a, b.get()).state, SR::CheckState::Pass);
}

TEST(WeatherChecksT9, FirstDifferingWeekThenFieldThenCellIsNamed)
{
    auto a = MakeTrace();
    auto b = MakeTrace();
    b->Script().Perturb(IdOf(WeatherLayer::Moisture), 39, 2);
    b->Script().Perturb(IdOf(WeatherLayer::Temperature), 13, 9);
    b->Script().Perturb(IdOf(WeatherLayer::Temperature), 13, 4);
    b->Script().Perturb(IdOf(WeatherLayer::Pressure), 13, 1);
    const SR::CheckResult r = Eval(*a, b.get());
    EXPECT_EQ(r.state, SR::CheckState::Fail);
    EXPECT_TRUE(Contains(r, "week 13")) << r.detail.AsCStr();
    EXPECT_TRUE(Contains(r, "weather.temperature")) << r.detail.AsCStr();   // layer order: temperature before pressure
    EXPECT_TRUE(Contains(r, "cell 4")) << r.detail.AsCStr();                // lowest differing cell
}

TEST(WeatherChecksT9, EveryWeatherLayerIsCompared)
{
    for (uint32_t l = 0; l < kWeatherLayerCount; ++l)
    {
        auto a = MakeTrace();
        auto b = MakeTrace();
        b->Script().Perturb(SR::LayerId(kWeatherLayerNames[l]), 52, kCells - 1);
        const SR::CheckResult r = Eval(*a, b.get());
        EXPECT_EQ(r.state, SR::CheckState::Fail) << kWeatherLayerNames[l];
        EXPECT_TRUE(Contains(r, kWeatherLayerNames[l])) << r.detail.AsCStr();
    }
}

TEST(WeatherChecksT9, NegativeZeroVersusZeroIsAByteDifference)
{
    auto a = MakeTrace();
    auto b = MakeTrace();
    a->Script().DefineCells("z", {3});
    b->Script().DefineCells("z", {3});
    a->Script().Set(IdOf(WeatherLayer::Moisture), "z", 13, 0.0f);
    b->Script().Set(IdOf(WeatherLayer::Moisture), "z", 13, -0.0f);
    EXPECT_EQ(Eval(*a, b.get()).state, SR::CheckState::Fail);
}

TEST(WeatherChecksT9, LayerPresentInOnlyOneTraceFailsNamingTheMismatch)
{
    auto a = MakeTrace();
    auto b = MakeTrace();
    b->Script().RemoveWeek(IdOf(WeatherLayer::CloudCover), 39);
    const SR::CheckResult r = Eval(*a, b.get());   // requirements list no layers, so the guards pass
    EXPECT_EQ(r.state, SR::CheckState::Fail);
    EXPECT_TRUE(Contains(r, "weather.cloud_cover")) << r.detail.AsCStr();
    EXPECT_TRUE(Contains(r, "week 39")) << r.detail.AsCStr();
    EXPECT_GT(r.reopenSection.Length(), 0u);
}

TEST(WeatherChecksT9, LayerAbsentFromBothTracesIsNotCompared)
{
    auto a = MakeTrace();
    auto b = MakeTrace();
    a->Script().RemoveLayer(IdOf(WeatherLayer::PressureAnomaly));
    b->Script().RemoveLayer(IdOf(WeatherLayer::PressureAnomaly));
    EXPECT_EQ(Eval(*a, b.get()).state, SR::CheckState::Pass);
}

TEST(WeatherChecksT9, DifferingWeekCountsFailNamingTheMismatch)
{
    auto a = MakeTrace(52);
    auto b = MakeTrace(60);
    const SR::CheckResult r = Eval(*a, b.get());
    EXPECT_EQ(r.state, SR::CheckState::Fail);
    EXPECT_TRUE(Contains(r, "52")) << r.detail.AsCStr();
    EXPECT_TRUE(Contains(r, "60")) << r.detail.AsCStr();
    EXPECT_GT(r.reopenSection.Length(), 0u);
}

TEST(WeatherChecksT9, ComparisonShorterThanTheSampledWeeksFails)
{
    auto a = MakeTrace(52);
    auto b = MakeTrace(30);
    EXPECT_EQ(Eval(*a, b.get()).state, SR::CheckState::Fail);
}

TEST(WeatherChecksT9, ShortPrimaryIsPendingThroughTheGuards)
{
    auto a = MakeTrace(30);
    auto b = MakeTrace(52);
    EXPECT_EQ(Eval(*a, b.get()).state, SR::CheckState::Pending);
}

TEST(WeatherChecksT9, MissingComparisonIsPending)
{
    auto a = MakeTrace();
    EXPECT_EQ(Eval(*a, nullptr).state, SR::CheckState::Pending);
    EXPECT_EQ(EvalDirect(*a, nullptr).state, SR::CheckState::Pending);
}

TEST(WeatherChecksT9, DirectCallOnShortEqualTracesNeverFails)
{
    auto a = MakeTrace(20);
    auto b = MakeTrace(20);
    const SR::CheckResult r = EvalDirect(*a, b.get());   // only week 13 is within range; identical
    EXPECT_EQ(r.state, SR::CheckState::Pass) << r.detail.AsCStr();
    auto c = MakeTrace(5);
    auto d = MakeTrace(5);
    EXPECT_EQ(EvalDirect(*c, d.get()).state, SR::CheckState::InvalidWorld);   // no sampled week available
}

TEST(WeatherChecksT9, DifferentCellCountsFailNotCrash)
{
    auto a = MakeTrace();
    auto b = std::make_unique<WeatherScriptedTrace>(MakeFlatTerrain(kW + 1, kH), kWeeks);
    EXPECT_EQ(Eval(*a, b.get()).state, SR::CheckState::Fail);
}

TEST(WeatherChecksT9, ResultsAreBitIdenticalAcrossEvaluations)
{
    auto a = MakeTrace();
    auto b = MakeTrace();
    b->Script().Perturb(IdOf(WeatherLayer::Moisture), 26, 7);
    const SR::CheckResult r1 = Eval(*a, b.get());
    const SR::CheckResult r2 = Eval(*a, b.get());
    EXPECT_EQ(r1.state, r2.state);
    EXPECT_EQ(std::memcmp(&r1.measured, &r2.measured, sizeof(double)), 0);
    EXPECT_STREQ(r1.detail.AsCStr(), r2.detail.AsCStr());
}

TEST(WeatherChecksT9, IdKindAndRequirements)
{
    const auto& all = ChecksT9::All();
    ASSERT_EQ(all.size(), 1u);
    EXPECT_EQ(all[0]->Id(), Dia::Core::StringCRC("weather_testbed.t9.determinism"));
    EXPECT_EQ(all[0]->Test(), 9);
    EXPECT_EQ(all[0]->Kind(), SR::CheckKind::Hard);
    const SR::CheckRequirements req = all[0]->Requirements();
    EXPECT_EQ(req.minWeeks, 52u);
    EXPECT_EQ(req.firstWeek, 1u);
    EXPECT_TRUE(req.needsComparison);
}

TEST(WeatherChecksT9, NonWeatherTraceIsInvalidWorld)
{
    SR::Testing::ScriptedTrace scripted(4, 52);
    const SR::WorldInfo world;
    const SR::CheckInputs in{scripted, &scripted, world};
    EXPECT_EQ(ChecksT9::Determinism().Evaluate(in).state, SR::CheckState::InvalidWorld);
}

// Pass/fail rows for the shared harness (WeatherCheckRows.h): the comparison is run B, perturbed on the fail row.
std::vector<Draoi::HexWorld::SimRunner::Testing::CheckRow> RowsT9()
{
    using SR::Testing::CheckRow;
    auto same = [] { return MakeTrace(); };
    auto perturbed = [] {
        auto b = MakeTrace();
        b->Script().Perturb(IdOf(WeatherLayer::Moisture), 52, 0);
        return b;
    };
    return {CheckRow{"weather_testbed.t9.determinism", same, same, same, perturbed}};
}

TEST(WeatherChecksT9, EveryCheckHasAPassAndFailRowThatBehaves)
{
    const std::vector<std::string> problems = SR::Testing::HarnessProblems(ChecksT9::All(), RowsT9());
    for (const std::string& p : problems) ADD_FAILURE() << p;
    EXPECT_TRUE(problems.empty());
}

TEST(WeatherChecksT9, FailCarriesAReopenSection)
{
    auto a = MakeTrace();
    auto b = MakeTrace();
    b->Script().Perturb(IdOf(WeatherLayer::Moisture), 52, 0);
    const SR::CheckResult fail = SR::EvaluateWithGuards(ChecksT9::Determinism(), SR::CheckInputs{*a, b.get(), SR::WorldInfo()});
    EXPECT_EQ(fail.state, SR::CheckState::Fail);
    EXPECT_GT(fail.reopenSection.Length(), 0u);
}
