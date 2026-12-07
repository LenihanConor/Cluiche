// Weather testbed Test 2 check tests (Feature 2): crest finder and the three rain-shadow checks.
#include <gtest/gtest.h>

#include <Shared/Weather/WeatherTestbed/Testing/WeatherScriptedTrace.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedChecksT2.h>

#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DraoiHexWorldSimRunner/CheckGuards.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

using namespace CoW::WeatherTestbed;
using namespace CoW::WeatherTestbed::Testing;
namespace SR = Draoi::HexWorld::SimRunner;

namespace
{
constexpr uint32_t kW = 7;
constexpr uint32_t kH = 9;
constexpr uint32_t kWeeks = 13;
constexpr float kNorthWindLat = 0.30f;   // prevailing angle = pi/2 exactly: direction 1 (N), not a tie

uint32_t Idx(uint32_t x, uint32_t y) { return y * kW + x; }

// Flat 0.5 land, uniform latitude 0.30 (north wind: downwind = row - 1, upwind = row + 1).
Draoi::HexWorld::Weather::WeatherTerrain NorthWindTerrain()
{
    Draoi::HexWorld::Weather::WeatherTerrain t = MakeFlatTerrain(kW, kH);
    for (uint32_t i = 0; i < t.latitude.Size(); ++i) t.latitude[i] = kNorthWindLat;
    return t;
}

// One ridge per listed column at row 4; windward cells (rows 5..7) and leeward cells (rows 3..1) get per-column values.
struct Ridge { uint32_t col; float windward; float leeward; };

std::unique_ptr<WeatherScriptedTrace> MakeTrace(const std::vector<Ridge>& ridges, uint32_t weeks = kWeeks)
{
    Draoi::HexWorld::Weather::WeatherTerrain terrain = NorthWindTerrain();
    for (const Ridge& r : ridges) SetElevation(terrain, r.col, 4, 0.8f);
    auto trace = std::make_unique<WeatherScriptedTrace>(std::move(terrain), weeks);
    const SR::LayerId precip = IdOf(WeatherLayer::Precipitation);
    int n = 0;
    for (const Ridge& r : ridges)
    {
        const std::string wn = "w" + std::to_string(n), ln = "l" + std::to_string(n);
        ++n;
        trace->Script().DefineCells(wn, {Idx(r.col, 5), Idx(r.col, 6), Idx(r.col, 7)});
        trace->Script().DefineCells(ln, {Idx(r.col, 3), Idx(r.col, 2), Idx(r.col, 1)});
        trace->Script().SetRange(precip, wn, 1, weeks, r.windward);
        trace->Script().SetRange(precip, ln, 1, weeks, r.leeward);
    }
    return trace;
}

std::vector<uint32_t> Crests(const Draoi::HexWorld::Weather::WeatherTerrain& t, float elev = 0.6f)
{
    Dia::Core::Containers::DynamicArray<uint32_t> out;
    const bool ok = ChecksT2::FindCrestCells(t, Draoi::HexWorld::Weather::WesterlyBand(), elev, out);
    EXPECT_TRUE(ok);
    std::vector<uint32_t> v;
    for (uint32_t i = 0; i < out.Size(); ++i) v.push_back(out[i]);
    return v;
}

SR::CheckResult Eval(const SR::ICheck& c, const WeatherScriptedTrace& primary, const WeatherScriptedTrace* cmp = nullptr)
{
    const SR::WorldInfo world;
    const SR::CheckInputs in{primary, cmp, world};
    return SR::EvaluateWithGuards(c, in);
}
SR::CheckResult EvalDirect(const SR::ICheck& c, const WeatherScriptedTrace& primary, const WeatherScriptedTrace* cmp = nullptr)
{
    const SR::WorldInfo world;
    const SR::CheckInputs in{primary, cmp, world};
    return c.Evaluate(in);
}

const std::vector<Ridge> kThreeShadowed = {{1, 0.4f, 0.1f}, {3, 0.4f, 0.1f}, {5, 0.4f, 0.1f}};
const std::vector<Ridge> kTwoShadowed = {{1, 0.4f, 0.1f}, {3, 0.4f, 0.1f}, {5, 0.4f, 0.4f}};

const ChecksT2::ShadowPresent    kPresent;
const ChecksT2::WindwardGtLeeward kGt;
const ChecksT2::ShadowRepeatable  kRepeat;
}  // namespace

// --- crest finder ---------------------------------------------------------------------------------------------------

TEST(WeatherChecksT2, CrestRidgeCellIsACrest)
{
    auto t = MakeTrace({{2, 0.4f, 0.1f}});
    EXPECT_EQ(Crests(t->Terrain()), std::vector<uint32_t>{Idx(2, 4)});
}

TEST(WeatherChecksT2, CrestPlateauOfThreeIsNotACrestInTheMiddle)
{
    auto terrain = NorthWindTerrain();
    for (uint32_t y = 3; y <= 5; ++y) SetElevation(terrain, 2, y, 0.8f);
    // Ends are one-sided steps (crests); the middle equals both neighbours (not a crest).
    EXPECT_EQ(Crests(terrain), (std::vector<uint32_t>{Idx(2, 3), Idx(2, 5)}));
}

TEST(WeatherChecksT2, CrestFullyFlatHighPlateauHasNoCrests)
{
    auto terrain = NorthWindTerrain();
    for (uint32_t i = 0; i < terrain.elevation.Size(); ++i) terrain.elevation[i] = 0.8f;
    EXPECT_TRUE(Crests(terrain).empty());
}

TEST(WeatherChecksT2, CrestOneSidedStepIsACrest)
{
    auto terrain = NorthWindTerrain();
    SetElevation(terrain, 2, 4, 0.8f);
    SetElevation(terrain, 2, 5, 0.8f);   // upwind neighbour of (2,4) equal; downwind lower
    EXPECT_EQ(Crests(terrain), (std::vector<uint32_t>{Idx(2, 4), Idx(2, 5)}));
}

TEST(WeatherChecksT2, CrestOnASlopeIsNotACrest)
{
    auto terrain = NorthWindTerrain();
    SetElevation(terrain, 2, 5, 0.5f);
    SetElevation(terrain, 2, 4, 0.7f);
    SetElevation(terrain, 2, 3, 0.8f);   // downwind higher: (2,4) is not a maximum; (2,3) is
    const std::vector<uint32_t> c = Crests(terrain);
    EXPECT_EQ(std::count(c.begin(), c.end(), Idx(2, 4)), 0);
    EXPECT_EQ(std::count(c.begin(), c.end(), Idx(2, 3)), 1);
}

TEST(WeatherChecksT2, CrestElevationThresholdIsInclusive)
{
    auto terrain = NorthWindTerrain();
    SetElevation(terrain, 2, 4, 0.6f);
    EXPECT_EQ(Crests(terrain), std::vector<uint32_t>{Idx(2, 4)});
    SetElevation(terrain, 2, 4, 0.5999f);
    EXPECT_TRUE(Crests(terrain).empty());
}

TEST(WeatherChecksT2, CrestThresholdComesFromTheParameter)
{
    auto terrain = NorthWindTerrain();
    SetElevation(terrain, 2, 4, 0.7f);
    EXPECT_TRUE(Crests(terrain, 0.75f).empty());
    EXPECT_EQ(Crests(terrain, 0.7f).size(), 1u);
}

TEST(WeatherChecksT2, CrestWaterCellsAreNotCrests)
{
    for (int kind = 0; kind < 3; ++kind)
    {
        auto terrain = NorthWindTerrain();
        SetElevation(terrain, 2, 4, 0.8f);
        if (kind == 0) SetOcean(terrain, 2, 4);
        if (kind == 1) SetLake(terrain, 2, 4);
        if (kind == 2) SetRiver(terrain, 2, 4);
        EXPECT_TRUE(Crests(terrain).empty()) << kind;
    }
}

TEST(WeatherChecksT2, CrestOnTheMapEdgeIsNotACrest)
{
    auto terrain = NorthWindTerrain();
    SetElevation(terrain, 2, 0, 0.9f);        // downwind neighbour is off-map
    SetElevation(terrain, 4, kH - 1, 0.9f);   // upwind neighbour is off-map
    EXPECT_TRUE(Crests(terrain).empty());
}

TEST(WeatherChecksT2, CrestUsesThePrevailingDirectionOfTheCellLatitude)
{
    // Latitude 0.45 -> west wind: tie, even column snaps to SW (3): downwind SW, upwind NE (0).
    auto terrain = MakeFlatTerrain(kW, kH);
    for (uint32_t i = 0; i < terrain.latitude.Size(); ++i) terrain.latitude[i] = 0.45f;
    const Dia::Geometry2D::HexTopology topo(kW, kH);
    const uint32_t c = Idx(2, 4);
    SetElevation(terrain, 2, 4, 0.8f);
    const uint32_t sw = topo.NeighbourAt(c, 3);
    terrain.elevation[sw] = 0.9f;   // downwind higher: not a crest under a SW wind
    std::vector<uint32_t> west = Crests(terrain);
    EXPECT_EQ(std::count(west.begin(), west.end(), c), 0);

    // Same elevations under a north wind (lat 0.30): SW is not on the wind line, so c is a crest.
    for (uint32_t i = 0; i < terrain.latitude.Size(); ++i) terrain.latitude[i] = kNorthWindLat;
    std::vector<uint32_t> north = Crests(terrain);
    EXPECT_EQ(std::count(north.begin(), north.end(), c), 1);
}

TEST(WeatherChecksT2, CrestFinderRejectsAnInconsistentTerrain)
{
    Draoi::HexWorld::Weather::WeatherTerrain empty;
    Dia::Core::Containers::DynamicArray<uint32_t> out;
    EXPECT_FALSE(ChecksT2::FindCrestCells(empty, Draoi::HexWorld::Weather::WesterlyBand(), 0.6f, out));
    EXPECT_EQ(out.Size(), 0u);
}

// --- t2.shadow_present ----------------------------------------------------------------------------------------------

TEST(WeatherChecksT2, ShadowPresentPassesWithThreeShadowedCrests)
{
    auto t = MakeTrace(kThreeShadowed);
    const SR::CheckResult r = Eval(kPresent, *t);
    EXPECT_EQ(r.state, SR::CheckState::Pass);
    EXPECT_EQ(r.measured, 3.0);
    EXPECT_EQ(r.threshold, 3.0);
    EXPECT_GT(r.detail.Length(), 0u);
    EXPECT_EQ(r.kind, SR::CheckKind::Hard);
    EXPECT_EQ(r.test, 2);
}

TEST(WeatherChecksT2, ShadowPresentFailsWithTwoShadowedCrestsAndCarriesReopen)
{
    auto t = MakeTrace(kTwoShadowed);
    const SR::CheckResult r = Eval(kPresent, *t);
    EXPECT_EQ(r.state, SR::CheckState::Fail);
    EXPECT_EQ(r.measured, 2.0);
    EXPECT_STREQ(r.reopenSection.AsCStr(), ChecksT2::kReopen);
    EXPECT_GT(r.detail.Length(), 0u);
}

TEST(WeatherChecksT2, ShadowPresentMinCrestsComesFromThresholds)
{
    auto t = MakeTrace(kThreeShadowed);
    ChecksT2::T2Thresholds th;
    th.minShadowCrests = 4;
    EXPECT_EQ(Eval(ChecksT2::ShadowPresent(th), *t).state, SR::CheckState::Fail);
    th.minShadowCrests = 3;
    EXPECT_EQ(Eval(ChecksT2::ShadowPresent(th), *t).state, SR::CheckState::Pass);
}

TEST(WeatherChecksT2, ShadowRatioBoundaryIsInclusive)
{
    // leeward exactly half the windward (0.2f is exactly half of 0.4f): shadowed. Just above: not.
    auto at = MakeTrace({{1, 0.4f, 0.2f}, {3, 0.4f, 0.2f}, {5, 0.4f, 0.2f}});
    EXPECT_EQ(Eval(kPresent, *at).state, SR::CheckState::Pass);
    auto above = MakeTrace({{1, 0.4f, 0.2001f}, {3, 0.4f, 0.2001f}, {5, 0.4f, 0.2001f}});
    const SR::CheckResult r = Eval(kPresent, *above);
    EXPECT_EQ(r.state, SR::CheckState::Fail);
    EXPECT_EQ(r.measured, 0.0);
}

TEST(WeatherChecksT2, DryBothSidesIsNotAShadow)
{
    auto t = MakeTrace({{1, 0.0f, 0.0f}, {3, 0.0f, 0.0f}, {5, 0.0f, 0.0f}});
    const SR::CheckResult r = Eval(kPresent, *t);
    EXPECT_EQ(r.state, SR::CheckState::Fail);
    EXPECT_EQ(r.measured, 0.0);
}

TEST(WeatherChecksT2, ShadowPresentFlankMeansUseThreeCellsEachSide)
{
    // Only the first three cells count: a wet cell four steps downwind (row 0) must not break the shadow.
    auto t = MakeTrace(kThreeShadowed);
    t->Script().DefineCells("far", {Idx(1, 0), Idx(3, 0), Idx(5, 0)});
    t->Script().SetRange(IdOf(WeatherLayer::Precipitation), "far", 1, kWeeks, 1.0f);
    EXPECT_EQ(Eval(kPresent, *t).state, SR::CheckState::Pass);
}

// --- t2.windward_gt_leeward -----------------------------------------------------------------------------------------

TEST(WeatherChecksT2, WindwardGtLeewardPasses)
{
    auto t = MakeTrace(kThreeShadowed);
    const SR::CheckResult r = Eval(kGt, *t);
    EXPECT_EQ(r.state, SR::CheckState::Pass);
    EXPECT_NEAR(r.measured, 3 * (0.4 - 0.1), 1e-6);
    EXPECT_GT(r.detail.Length(), 0u);
}

TEST(WeatherChecksT2, WindwardGtLeewardFailsWhenLeewardIsWetter)
{
    auto t = MakeTrace({{1, 0.1f, 0.4f}, {3, 0.1f, 0.4f}, {5, 0.1f, 0.4f}});
    const SR::CheckResult r = Eval(kGt, *t);
    EXPECT_EQ(r.state, SR::CheckState::Fail);
    EXPECT_STREQ(r.reopenSection.AsCStr(), ChecksT2::kReopen);
    EXPECT_LT(r.measured, 0.0);
}

TEST(WeatherChecksT2, WindwardGtLeewardEqualSumsFail)
{
    auto t = MakeTrace({{1, 0.3f, 0.3f}, {3, 0.3f, 0.3f}});
    EXPECT_EQ(Eval(kGt, *t).state, SR::CheckState::Fail);
}

TEST(WeatherChecksT2, WindwardGtLeewardIsASumNotAPerCrestTest)
{
    // One crest has a wetter leeward side, but the sums still favour the windward side.
    auto t = MakeTrace({{1, 0.5f, 0.1f}, {3, 0.5f, 0.1f}, {5, 0.1f, 0.2f}});
    EXPECT_EQ(Eval(kGt, *t).state, SR::CheckState::Pass);
}

// --- t2.shadow_repeatable -------------------------------------------------------------------------------------------

TEST(WeatherChecksT2, ShadowRepeatablePassesForTheSameShadowSet)
{
    auto a = MakeTrace(kThreeShadowed);
    auto b = MakeTrace(kThreeShadowed);
    const SR::CheckResult r = Eval(kRepeat, *a, b.get());
    EXPECT_EQ(r.state, SR::CheckState::Pass);
    EXPECT_EQ(r.measured, 0.0);
    EXPECT_GT(r.detail.Length(), 0u);
}

TEST(WeatherChecksT2, ShadowRepeatableIgnoresValueChangesThatKeepTheSet)
{
    auto a = MakeTrace(kThreeShadowed);
    auto b = MakeTrace({{1, 0.5f, 0.05f}, {3, 0.3f, 0.12f}, {5, 0.4f, 0.1f}});
    EXPECT_EQ(Eval(kRepeat, *a, b.get()).state, SR::CheckState::Pass);
}

TEST(WeatherChecksT2, ShadowRepeatableFailsWhenTheSetDiffersAndNamesTheCell)
{
    auto a = MakeTrace(kThreeShadowed);
    auto b = MakeTrace(kTwoShadowed);   // crest at column 5 is no longer shadowed
    const SR::CheckResult r = Eval(kRepeat, *a, b.get());
    EXPECT_EQ(r.state, SR::CheckState::Fail);
    EXPECT_STREQ(r.reopenSection.AsCStr(), ChecksT2::kReopen);
    EXPECT_EQ(r.measured, 1.0);
    const std::string cell = std::to_string(Idx(5, 4));
    EXPECT_NE(std::string(r.detail.AsCStr()).find(cell), std::string::npos) << r.detail.AsCStr();
}

TEST(WeatherChecksT2, ShadowRepeatableFailsWhenTheComparisonHasAnExtraShadowCrest)
{
    auto a = MakeTrace(kTwoShadowed);
    auto b = MakeTrace(kThreeShadowed);
    EXPECT_EQ(Eval(kRepeat, *a, b.get()).state, SR::CheckState::Fail);
}

TEST(WeatherChecksT2, ShadowRepeatableBothEmptyShadowSetsAreRepeatable)
{
    auto a = MakeTrace({{1, 0.3f, 0.3f}});
    auto b = MakeTrace({{1, 0.3f, 0.3f}});
    EXPECT_EQ(Eval(kRepeat, *a, b.get()).state, SR::CheckState::Pass);
}

// --- shared: empty band, Pending, determinism, requirements --------------------------------------------------------

TEST(WeatherChecksT2, NoCrestsIsInvalidWorldForAllThree)
{
    auto a = std::make_unique<WeatherScriptedTrace>(NorthWindTerrain(), kWeeks);
    auto b = std::make_unique<WeatherScriptedTrace>(NorthWindTerrain(), kWeeks);
    const SR::CheckResult p = Eval(kPresent, *a);
    const SR::CheckResult g = Eval(kGt, *a);
    const SR::CheckResult q = Eval(kRepeat, *a, b.get());
    for (const SR::CheckResult* r : {&p, &g, &q})
    {
        EXPECT_EQ(r->state, SR::CheckState::InvalidWorld);
        EXPECT_GT(r->detail.Length(), 0u);
        EXPECT_EQ(r->reopenSection.Length(), 0u);
    }
}

TEST(WeatherChecksT2, ShortTraceIsPendingThroughTheGuards)
{
    auto t = MakeTrace(kThreeShadowed, 5);
    auto full = MakeTrace(kThreeShadowed);
    EXPECT_EQ(Eval(kPresent, *t).state, SR::CheckState::Pending);
    EXPECT_EQ(Eval(kGt, *t).state, SR::CheckState::Pending);
    EXPECT_EQ(Eval(kRepeat, *t, full.get()).state, SR::CheckState::Pending);
}

TEST(WeatherChecksT2, MissingPrecipitationLayerIsPendingThroughTheGuards)
{
    auto t = MakeTrace(kThreeShadowed);
    t->Script().RemoveLayer(IdOf(WeatherLayer::Precipitation));
    EXPECT_EQ(Eval(kPresent, *t).state, SR::CheckState::Pending);
}

TEST(WeatherChecksT2, MissingComparisonIsPendingForRepeatable)
{
    auto a = MakeTrace(kThreeShadowed);
    EXPECT_EQ(Eval(kRepeat, *a).state, SR::CheckState::Pending);
}

TEST(WeatherChecksT2, DirectCallsOnShortOrEmptyDataNeverFail)
{
    auto shortTrace = MakeTrace(kThreeShadowed, 5);
    EXPECT_NE(EvalDirect(kPresent, *shortTrace).state, SR::CheckState::Fail);   // computes on the weeks present

    auto none = MakeTrace(kThreeShadowed);
    none->Script().RemoveLayer(IdOf(WeatherLayer::Precipitation));
    EXPECT_EQ(EvalDirect(kPresent, *none).state, SR::CheckState::InvalidWorld);
    EXPECT_EQ(EvalDirect(kGt, *none).state, SR::CheckState::InvalidWorld);
    EXPECT_EQ(EvalDirect(kRepeat, *none, none.get()).state, SR::CheckState::InvalidWorld);
}

TEST(WeatherChecksT2, ResultsAreBitIdenticalAcrossEvaluations)
{
    auto a = MakeTrace({{1, 0.37f, 0.11f}, {3, 0.41f, 0.13f}, {5, 0.29f, 0.07f}});
    auto b = MakeTrace(kThreeShadowed);
    for (const SR::ICheck* c : ChecksT2::All())
    {
        const SR::CheckResult r1 = Eval(*c, *a, b.get());
        const SR::CheckResult r2 = Eval(*c, *a, b.get());
        EXPECT_EQ(r1.state, r2.state);
        EXPECT_EQ(std::memcmp(&r1.measured, &r2.measured, sizeof(double)), 0);
    }
}

TEST(WeatherChecksT2, IdsKindsAndRequirements)
{
    const auto& all = ChecksT2::All();
    ASSERT_EQ(all.size(), 3u);
    const char* ids[] = {"weather_testbed.t2.shadow_present", "weather_testbed.t2.windward_gt_leeward",
                         "weather_testbed.t2.shadow_repeatable"};
    for (size_t i = 0; i < 3; ++i)
    {
        EXPECT_EQ(all[i]->Id(), Dia::Core::StringCRC(ids[i]));
        EXPECT_EQ(all[i]->Test(), 2);
        EXPECT_EQ(all[i]->Kind(), SR::CheckKind::Hard);
        const SR::CheckRequirements req = all[i]->Requirements();
        EXPECT_EQ(req.minWeeks, 13u);
        EXPECT_EQ(req.firstWeek, 1u);
        ASSERT_EQ(req.layers.Size(), 1u);
        EXPECT_EQ(req.layers[0], IdOf(WeatherLayer::Precipitation));
        EXPECT_EQ(req.needsComparison, i == 2);
    }
}

TEST(WeatherChecksT2, NonWeatherTraceIsInvalidWorld)
{
    SR::Testing::ScriptedTrace scripted(4, 13);
    const SR::WorldInfo world;
    const SR::CheckInputs in{scripted, nullptr, world};
    EXPECT_EQ(kPresent.Evaluate(in).state, SR::CheckState::InvalidWorld);
}

// Weather traces cannot go through Draoi's CheckHarness (its builders return the Draoi ScriptedTrace, whose SimKind is not
// the weather kind), so this is the same contract over WeatherScriptedTrace: a pass and a fail row per id, correct states.
TEST(WeatherChecksT2, EveryCheckHasAPassAndFailRowThatBehaves)
{
    struct Row { const char* id; std::vector<Ridge> pass, fail; bool cmp; std::vector<Ridge> cmpPass, cmpFail; };
    const Row rows[] = {
        {"weather_testbed.t2.shadow_present", kThreeShadowed, kTwoShadowed, false, {}, {}},
        {"weather_testbed.t2.windward_gt_leeward", kThreeShadowed, {{1, 0.1f, 0.4f}, {3, 0.1f, 0.4f}}, false, {}, {}},
        {"weather_testbed.t2.shadow_repeatable", kThreeShadowed, kThreeShadowed, true, kThreeShadowed, kTwoShadowed},
    };
    for (const SR::ICheck* c : ChecksT2::All())
    {
        const Row* row = nullptr;
        for (const Row& r : rows) if (Dia::Core::StringCRC(r.id) == c->Id()) row = &r;
        ASSERT_NE(row, nullptr) << c->Id().AsChar();
        auto p = MakeTrace(row->pass);
        auto pc = row->cmp ? MakeTrace(row->cmpPass) : nullptr;
        const SR::CheckResult pass = Eval(*c, *p, pc.get());
        EXPECT_EQ(pass.state, SR::CheckState::Pass) << c->Id().AsChar();
        EXPECT_GT(pass.detail.Length(), 0u);
        auto f = MakeTrace(row->fail);
        auto fc = row->cmp ? MakeTrace(row->cmpFail) : nullptr;
        const SR::CheckResult fail = Eval(*c, *f, fc.get());
        EXPECT_EQ(fail.state, SR::CheckState::Fail) << c->Id().AsChar();
        EXPECT_GT(fail.detail.Length(), 0u);
        EXPECT_GT(fail.reopenSection.Length(), 0u);
    }
}
