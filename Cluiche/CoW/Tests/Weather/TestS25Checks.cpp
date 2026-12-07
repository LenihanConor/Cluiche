// Weather testbed checks tests (Feature 2): the registry of shipped checks and the whole-registry sweeps.
// The guard and harness tests live in Draoi/Tests/DraoiTests/TestSimRunnerKitChecks.cpp; the per-test checks are in
// TestS25ChecksT1..T9.cpp, which also supply the pass/fail rows (WeatherCheckRows.h).
#include <gtest/gtest.h>

#include <Shared/Weather/WeatherTestbed/Testing/WeatherScriptedTrace.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedWeatherChecks.h>

#include <DraoiHexWorldSimRunner/CheckGuards.h>
#include <DraoiHexWorldSimRunner/Testing/CheckHarness.h>

#include "WeatherCheckRows.h"

#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace
{
using namespace CoW::WeatherTestbed;
namespace SR = Draoi::HexWorld::SimRunner;
using SR::CheckKind;
using SR::CheckResult;
using SR::CheckState;
using SR::ICheck;
using SR::Testing::CheckRow;
using SR::Testing::HarnessProblems;
using CoW::WeatherTestbed::Testing::WeatherScriptedTrace;

const std::vector<const ICheck*>& Registered() { return WeatherTestbedWeatherChecks::AllChecks(); }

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

// Evaluates through the guard with the trace's own terrain view (as the shared harness does).
CheckResult EvalGuarded(const ICheck& check, const SR::IWorldSimTrace& primary, const SR::IWorldSimTrace* comparison)
{
    SR::WorldInfo world;
    world.view = &primary.World();
    return SR::EvaluateWithGuards(check, SR::CheckInputs{primary, comparison, world});
}

uint64_t Bits(double d) { uint64_t u; std::memcpy(&u, &d, sizeof u); return u; }

// ---- the spec table "The nine tests as checks": every id, kind and reopen section ---------------------------------
struct Expected { const char* id; CheckKind kind; const char* reopen; };

#define REOPEN_T1 "A4 \xC2\xA7" "3\xE2\x80\x93\xC2\xA7" "4"
#define REOPEN_T2 "A4 \xC2\xA7" "5"
#define REOPEN_T3 "A4 \xC2\xA7" "2"
#define REOPEN_T4 "A4 \xC2\xA7" "3"
#define REOPEN_T5 "A4 \xC2\xA7" "7"
#define REOPEN_T6 "A4 \xC2\xA7" "4\xE2\x80\x93\xC2\xA7" "6"
#define REOPEN_T7 "A4 \xC2\xA7" "3"

// Written from docs/specs/applications/cow/systems/weathertestbed/weather-checks.md, in test order. A Default check has
// no reopen section; t7.years_differ has none either ("goes to the user", Resolved Decision 3).
const Expected kSpecChecks[] = {
    {"weather_testbed.t1.moisture_monotonic", CheckKind::Hard, REOPEN_T1},
    {"weather_testbed.t1.precip_weeks", CheckKind::Hard, REOPEN_T1},
    {"weather_testbed.t1.ocean_moisture", CheckKind::Default, ""},
    {"weather_testbed.t1.coast_moisture", CheckKind::Default, ""},
    {"weather_testbed.t1.inland_moisture", CheckKind::Default, ""},
    {"weather_testbed.t2.shadow_present", CheckKind::Hard, REOPEN_T2},
    {"weather_testbed.t2.windward_gt_leeward", CheckKind::Hard, REOPEN_T2},
    {"weather_testbed.t2.shadow_repeatable", CheckKind::Hard, REOPEN_T2},
    {"weather_testbed.t3.centre_moves", CheckKind::Hard, REOPEN_T3},
    {"weather_testbed.t3.wind_converges", CheckKind::Hard, REOPEN_T3},
    {"weather_testbed.t3.not_stationary", CheckKind::Hard, REOPEN_T3},
    {"weather_testbed.t3.ends_or_intensifies", CheckKind::Hard, REOPEN_T3},
    {"weather_testbed.t3.travel_5_cells", CheckKind::Default, ""},
    {"weather_testbed.t4.temp_extremes", CheckKind::Hard, REOPEN_T4},
    {"weather_testbed.t4.temp_smooth", CheckKind::Hard, REOPEN_T4},
    {"weather_testbed.t4.winter_wetter", CheckKind::Hard, REOPEN_T4},
    {"weather_testbed.t4.melt_crossing", CheckKind::Hard, REOPEN_T4},
    {"weather_testbed.t4.winter_summer_ratio", CheckKind::Default, ""},
    {"weather_testbed.t5.snow_builds_winter", CheckKind::Hard, REOPEN_T5},
    {"weather_testbed.t5.snow_falls_spring", CheckKind::Hard, REOPEN_T5},
    {"weather_testbed.t5.flood_follows_melt", CheckKind::Hard, REOPEN_T5},
    {"weather_testbed.t5.gw_peak_week", CheckKind::Default, ""},
    {"weather_testbed.t6.droughts_found", CheckKind::Hard, REOPEN_T6},
    {"weather_testbed.t6.inland_drier", CheckKind::Hard, REOPEN_T6},
    {"weather_testbed.t6.dry_spell_4w", CheckKind::Default, ""},
    {"weather_testbed.t7.years_differ", CheckKind::Hard, ""},
    {"weather_testbed.t7.seasonal_shape", CheckKind::Hard, REOPEN_T7},
    {"weather_testbed.t8.toggle_effective", CheckKind::Hard, "DraoiHexWorldWeather boundary"},
    {"weather_testbed.t8.edge_on_gt_off", CheckKind::Hard, "DraoiHexWorldWeather boundary"},
    {"weather_testbed.t8.interior_tolerance", CheckKind::Default, ""},
    {"weather_testbed.t9.determinism", CheckKind::Hard, "RNG/iteration order"},
};
constexpr size_t kSpecCheckCount = sizeof(kSpecChecks) / sizeof(kSpecChecks[0]);

// A minimal stand-in for Feature 4's CheckRegistry (it does not exist yet): anything with Add(const ICheck&).
struct LocalRegistry
{
    std::vector<const ICheck*> checks;
    void Add(const ICheck& c) { checks.push_back(&c); }
};
}  // namespace

// ---- registry --------------------------------------------------------------------------------------------------------

TEST(WeatherTestbedChecks, RegistryHoldsEveryCheckInTestOrderEachIdOnce)
{
    const std::vector<const ICheck*>& all = Registered();
    ASSERT_EQ(all.size(), kSpecCheckCount);
    std::set<uint64_t> seen;
    uint8_t lastTest = 0;
    for (const ICheck* c : all)
    {
        ASSERT_NE(c, nullptr);
        EXPECT_TRUE(seen.insert(c->Id().Value()).second) << "duplicate id " << c->Id().AsChar();
        EXPECT_GE(c->Test(), lastTest) << c->Id().AsChar() << " is out of test order";
        lastTest = c->Test();
    }
}

TEST(WeatherTestbedChecks, RegistryPointersAreStableAcrossCalls)
{
    const std::vector<const ICheck*>& a = WeatherTestbedWeatherChecks::AllChecks();
    const std::vector<const ICheck*>& b = WeatherTestbedWeatherChecks::AllChecks();
    EXPECT_EQ(&a, &b);
    ASSERT_EQ(a.size(), b.size());
    for (size_t i = 0; i < a.size(); ++i) EXPECT_EQ(a[i], b[i]);
}

TEST(WeatherTestbedChecks, RegisterAllAddsEachCheckOnceWithStablePointers)
{
    LocalRegistry first, second;
    WeatherTestbedWeatherChecks::RegisterAll(first);
    WeatherTestbedWeatherChecks::RegisterAll(second);
    ASSERT_EQ(first.checks.size(), Registered().size());
    ASSERT_EQ(second.checks.size(), Registered().size());
    for (size_t i = 0; i < first.checks.size(); ++i)
    {
        EXPECT_EQ(first.checks[i], Registered()[i]);
        EXPECT_EQ(first.checks[i], second.checks[i]) << first.checks[i]->Id().AsChar();
    }
    std::set<const ICheck*> unique(first.checks.begin(), first.checks.end());
    EXPECT_EQ(unique.size(), first.checks.size());
}

TEST(WeatherTestbedChecks, RegisteredIdsMatchTheSpecTableExactly)
{
    std::set<uint64_t> registered;
    for (const ICheck* c : Registered()) registered.insert(c->Id().Value());
    std::set<uint64_t> expected;
    for (const Expected& e : kSpecChecks)
    {
        expected.insert(Dia::Core::StringCRC(e.id).Value());
        EXPECT_TRUE(registered.count(Dia::Core::StringCRC(e.id).Value()) == 1) << "missing id " << e.id;
    }
    for (const ICheck* c : Registered())
        EXPECT_TRUE(expected.count(c->Id().Value()) == 1) << "extra id " << c->Id().AsChar();
}

TEST(WeatherTestbedChecks, EveryCheckHasItsSpecKindTestNumberAndRequirements)
{
    for (const Expected& e : kSpecChecks)
    {
        const ICheck* check = nullptr;
        for (const ICheck* c : Registered()) if (c->Id() == Dia::Core::StringCRC(e.id)) check = c;
        ASSERT_NE(check, nullptr) << e.id;
        EXPECT_EQ(check->Kind(), e.kind) << e.id;
        // the id says which test it belongs to: "weather_testbed.t<n>."
        EXPECT_EQ(int(check->Test()), e.id[strlen("weather_testbed.t")] - '0') << e.id;
        const SR::CheckRequirements req = check->Requirements();
        if (check->Test() == 9)
        {
            // t9.determinism compares every layer present in both runs, so it requires none (see its Requirements()).
            EXPECT_EQ(req.layers.Size(), 0u) << e.id;
            EXPECT_TRUE(req.needsComparison) << e.id;
        }
        else
        {
            EXPECT_GT(req.layers.Size(), 0u) << e.id;
        }
        EXPECT_GT(req.minWeeks, 0u) << e.id;
    }
}

TEST(WeatherTestbedChecks, HardFailsCarryTheSpecReopenSectionAndDefaultsNone)
{
    const std::vector<CheckRow> rows = AllRows();
    for (const Expected& e : kSpecChecks)
    {
        const ICheck* check = nullptr;
        for (const ICheck* c : Registered()) if (c->Id() == Dia::Core::StringCRC(e.id)) check = c;
        ASSERT_NE(check, nullptr) << e.id;
        const CheckRow* row = FindRow(rows, *check);
        ASSERT_NE(row, nullptr) << e.id;
        auto primary = row->failTrace();
        auto comparison = row->failComparison ? row->failComparison() : nullptr;
        const CheckResult fail = EvalGuarded(*check, *primary, comparison.get());
        EXPECT_STREQ(fail.reopenSection.AsCStr(), e.reopen) << e.id;
        EXPECT_EQ(fail.kind, e.kind) << e.id;
        EXPECT_EQ(fail.id, check->Id());
    }
}

TEST(WeatherTestbedChecks, EveryRegisteredCheckHasAPassAndFailRowThatBehaves)
{
    const std::vector<std::string> problems = HarnessProblems(WeatherTestbedWeatherChecks::AllChecks(), AllRows());
    for (const std::string& p : problems) ADD_FAILURE() << p;
    EXPECT_TRUE(problems.empty());
}

TEST(WeatherTestbedChecks, HarnessCatchesAMissingRow)
{
    std::vector<CheckRow> rows = AllRows();
    ASSERT_FALSE(rows.empty());
    const std::string dropped = rows[rows.size() / 2].id;
    rows.erase(rows.begin() + static_cast<std::ptrdiff_t>(rows.size() / 2));
    const std::vector<std::string> problems = HarnessProblems(Registered(), rows);
    ASSERT_EQ(problems.size(), 1u);
    EXPECT_NE(problems[0].find(dropped), std::string::npos) << problems[0];
}

TEST(WeatherTestbedChecks, EveryRowBelongsToARegisteredCheck)
{
    for (const CheckRow& r : AllRows())
    {
        bool found = false;
        for (const ICheck* c : Registered()) if (c->Id() == Dia::Core::StringCRC(r.id.c_str())) found = true;
        EXPECT_TRUE(found) << "row for unregistered id " << r.id;
    }
}

// ---- whole-registry sweeps (registry-driven: a new check is covered the moment it is registered) ---------------------

namespace
{
enum class Degenerate { NoCells, FlatLandNoWater, AllOcean };

std::unique_ptr<WeatherScriptedTrace> DegenerateWorld(Degenerate kind, uint32_t weeks)
{
    using namespace CoW::WeatherTestbed::Testing;
    const uint32_t n = kind == Degenerate::NoCells ? 0 : 8;
    auto terrain = MakeFlatTerrain(n, n);   // flat land at elevation 0.5: no mountain (>= 0.6) cells
    if (kind == Degenerate::AllOcean)
        for (uint32_t y = 0; y < n; ++y)
            for (uint32_t x = 0; x < n; ++x) SetOcean(terrain, x, y);
    return std::make_unique<WeatherScriptedTrace>(std::move(terrain), weeks);   // every layer present, all values 0
}

bool Same(const CheckResult& a, const CheckResult& b)
{
    return a.id == b.id && a.test == b.test && a.kind == b.kind && a.state == b.state && Bits(a.measured) == Bits(b.measured) &&
           Bits(a.threshold) == Bits(b.threshold) && std::string(a.detail.AsCStr()) == std::string(b.detail.AsCStr()) &&
           std::string(a.reopenSection.AsCStr()) == std::string(b.reopenSection.AsCStr());
}
}  // namespace

// (a) the same trace evaluated twice gives bit-identical measured, threshold, state and detail, for every check, on its
// pass trace and on its fail trace (the second evaluation also rebuilds the trace, so no hidden state can leak between runs).
TEST(WeatherTestbedChecks, EveryCheckIsBitIdenticalOnRepeatOnItsPassAndFailTraces)
{
    const std::vector<CheckRow> rows = AllRows();
    for (const ICheck* check : Registered())
    {
        const CheckRow* row = FindRow(rows, *check);
        ASSERT_NE(row, nullptr) << check->Id().AsChar();
        for (int which = 0; which < 2; ++which)
        {
            const SR::Testing::TraceBuilder& primaryBuilder = which == 0 ? row->passTrace : row->failTrace;
            const SR::Testing::TraceBuilder& comparisonBuilder = which == 0 ? row->passComparison : row->failComparison;
            auto primary = primaryBuilder();
            auto comparison = comparisonBuilder ? comparisonBuilder() : nullptr;
            const CheckResult a = EvalGuarded(*check, *primary, comparison.get());
            const CheckResult b = EvalGuarded(*check, *primary, comparison.get());
            EXPECT_TRUE(Same(a, b)) << check->Id().AsChar() << (which == 0 ? " pass" : " fail") << " trace: " << a.detail.AsCStr()
                                    << " vs " << b.detail.AsCStr();
            auto primary2 = primaryBuilder();
            auto comparison2 = comparisonBuilder ? comparisonBuilder() : nullptr;
            const CheckResult c = EvalGuarded(*check, *primary2, comparison2.get());
            EXPECT_TRUE(Same(a, c)) << check->Id().AsChar() << (which == 0 ? " pass" : " fail") << " rebuilt trace";
        }
    }
}

// (b) empty-band sweep. On a world with no cells every check except determinism reports InvalidWorld. On flat land with
// no water and no mountain (and on all-ocean) every band-dependent check reports InvalidWorld. The checks below are
// excluded from those two worlds because they do not depend on a terrain band, so a degenerate world is still a valid
// input for them; a newly registered check is NOT excluded until someone adds it here with a reason.
TEST(WeatherTestbedChecks, EveryBandDependentCheckReportsInvalidWorldOnEmptyBands)
{
    // id -> why it is excluded from the flat-land and all-ocean sweeps.
    const std::map<std::string, const char*> notBandDependent = {
        {"weather_testbed.t4.temp_extremes", "global mean temperature curve: no terrain band"},
        {"weather_testbed.t4.temp_smooth", "global mean temperature curve: no terrain band"},
        {"weather_testbed.t4.winter_wetter", "global mean precipitation by season: no terrain band"},
        {"weather_testbed.t6.droughts_found", "DroughtDetector over regions, not a distance band"},
        {"weather_testbed.t6.dry_spell_4w", "per-region dry-spell scan; flat land is one region, so it is evaluable"},
        {"weather_testbed.t7.years_differ", "global annual precipitation: no terrain band"},
        {"weather_testbed.t8.toggle_effective", "upwind-edge cells exist on any map with a wind direction"},
        {"weather_testbed.t8.edge_on_gt_off", "upwind-edge cells exist on any map with a wind direction"},
        {"weather_testbed.t9.determinism", "byte comparison of committed fields, independent of terrain"},
    };
    // all-ocean has an ocean band, so the ocean magnitude check is legitimately evaluable there.
    const std::set<std::string> oceanBandExists = {"weather_testbed.t1.ocean_moisture"};

    for (const ICheck* check : Registered())
    {
        const std::string id = check->Id().AsChar();
        const bool needsComparison = check->Requirements().needsComparison;
        for (Degenerate kind : {Degenerate::NoCells, Degenerate::FlatLandNoWater, Degenerate::AllOcean})
        {
            const uint32_t weeks = check->Requirements().minWeeks;   // exactly what the check needs, so the guard lets it evaluate
            auto primary = DegenerateWorld(kind, weeks);
            auto comparison = needsComparison ? DegenerateWorld(kind, weeks) : nullptr;
            const CheckResult r = EvalGuarded(*check, *primary, comparison.get());
            EXPECT_GT(r.detail.Length(), 0u) << id;
            bool excluded = false;
            if (kind == Degenerate::NoCells) excluded = (id == "weather_testbed.t9.determinism");   // no cells, nothing to differ: Pass
            else excluded = notBandDependent.count(id) == 1 || (kind == Degenerate::AllOcean && oceanBandExists.count(id) == 1);
            if (excluded)
                EXPECT_NE(r.state, CheckState::Pending) << id << ": " << r.detail.AsCStr();   // still evaluated, never a silent Pending
            else
                EXPECT_EQ(r.state, CheckState::InvalidWorld) << id << " on degenerate world " << int(kind) << ": " << r.detail.AsCStr();
        }
    }
}

// (c) Pending sweep: never a Pass or Fail through the guard when data is missing.
TEST(WeatherTestbedChecks, EveryCheckIsPendingForZeroWeeksOneWeekAndAMissingLayer)
{
    for (const ICheck* check : Registered())
    {
        const std::string id = check->Id().AsChar();
        const SR::CheckRequirements req = check->Requirements();
        for (uint32_t weeks : {0u, 1u})
        {
            if (weeks >= req.minWeeks) continue;   // a check needing <= 1 week is not short here
            auto primary = DegenerateWorld(Degenerate::FlatLandNoWater, weeks);
            auto comparison = req.needsComparison ? DegenerateWorld(Degenerate::FlatLandNoWater, weeks) : nullptr;
            const CheckResult r = EvalGuarded(*check, *primary, comparison.get());
            EXPECT_EQ(r.state, CheckState::Pending) << id << " with " << weeks << " weeks: " << r.detail.AsCStr();
            EXPECT_GT(r.detail.Length(), 0u) << id;
        }
        for (unsigned int l = 0; l < req.layers.Size(); ++l)
        {
            auto primary = DegenerateWorld(Degenerate::FlatLandNoWater, req.minWeeks);
            primary->Script().RemoveLayer(req.layers[l]);
            auto comparison = req.needsComparison ? DegenerateWorld(Degenerate::FlatLandNoWater, req.minWeeks) : nullptr;
            const CheckResult r = EvalGuarded(*check, *primary, comparison.get());
            EXPECT_EQ(r.state, CheckState::Pending) << id << " missing layer " << primary->LayerName(req.layers[l]) << ": " << r.detail.AsCStr();
        }
    }
}

TEST(WeatherTestbedChecks, EveryComparisonCheckIsPendingWithoutAComparisonRun)
{
    size_t comparisonChecks = 0;
    for (const ICheck* check : Registered())
    {
        if (!check->Requirements().needsComparison) continue;
        ++comparisonChecks;
        auto primary = DegenerateWorld(Degenerate::FlatLandNoWater, check->Requirements().minWeeks);
        const CheckResult r = EvalGuarded(*check, *primary, nullptr);
        EXPECT_EQ(r.state, CheckState::Pending) << check->Id().AsChar() << ": " << r.detail.AsCStr();
    }
    EXPECT_GT(comparisonChecks, 0u);   // t2.shadow_repeatable, the t8 pair and t9.determinism
}
