// Weather testbed Test 6 check tests (Feature 2): droughts and the inland gradient.
#include <gtest/gtest.h>

#include <DraoiHexWorldSimRunner/CheckGuards.h>
#include <DraoiHexWorldSimRunner/Testing/CheckHarness.h>
#include <DraoiHexWorldSimRunner/Testing/ScriptedTrace.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedReopen.h>
#include <Shared/Weather/WeatherTestbed/Testing/WeatherScriptedTrace.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedChecksT6.h>

#include "WeatherCheckRows.h"
#include <Shared/Weather/WeatherTestbed/WeatherTestbedStorms.h>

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

constexpr uint32_t kW = 16;
constexpr uint32_t kH = 16;
constexpr uint32_t kWeeks = 52;
constexpr float kWet = 0.5f;

uint32_t Cell(uint32_t col, uint32_t row) { return row * kW + col; }

// Flat land (no water) wet everywhere for `weeks`.
std::unique_ptr<WeatherScriptedTrace> Wet(uint32_t weeks = kWeeks)
{
    auto t = std::make_unique<WeatherScriptedTrace>(CoW::WeatherTestbed::Testing::MakeFlatTerrain(kW, kH), weeks);
    t->Script().DefineCellRange("all", 0, kW * kH);
    t->Script().SetRange(IdOf(WeatherLayer::Precipitation), "all", 1, weeks, kWet);
    return t;
}

// Dry (0.0) one cell over weeks w0..w1.
void Dry(WeatherScriptedTrace& t, uint32_t cell, uint32_t w0, uint32_t w1, float value = 0.0f)
{
    static int n = 0;
    const std::string name = "dry" + std::to_string(n++);
    t.Script().DefineCells(name, {cell});
    t.Script().SetRange(IdOf(WeatherLayer::Precipitation), name, w0, w1, value);
}

// Ocean column at x = 0: water distance equals the column, so the far band is columns 13..15, the near band 1..2.
std::unique_ptr<WeatherScriptedTrace> Coast(float nearValue, float farValue)
{
    auto terrain = CoW::WeatherTestbed::Testing::MakeFlatTerrain(kW, kH);
    for (uint32_t y = 0; y < kH; ++y) { CoW::WeatherTestbed::Testing::SetOcean(terrain, 0, y); }
    auto t = std::make_unique<WeatherScriptedTrace>(std::move(terrain), kWeeks);
    auto& s = t->Script();
    s.DefineCellRange("all", 0, kW * kH);
    s.SetRange(IdOf(WeatherLayer::Precipitation), "all", 1, kWeeks, kWet);
    std::vector<uint32_t> nearCells, farCells;
    for (uint32_t y = 0; y < kH; ++y)
    {
        for (uint32_t x = 1; x <= 2; ++x) { nearCells.push_back(Cell(x, y)); }
        for (uint32_t x = 13; x <= 15; ++x) { farCells.push_back(Cell(x, y)); }
    }
    s.DefineCells("near", nearCells);
    s.DefineCells("far", farCells);
    s.SetRange(IdOf(WeatherLayer::Precipitation), "near", 1, kWeeks, nearValue);
    s.SetRange(IdOf(WeatherLayer::Precipitation), "far", 1, kWeeks, farValue);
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

// A pass trace and a fail trace per check id (weather traces cannot use Draoi's CheckHarness, whose builders are not weather kind).
std::unique_ptr<WeatherScriptedTrace> PassFor(const ICheck& c)
{
    if (c.Id() == Dia::Core::StringCRC("weather_testbed.t6.droughts_found")) { auto t = Wet(); Dry(*t, 5, 10, 11); return t; }
    if (c.Id() == Dia::Core::StringCRC("weather_testbed.t6.inland_drier")) { return Coast(0.6f, 0.2f); }
    auto t = Wet(); Dry(*t, 5, 20, 23); return t;
}
std::unique_ptr<WeatherScriptedTrace> FailFor(const ICheck& c)
{
    if (c.Id() == Dia::Core::StringCRC("weather_testbed.t6.droughts_found")) { return Wet(); }
    if (c.Id() == Dia::Core::StringCRC("weather_testbed.t6.inland_drier")) { return Coast(0.2f, 0.6f); }
    auto t = Wet(); Dry(*t, 5, 20, 22); return t;
}

TEST(WeatherChecksT6, AllListsThreeChecksWithKindsAndRequirements)
{
    const auto& all = ChecksT6::All();
    ASSERT_EQ(all.size(), 3u);
    const char* ids[] = {"weather_testbed.t6.droughts_found", "weather_testbed.t6.inland_drier", "weather_testbed.t6.dry_spell_4w"};
    for (size_t i = 0; i < 3; ++i)
    {
        EXPECT_EQ(all[i]->Id(), Dia::Core::StringCRC(ids[i]));
        EXPECT_EQ(all[i]->Test(), 6);
        EXPECT_EQ(all[i]->Kind(), i == 2 ? CheckKind::Default : CheckKind::Hard);
        const CheckRequirements r = all[i]->Requirements();
        EXPECT_EQ(r.minWeeks, 52u);
        EXPECT_EQ(r.firstWeek, 1u);
        EXPECT_FALSE(r.needsComparison);
        ASSERT_EQ(r.layers.Size(), 1u);
        EXPECT_EQ(r.layers[0u], IdOf(WeatherLayer::Precipitation));
    }
}

TEST(WeatherChecksT6, EveryCheckHasAPassAndFailRowThatBehaves)
{
    const std::vector<std::string> problems = Draoi::HexWorld::SimRunner::Testing::HarnessProblems(ChecksT6::All(), RowsT6());
    for (const std::string& p : problems) ADD_FAILURE() << p;
    EXPECT_TRUE(problems.empty());
}

TEST(WeatherChecksT6, DrySpellMissNamesTheThresholdInItsDetail)
{
    const ICheck* spell = ChecksT6::All()[2];
    const CheckResult fail = Eval(*spell, *FailFor(*spell));
    EXPECT_EQ(fail.state, CheckState::MagnitudeMiss);
    EXPECT_NE(std::string(fail.detail.AsCStr()).find("below 4"), std::string::npos) << fail.detail.AsCStr();
}

TEST(WeatherChecksT6, FailResultsCarryTheSpecReopenSectionAndThreshold)
{
    for (const ICheck* c : ChecksT6::All())
    {
        const CheckResult fail = Eval(*c, *FailFor(*c));
        if (c->Kind() == CheckKind::Hard) { EXPECT_STREQ(fail.reopenSection.AsCStr(), CoW::WeatherTestbed::Reopen::kA4S4ToS6) << IdStr(*c); }
        else
        {
            EXPECT_EQ(fail.threshold, 4.0);
            EXPECT_STREQ(fail.reopenSection.AsCStr(), "");
        }
    }
}

// ---- droughts_found ----------------------------------------------------------------------------------------------

TEST(WeatherChecksT6, DroughtsFoundNeedsTheSameCellDryTwoWeeksRunning)
{
    const T6DroughtsFound c;
    auto split = Wet();
    Dry(*split, 5, 10, 10);
    Dry(*split, 6, 11, 11);   // different cells in successive weeks do not chain
    EXPECT_EQ(Eval(c, *split).state, CheckState::Fail);
    auto one = Wet();
    Dry(*one, 5, 10, 11);
    EXPECT_EQ(Eval(c, *one).state, CheckState::Pass);
}

TEST(WeatherChecksT6, DroughtsFoundPrecipitationAtTheDryThresholdIsNotDry)
{
    const T6DroughtsFound c;
    auto t = Wet();
    Dry(*t, 5, 10, 11, kDryThreshold);
    EXPECT_EQ(Eval(c, *t).state, CheckState::Fail);
    auto u = Wet();
    Dry(*u, 5, 10, 11, kDryThreshold - 0.005f);
    EXPECT_EQ(Eval(c, *u).state, CheckState::Pass);
}

TEST(WeatherChecksT6, DroughtsFoundUsesTheCustomWindow)
{
    T6Thresholds th;
    th.droughtWeeks = 3;
    const T6DroughtsFound c(th);
    auto t = Wet();
    Dry(*t, 5, 10, 11);
    EXPECT_EQ(Eval(c, *t).state, CheckState::Fail);
    Dry(*t, 5, 10, 12);
    EXPECT_EQ(Eval(c, *t).state, CheckState::Pass);
}

// ---- inland_drier ------------------------------------------------------------------------------------------------

TEST(WeatherChecksT6, InlandDrierEqualMeansFails)
{
    const T6InlandDrier c;
    const CheckResult r = Eval(c, *Coast(0.4f, 0.4f));
    EXPECT_EQ(r.state, CheckState::Fail) << r.detail.AsCStr();
    EXPECT_STREQ(r.reopenSection.AsCStr(), CoW::WeatherTestbed::Reopen::kA4S4ToS6);
}

TEST(WeatherChecksT6, InlandDrierMeasuresInlandMinusCoastalMean)
{
    const T6InlandDrier c;
    const CheckResult r = Eval(c, *Coast(0.6f, 0.2f));
    EXPECT_NEAR(r.measured, 0.2 - 0.6, 1e-6);
    EXPECT_EQ(r.threshold, 0.0);
}

TEST(WeatherChecksT6, InlandDrierBandsAreSelectedByWaterDistance)
{
    // Cells at distance 3..12 carry a wild value that must not leak into either band.
    auto t = Coast(0.6f, 0.2f);
    std::vector<uint32_t> mid;
    for (uint32_t y = 0; y < kH; ++y) { for (uint32_t x = 3; x <= 12; ++x) { mid.push_back(Cell(x, y)); } }
    t->Script().DefineCells("mid", mid);
    t->Script().SetRange(IdOf(WeatherLayer::Precipitation), "mid", 1, kWeeks, 5.0f);
    const CheckResult r = Eval(T6InlandDrier(), *t);
    EXPECT_EQ(r.state, CheckState::Pass);
    EXPECT_NEAR(r.measured, -0.4, 1e-6);
}

TEST(WeatherChecksT6, InlandDrierAnyWaterCountsLakesAndRivers)
{
    // Water column of lakes (and one river cell) instead of ocean: AnyWater makes it the distance source.
    auto terrain = CoW::WeatherTestbed::Testing::MakeFlatTerrain(kW, kH);
    for (uint32_t y = 0; y < kH; ++y) { CoW::WeatherTestbed::Testing::SetLake(terrain, 0, y); }
    CoW::WeatherTestbed::Testing::SetRiver(terrain, 0, 3);
    auto t = Coast(0.6f, 0.2f);
    t->MutableTerrain() = std::move(terrain);
    const CheckResult r = Eval(T6InlandDrier(), *t);
    EXPECT_EQ(r.state, CheckState::Pass) << r.detail.AsCStr();
}

TEST(WeatherChecksT6, InlandDrierNoWaterIsInvalidWorld)
{
    const CheckResult r = Eval(T6InlandDrier(), *Wet());
    EXPECT_EQ(r.state, CheckState::InvalidWorld);
    EXPECT_GT(r.detail.Length(), 0u);
}

TEST(WeatherChecksT6, InlandDrierAllWaterWorldHasNoLandBandAndIsInvalidWorld)
{
    auto terrain = CoW::WeatherTestbed::Testing::MakeFlatTerrain(kW, kH);
    for (uint32_t y = 0; y < kH; ++y) { for (uint32_t x = 0; x < kW; ++x) { CoW::WeatherTestbed::Testing::SetOcean(terrain, x, y); } }
    WeatherScriptedTrace t(std::move(terrain), kWeeks);
    t.Script().DefineCellRange("all", 0, kW * kH);
    t.Script().SetRange(IdOf(WeatherLayer::Precipitation), "all", 1, kWeeks, kWet);
    const CheckResult r = Eval(T6InlandDrier(), t);
    EXPECT_EQ(r.state, CheckState::InvalidWorld);
    EXPECT_GT(r.detail.Length(), 0u);
}

TEST(WeatherChecksT6, InlandDrierWorldTooSmallForSeparateBandsIsInvalidWorld)
{
    auto terrain = CoW::WeatherTestbed::Testing::MakeFlatTerrain(4, 4);
    for (uint32_t y = 0; y < 4; ++y) { CoW::WeatherTestbed::Testing::SetOcean(terrain, 0, y); }
    WeatherScriptedTrace t(std::move(terrain), kWeeks);
    t.Script().DefineCellRange("all", 0, 16);
    t.Script().SetRange(IdOf(WeatherLayer::Precipitation), "all", 1, kWeeks, kWet);
    const CheckResult r = Eval(T6InlandDrier(), t);
    EXPECT_EQ(r.state, CheckState::InvalidWorld) << r.detail.AsCStr();
}

TEST(WeatherChecksT6, InlandDrierAveragesEveryWeek)
{
    // Coastal wetter only in the second half of the year; the mean over all weeks still says inland is drier.
    auto t = Coast(0.5f, 0.5f);
    t->Script().SetRange(IdOf(WeatherLayer::Precipitation), "near", 27, kWeeks, 0.9f);
    const CheckResult r = Eval(T6InlandDrier(), *t);
    EXPECT_EQ(r.state, CheckState::Pass) << r.detail.AsCStr();
}

// ---- dry_spell_4w ------------------------------------------------------------------------------------------------

TEST(WeatherChecksT6, DrySpellBoundaryFourWeeksPassesThreeMisses)
{
    const T6DrySpell4w c;
    auto four = Wet();
    Dry(*four, 5, 20, 23);
    const CheckResult p = Eval(c, *four);
    EXPECT_EQ(p.state, CheckState::Pass);
    EXPECT_EQ(p.measured, 4.0);
    EXPECT_EQ(p.threshold, 4.0);
    auto three = Wet();
    Dry(*three, 5, 20, 22);
    const CheckResult m = Eval(c, *three);
    EXPECT_EQ(m.state, CheckState::MagnitudeMiss);
    EXPECT_EQ(m.measured, 3.0);
}

TEST(WeatherChecksT6, DrySpellStartWindowBoundaries)
{
    const T6DrySpell4w c;
    auto at14 = Wet(); Dry(*at14, 5, 14, 17);
    EXPECT_EQ(Eval(c, *at14).state, CheckState::Pass);
    auto at13 = Wet(); Dry(*at13, 5, 13, 16);
    EXPECT_EQ(Eval(c, *at13).state, CheckState::MagnitudeMiss);
    auto at39 = Wet(); Dry(*at39, 5, 39, 42);
    EXPECT_EQ(Eval(c, *at39).state, CheckState::Pass);
    auto at40 = Wet(); Dry(*at40, 5, 40, 43);
    EXPECT_EQ(Eval(c, *at40).state, CheckState::MagnitudeMiss);
}

TEST(WeatherChecksT6, DrySpellALongerSpellOutsideTheWindowDoesNotHideAQualifyingOneInside)
{
    const T6DrySpell4w c;
    auto t = Wet();
    Dry(*t, 5, 1, 10);    // overall longest, starts before the window
    Dry(*t, 9, 20, 23);   // qualifying, inside
    const CheckResult r = Eval(c, *t);
    EXPECT_EQ(r.state, CheckState::Pass) << r.detail.AsCStr();
    EXPECT_EQ(r.measured, 4.0);
}

TEST(WeatherChecksT6, DrySpellStartingBeforeTheWindowAndRunningIntoItDoesNotCount)
{
    const T6DrySpell4w c;
    auto t = Wet();
    Dry(*t, 5, 5, 30);    // starts week 5
    Dry(*t, 9, 20, 22);   // 3 weeks inside
    const CheckResult r = Eval(c, *t);
    EXPECT_EQ(r.state, CheckState::MagnitudeMiss);
    EXPECT_EQ(r.measured, 3.0);
}

TEST(WeatherChecksT6, DrySpellMeasuredIsTheLongestQualifyingRun)
{
    const T6DrySpell4w c;
    auto t = Wet();
    Dry(*t, 5, 20, 23);
    Dry(*t, 9, 30, 36);   // 7 weeks
    EXPECT_EQ(Eval(c, *t).measured, 7.0);
}

TEST(WeatherChecksT6, DrySpellDifferentCellsDoNotChain)
{
    const T6DrySpell4w c;
    auto t = Wet();
    Dry(*t, 5, 20, 21);
    Dry(*t, 6, 22, 23);
    EXPECT_EQ(Eval(c, *t).state, CheckState::MagnitudeMiss);
}

TEST(WeatherChecksT6, DrySpellCustomThresholdsAreUsed)
{
    T6Thresholds th;
    th.dryWeeksMin = 3;
    const T6DrySpell4w c(th);
    auto t = Wet();
    Dry(*t, 5, 20, 22);
    const CheckResult r = Eval(c, *t);
    EXPECT_EQ(r.state, CheckState::Pass);
    EXPECT_EQ(r.threshold, 3.0);
}

TEST(WeatherChecksT6, DrySpellNeverDryHasMeasuredZero)
{
    const CheckResult r = Eval(T6DrySpell4w(), *Wet());
    EXPECT_EQ(r.state, CheckState::MagnitudeMiss);
    EXPECT_EQ(r.measured, 0.0);
}

// ---- shared ------------------------------------------------------------------------------------------------------

TEST(WeatherChecksT6, EmptyWorldIsInvalidWorldForDryChecks)
{
    WeatherScriptedTrace t(CoW::WeatherTestbed::Testing::MakeFlatTerrain(0, 0), kWeeks);
    t.Script().DefineCellRange("all", 0, 0);
    t.Script().SetRange(IdOf(WeatherLayer::Precipitation), "all", 1, kWeeks, 0.0f);
    EXPECT_EQ(Direct(T6DroughtsFound(), t).state, CheckState::InvalidWorld);
    EXPECT_EQ(Direct(T6DrySpell4w(), t).state, CheckState::InvalidWorld);
}

TEST(WeatherChecksT6, TooShortTraceIsPendingThroughTheGuards)
{
    for (const ICheck* c : ChecksT6::All())
    {
        auto t = PassFor(*c);
        t->Script().Truncate(30);
        EXPECT_EQ(Eval(*c, *t).state, CheckState::Pending) << IdStr(*c);
    }
}

TEST(WeatherChecksT6, MissingPrecipitationLayerIsPendingThroughTheGuards)
{
    for (const ICheck* c : ChecksT6::All())
    {
        auto t = PassFor(*c);
        t->Script().RemoveLayer(IdOf(WeatherLayer::Precipitation));
        EXPECT_EQ(Eval(*c, *t).state, CheckState::Pending) << IdStr(*c);
    }
}

TEST(WeatherChecksT6, ShortTraceCalledDirectlyIsPendingNotFail)
{
    for (const ICheck* c : ChecksT6::All())
    {
        auto t = PassFor(*c);
        t->Script().Truncate(30);
        EXPECT_EQ(Direct(*c, *t).state, CheckState::Pending) << IdStr(*c);
        auto none = PassFor(*c);
        none->Script().RemoveLayer(IdOf(WeatherLayer::Precipitation));
        EXPECT_EQ(Direct(*c, *none).state, CheckState::Pending) << IdStr(*c);
    }
}

TEST(WeatherChecksT6, DeterministicBitIdentical)
{
    for (const ICheck* c : ChecksT6::All())
    {
        const CheckResult a = Eval(*c, *PassFor(*c));
        const CheckResult b = Eval(*c, *PassFor(*c));
        EXPECT_EQ(a.state, b.state) << IdStr(*c);
        EXPECT_EQ(0, std::memcmp(&a.measured, &b.measured, sizeof(double))) << IdStr(*c);
        EXPECT_STREQ(a.detail.AsCStr(), b.detail.AsCStr()) << IdStr(*c);
    }
}

TEST(WeatherChecksT6, NonWeatherTraceIsInvalidWorld)
{
    Draoi::HexWorld::SimRunner::Testing::ScriptedTrace plain(kW * kH, kWeeks);
    const WorldInfo world;
    for (const ICheck* c : ChecksT6::All())
    {
        EXPECT_EQ(c->Evaluate(CheckInputs{plain, nullptr, world}).state, CheckState::InvalidWorld) << IdStr(*c);
    }
}

}  // namespace

// Pass/fail rows for the shared harness (WeatherCheckRows.h): one per registered check, built by PassFor/FailFor.
std::vector<Draoi::HexWorld::SimRunner::Testing::CheckRow> RowsT6()
{
    using Draoi::HexWorld::SimRunner::Testing::CheckRow;
    std::vector<CheckRow> rows;
    for (const ICheck* c : ChecksT6::All())
        rows.push_back(CheckRow{c->Id().AsChar(), [c] { return PassFor(*c); }, [c] { return FailFor(*c); }, nullptr, nullptr});
    return rows;
}
