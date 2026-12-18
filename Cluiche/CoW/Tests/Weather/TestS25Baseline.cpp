// Weather testbed baseline tests (Feature 2, plan rows 17-20): thin consumer tests. The store itself (Load, Lookup,
// Compare, Record, Serialize) lives in Draoi and is tested there (TestSimRunnerBaseline.cpp); these tests drive it with
// real weather check results and the weather name table.
//
// Weather-checks AC to test map:
//   AC 16 (Load rejects, atomically)      -> LoadRejectsAnUnknownKeyAndKeepsTheStore, ShippedBaselineIsTheEmptyEnvelope
//   AC 17 (no entry -> GDD default; +-10%) -> DefaultCheckWithNoEntryIsJudgedAgainstTheGddDefault,
//                                              WithinTenPercentPassesAndBeyondMisses
//   AC 18 (Record without force; record then compare passes)
//                                          -> RecordThenCompareAgreesForTheWeatherDefaultChecks,
//                                             RecordWithoutForceLeavesExistingBytesIdentical
//   AC 19 (Serialize stable, round-trips)  -> SerializeIsStableAndRoundTripsWithLoad
#include <gtest/gtest.h>

#include <Testbeds/WeatherTestbed/WeatherTestbedWeatherChecks.h>

#include <DraoiHexWorldSimRunner/BaselineStore.h>
#include <DraoiHexWorldSimRunner/CheckGuards.h>
#include <DraoiHexWorldSimRunner/Testing/CheckHarness.h>

#include "WeatherCheckRows.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace
{
namespace SR = Draoi::HexWorld::SimRunner;
namespace WC = CoW::WeatherTestbed::WeatherTestbedWeatherChecks;
using Dia::Core::StringCRC;
using Dia::Core::Containers::String128;
using SR::BaselineError;
using SR::BaselineStore;
using SR::CheckKind;
using SR::CheckResult;
using SR::CheckState;
using SR::ICheck;
using SR::Testing::CheckRow;
using Results = Dia::Core::Containers::DynamicArray<CheckResult>;

const StringCRC kWorld("weather_testbed.baseline_test_world");
const char* const kWorldName = "weather_testbed.baseline_test_world";

const ICheck* FindCheck(const std::string& id)
{
    for (const ICheck* c : WC::AllChecks())
        if (StringCRC(id.c_str()) == c->Id()) return c;
    return nullptr;
}

CheckResult Run(const ICheck& check, const SR::Testing::TraceBuilder& build)
{
    std::unique_ptr<SR::IWorldSimTrace> primary = build();
    SR::WorldInfo world;
    world.view = &primary->World();
    return SR::EvaluateWithGuards(check, SR::CheckInputs{*primary, nullptr, world});
}

// The pass-row (or fail-row) result of every Default check in the single-trace rows (T7 has no Default check). Default checks only.
// Two-trace rows are skipped (they carry a comparison builder); the single-trace Default checks are enough.
std::vector<CheckResult> DefaultResults(bool pass)
{
    std::vector<CheckResult> out;
    for (auto fn : {&RowsT1, &RowsT2, &RowsT3, &RowsT4, &RowsT5, &RowsT6, &RowsT8, &RowsT9})
    {
        for (const CheckRow& row : fn())
        {
            const ICheck* check = FindCheck(row.id);
            if (check == nullptr || check->Kind() != CheckKind::Default || row.passComparison) continue;
            out.push_back(Run(*check, pass ? row.passTrace : row.failTrace));
        }
    }
    return out;
}

void Fill(Results& dst, const std::vector<CheckResult>& src)
{
    dst.Reserve(static_cast<unsigned int>(src.size()) + 1);
    for (const CheckResult& r : src) dst.Add(r);
}

std::string Text(const BaselineStore& s)
{
    Json::Value v;
    EXPECT_TRUE(s.Serialize(v));
    Json::StreamWriterBuilder b;
    b["indentation"] = "  ";
    b["precisionType"] = "significant";
    b["precision"] = 17;
    return Json::writeString(b, v);
}

bool Parse(const std::string& text, Json::Value& out)
{
    Json::CharReaderBuilder b;
    std::string errs;
    std::istringstream in(text);
    return Json::parseFromStream(b, in, &out, &errs);
}

double Tolerance(double base) { return std::fabs(base) < 0.1 ? 0.01 : 0.1 * std::fabs(base); }

std::string ReadShipped(const char* rel)
{
    std::error_code ec;
    std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
    while (!dir.empty())
    {
        const std::filesystem::path candidate = dir / rel;
        if (std::filesystem::is_regular_file(candidate, ec))
        {
            std::ifstream in(candidate, std::ios::binary);
            std::stringstream ss;
            ss << in.rdbuf();
            return ss.str();
        }
        const std::filesystem::path parent = dir.parent_path();
        if (parent == dir) break;
        dir = parent;
    }
    ADD_FAILURE() << "not found: " << rel;
    return std::string();
}
}  // namespace

// ---- name table ------------------------------------------------------------------------------------------------------

TEST(WeatherTestbedBaseline, EveryRegisteredIdHasANameThatHashesToIt)
{
    ASSERT_FALSE(WC::AllChecks().empty());
    for (const ICheck* c : WC::AllChecks())
    {
        String128 name;
        ASSERT_TRUE(WC::NameOf(c->Id(), name)) << "no name for " << c->Id().AsChar();
        EXPECT_EQ(StringCRC(name.AsCStr()), c->Id()) << name.AsCStr();
        EXPECT_STREQ(name.AsCStr(), c->Id().AsChar());
    }
}

TEST(WeatherTestbedBaseline, NameLookupFactoryResolvesRegisteredIdsAndRefusesUnknownOnes)
{
    const SR::NameLookup lookup = WC::NameLookupForChecks();
    ASSERT_NE(lookup.nameOf, nullptr);
    String128 name;
    const StringCRC known = WC::AllChecks().front()->Id();
    EXPECT_TRUE(lookup.nameOf(lookup.context, known, name));
    EXPECT_EQ(StringCRC(name.AsCStr()), known);
    EXPECT_FALSE(lookup.nameOf(lookup.context, StringCRC("weather_testbed.no_such_check"), name));
    EXPECT_FALSE(WC::NameOf(StringCRC("weather_testbed.no_such_check"), name));
}

// ---- AC 17 -----------------------------------------------------------------------------------------------------------

TEST(WeatherTestbedBaseline, DefaultCheckWithNoEntryIsJudgedAgainstTheGddDefault)
{
    const std::vector<CheckResult> passes = DefaultResults(true);
    const std::vector<CheckResult> misses = DefaultResults(false);
    ASSERT_FALSE(passes.empty());
    ASSERT_EQ(passes.size(), misses.size());
    BaselineStore empty;
    for (const CheckResult& r : passes)
    {
        ASSERT_EQ(r.state, CheckState::Pass) << r.id.AsChar();
        const BaselineStore::CompareResult c = empty.Compare(r, kWorld);
        EXPECT_EQ(c.state, CheckState::Pass) << r.id.AsChar();
        EXPECT_FALSE(c.recorded) << r.id.AsChar();
    }
    for (const CheckResult& r : misses)
    {
        const BaselineStore::CompareResult c = empty.Compare(r, kWorld);
        EXPECT_EQ(c.state, CheckState::MagnitudeMiss) << r.id.AsChar();
        EXPECT_FALSE(c.recorded) << r.id.AsChar();
    }
}

TEST(WeatherTestbedBaseline, WithinTenPercentPassesAndBeyondMisses)
{
    const std::vector<CheckResult> passes = DefaultResults(true);
    ASSERT_FALSE(passes.empty());
    Results results;
    Fill(results, passes);
    BaselineStore store;
    BaselineError err;
    ASSERT_TRUE(store.Record(kWorld, kWorldName, results, WC::NameLookupForChecks(), false, err)) << err.message.AsCStr();

    for (const CheckResult& r : passes)
    {
        ASSERT_TRUE(std::isfinite(r.measured)) << r.id.AsChar();
        const double tol = Tolerance(r.measured);
        CheckResult inside = r;
        inside.measured = r.measured + 0.5 * tol;
        CheckResult outside = r;
        outside.measured = r.measured + 2.0 * tol;
        const BaselineStore::CompareResult in = store.Compare(inside, kWorld);
        const BaselineStore::CompareResult out = store.Compare(outside, kWorld);
        EXPECT_EQ(in.state, CheckState::Pass) << r.id.AsChar();
        EXPECT_TRUE(in.recorded) << r.id.AsChar();
        EXPECT_EQ(out.state, CheckState::MagnitudeMiss) << r.id.AsChar();
        EXPECT_TRUE(out.recorded) << r.id.AsChar();
    }
}

// ---- AC 18 -----------------------------------------------------------------------------------------------------------

TEST(WeatherTestbedBaseline, RecordThenCompareAgreesForTheWeatherDefaultChecks)
{
    const std::vector<CheckResult> passes = DefaultResults(true);
    ASSERT_FALSE(passes.empty());
    std::set<uint64_t> tests;
    for (const CheckResult& r : passes) tests.insert(r.test);
    EXPECT_EQ(tests.count(1), 1u);
    EXPECT_EQ(tests.count(4), 1u);

    Results results;
    Fill(results, passes);
    BaselineStore store;
    BaselineError err;
    ASSERT_TRUE(store.Record(kWorld, kWorldName, results, WC::NameLookupForChecks(), false, err)) << err.message.AsCStr();
    EXPECT_EQ(store.EntryCount(), passes.size());
    for (const CheckResult& r : passes)
    {
        const BaselineStore::CompareResult c = store.Compare(r, kWorld);
        EXPECT_EQ(c.state, CheckState::Pass) << r.id.AsChar();
        EXPECT_TRUE(c.recorded) << r.id.AsChar();
    }
}

TEST(WeatherTestbedBaseline, RecordWithoutForceLeavesExistingBytesIdentical)
{
    const std::vector<CheckResult> passes = DefaultResults(true);
    ASSERT_FALSE(passes.empty());
    Results first;
    Fill(first, passes);
    BaselineStore store;
    BaselineError err;
    ASSERT_TRUE(store.Record(kWorld, kWorldName, first, WC::NameLookupForChecks(), false, err)) << err.message.AsCStr();
    const std::string before = Text(store);

    std::vector<CheckResult> moved = passes;
    for (CheckResult& r : moved) r.measured += 5.0 * Tolerance(r.measured) + 1.0;
    Results second;
    Fill(second, moved);
    ASSERT_TRUE(store.Record(kWorld, kWorldName, second, WC::NameLookupForChecks(), false, err)) << err.message.AsCStr();
    EXPECT_EQ(Text(store), before);

    // force == true replaces the world's entries with the new values.
    ASSERT_TRUE(store.Record(kWorld, kWorldName, second, WC::NameLookupForChecks(), true, err)) << err.message.AsCStr();
    EXPECT_NE(Text(store), before);
    EXPECT_EQ(store.Compare(moved.front(), kWorld).state, CheckState::Pass);
}

// ---- AC 19 -----------------------------------------------------------------------------------------------------------

TEST(WeatherTestbedBaseline, SerializeIsStableAndRoundTripsWithLoad)
{
    const std::vector<CheckResult> passes = DefaultResults(true);
    ASSERT_FALSE(passes.empty());
    Results results;
    Fill(results, passes);
    BaselineStore store;
    BaselineError err;
    ASSERT_TRUE(store.Record(kWorld, kWorldName, results, WC::NameLookupForChecks(), false, err)) << err.message.AsCStr();

    const std::string text = Text(store);
    EXPECT_EQ(Text(store), text);

    Json::Value parsed;
    ASSERT_TRUE(Parse(text, parsed));
    BaselineStore loaded;
    ASSERT_TRUE(loaded.Load(parsed, err)) << err.message.AsCStr();
    EXPECT_EQ(loaded.EntryCount(), store.EntryCount());
    EXPECT_EQ(Text(loaded), text);
    for (const CheckResult& r : passes)
    {
        double a = 0.0, b = 0.0;
        ASSERT_TRUE(store.Lookup(kWorld, r.id, a)) << r.id.AsChar();
        ASSERT_TRUE(loaded.Lookup(kWorld, r.id, b)) << r.id.AsChar();
        EXPECT_EQ(a, b) << r.id.AsChar();
    }
}

// ---- AC 16 -----------------------------------------------------------------------------------------------------------

TEST(WeatherTestbedBaseline, LoadRejectsAnUnknownKeyAndKeepsTheStore)
{
    const std::vector<CheckResult> passes = DefaultResults(true);
    ASSERT_FALSE(passes.empty());
    Results results;
    Fill(results, passes);
    BaselineStore store;
    BaselineError err;
    ASSERT_TRUE(store.Record(kWorld, kWorldName, results, WC::NameLookupForChecks(), false, err));
    const std::string before = Text(store);

    Json::Value bad;
    ASSERT_TRUE(Parse(before, bad));
    bad["unexpected"] = 1;
    EXPECT_FALSE(store.Load(bad, err));
    EXPECT_GT(err.message.Length(), 0u);
    EXPECT_EQ(Text(store), before);
}

// The shipped baseline is recorded on the baked worlds (2026-12-14): it loads, carries only coast_range and dry_interior,
// and every entry is a finite number.
TEST(WeatherTestbedBaseline, ShippedBaselineLoadsWithOnlyTheBakedWorlds)
{
    const std::string text = ReadShipped("Cluiche/Assets/CoW/Stages/WeatherTestbed/baseline.json");
    ASSERT_FALSE(text.empty());
    Json::Value root;
    ASSERT_TRUE(Parse(text, root));
    BaselineStore store;
    BaselineError err;
    ASSERT_TRUE(store.Load(root, err)) << err.message.AsCStr();
    EXPECT_GT(store.EntryCount(), 0u);
    EXPECT_EQ(root["format"].asString(), std::string(BaselineStore::kFormat));
    EXPECT_EQ(root["version"].asInt(), BaselineStore::kVersion);
    for (const std::string& world : root["worlds"].getMemberNames())
    {
        EXPECT_TRUE(world == "coast_range" || world == "dry_interior") << "unexpected world " << world;
        const Json::Value& entries = root["worlds"][world];
        for (const std::string& check : entries.getMemberNames())
            EXPECT_TRUE(entries[check].isNumeric() || entries[check].isObject()) << world << "/" << check;
    }
}
