// SimRunner check kit tests: the requirement guard and the table-driven pass/fail harness.
#include <gtest/gtest.h>

#include <DraoiHexWorldSimRunner/CheckGuards.h>
#include <DraoiHexWorldSimRunner/CheckTypes.h>
#include <DraoiHexWorldSimRunner/Testing/CheckHarness.h>
#include <DraoiHexWorldSimRunner/Testing/ScriptedTrace.h>
#include <DraoiHexWorldSimRunner/WorldSimTrace.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

using namespace Draoi::HexWorld::SimRunner;
using namespace Draoi::HexWorld::SimRunner::Testing;

namespace
{
const LayerId kM("test.a");
const LayerId kT("test.b");

class StubCheck : public ICheck
{
public:
    StubCheck(const char* id, CheckRequirements req, CheckState result = CheckState::Pass, CheckKind kind = CheckKind::Hard)
        : mId(id), mReq(req), mResult(result), mKind(kind) {}
    Dia::Core::StringCRC Id() const override { return mId; }
    uint8_t              Test() const override { return 1; }
    CheckKind            Kind() const override { return mKind; }
    CheckRequirements    Requirements() const override { return mReq; }
    CheckResult Evaluate(const CheckInputs& in) const override
    {
        ++mCalls;
        CheckResult r;
        r.id = mId;
        r.test = 1;
        r.kind = mKind;
        r.state = mResult;
        r.measured = in.primary.Cell(kM, 1, 0) * 0.1 + in.primary.Cell(kM, 2, 1) / 3.0;
        r.detail.SetText("stub");
        return r;
    }
    mutable int mCalls = 0;
private:
    Dia::Core::StringCRC mId;
    CheckRequirements    mReq;
    CheckState           mResult;
    CheckKind            mKind;
};

std::unique_ptr<ScriptedTrace> Trace(uint32_t weeks) { return std::make_unique<ScriptedTrace>(4, weeks); }

uint64_t Bits(double d) { uint64_t u; std::memcpy(&u, &d, sizeof u); return u; }
}  // namespace

// ---- Table-driven harness ----

TEST(SimRunnerKitChecks, EmptyCheckListHasNoHarnessProblems)
{
    const std::vector<std::string> problems = HarnessProblems({}, {});
    EXPECT_TRUE(problems.empty());
}

TEST(SimRunnerKitChecks, HarnessReportsACheckWithNoRow)
{
    StubCheck rowless("stub.rowless", CheckRequirements{});
    const std::vector<std::string> problems = HarnessProblems({&rowless}, {});
    ASSERT_EQ(problems.size(), 1u);
    EXPECT_NE(problems[0].find("stub.rowless"), std::string::npos);
}

TEST(SimRunnerKitChecks, HarnessAcceptsAStubWithBehavingRow)
{
    StubCheck good("stub.good", CheckRequirements{}, CheckState::Pass);
    // A Hard stub always returns Pass, so its fail trace cannot give Fail: the harness must flag that.
    CheckRow row{"stub.good", [] { return Trace(2); }, [] { return Trace(2); }, nullptr, nullptr};
    const std::vector<std::string> problems = HarnessProblems({&good}, {row});
    ASSERT_EQ(problems.size(), 1u);
    EXPECT_NE(problems[0].find("fail trace"), std::string::npos);
}

// A game-owned trace kind: wraps a ScriptedTrace but reports a different SimKind.
class OtherKindTrace final : public IWorldSimTrace
{
public:
    OtherKindTrace() : mInner(4, 2) {}
    Dia::Core::StringCRC SimKind() const override { return Dia::Core::StringCRC("sim.other"); }
    uint32_t     WeekCount() const override { return mInner.WeekCount(); }
    bool         Has(LayerId l, uint32_t w) const override { return mInner.Has(l, w); }
    float        Cell(LayerId l, uint32_t w, uint32_t c) const override { return mInner.Cell(l, w, c); }
    const char*  LayerName(LayerId l) const override { return mInner.LayerName(l); }
    const IWorldView& World() const override { return mInner.World(); }
    const IRegionMap& Regions() const override { return mInner.Regions(); }
private:
    ScriptedTrace mInner;
};

// Requires the OtherKindTrace kind and the trace's own world view; otherwise InvalidWorld.
class KindCheck : public ICheck
{
public:
    Dia::Core::StringCRC Id() const override { return Dia::Core::StringCRC("stub.kind"); }
    uint8_t              Test() const override { return 1; }
    CheckKind            Kind() const override { return CheckKind::Default; }
    CheckRequirements    Requirements() const override { return CheckRequirements{}; }
    CheckResult Evaluate(const CheckInputs& in) const override
    {
        CheckResult r;
        r.id = Id();
        r.test = 1;
        r.kind = CheckKind::Default;
        r.detail.SetText("kind");
        if (!(in.primary.SimKind() == Dia::Core::StringCRC("sim.other")) || in.world.view != &in.primary.World())
        {
            r.state = CheckState::InvalidWorld;
            return r;
        }
        r.measured = 1.0;
        r.state = (in.primary.WeekCount() >= 2) ? CheckState::Pass : CheckState::MagnitudeMiss;
        return r;
    }
};

TEST(SimRunnerKitChecks, HarnessAcceptsAGameOwnedTraceKindAndPassesItsOwnWorldView)
{
    KindCheck check;
    CheckRow row{"stub.kind",
                 [] { return std::make_unique<OtherKindTrace>(); },
                 [] { return std::make_unique<OtherKindTrace>(); },   // also passes: expect exactly the "fail trace" problem
                 nullptr, nullptr};
    const std::vector<std::string> problems = HarnessProblems({&check}, {row});
    ASSERT_EQ(problems.size(), 1u) << (problems.empty() ? "" : problems[0]);
    EXPECT_NE(problems[0].find("fail trace"), std::string::npos);
}

// ---- Requirement guard ----

TEST(SimRunnerKitChecks, PendingWhenARequiredLayerIsMissingAndNamesItByString)
{
    CheckRequirements req;
    req.layers.Add(kM);
    req.layers.Add(LayerId("weather.temperature"));
    req.minWeeks = 4;
    StubCheck check("stub.layers", req);
    ScriptedTrace trace(4, 4, {"test.a", "weather.temperature"});
    trace.RemoveLayer(LayerId("weather.temperature"));
    const WorldInfo world;
    const CheckResult r = EvaluateWithGuards(check, CheckInputs{trace, nullptr, world});
    EXPECT_EQ(r.state, CheckState::Pending);
    EXPECT_EQ(std::string(r.detail.AsCStr()), "needs layer weather.temperature in week 1");
    EXPECT_EQ(check.mCalls, 0);
}

TEST(SimRunnerKitChecks, MissingLayerDetailNamesTheFirstMissingWeek)
{
    CheckRequirements req;
    req.layers.Add(LayerId("weather.temperature"));
    req.minWeeks = 5;
    StubCheck check("stub.week4", req);
    ScriptedTrace trace(4, 5, {"weather.temperature"});
    trace.RemoveWeek(LayerId("weather.temperature"), 4);
    const WorldInfo world;
    const CheckResult r = EvaluateWithGuards(check, CheckInputs{trace, nullptr, world});
    EXPECT_EQ(std::string(r.detail.AsCStr()), "needs layer weather.temperature in week 4");
}

TEST(SimRunnerKitChecks, PendingWhenALayerIsMissingOnlyInARequiredWeek)
{
    CheckRequirements req;
    req.layers.Add(kM);
    req.minWeeks = 5;
    req.firstWeek = 3;
    StubCheck check("stub.week", req);
    const WorldInfo world;

    ScriptedTrace outside(4, 5);
    outside.RemoveWeek(kM, 2);   // before firstWeek: not needed
    EXPECT_EQ(EvaluateWithGuards(check, CheckInputs{outside, nullptr, world}).state, CheckState::Pass);

    ScriptedTrace inside(4, 5);
    inside.RemoveWeek(kM, 4);
    const CheckResult r = EvaluateWithGuards(check, CheckInputs{inside, nullptr, world});
    EXPECT_EQ(r.state, CheckState::Pending);
    EXPECT_NE(std::string(r.detail.AsCStr()).find("week 4"), std::string::npos) << r.detail.AsCStr();
}

TEST(SimRunnerKitChecks, PendingWhenTooFewWeeksAndDetailHasTheCounts)
{
    CheckRequirements req;
    req.layers.Add(kM);
    req.minWeeks = 52;
    StubCheck check("stub.weeks", req);
    ScriptedTrace trace(4, 9);
    const WorldInfo world;
    const CheckResult r = EvaluateWithGuards(check, CheckInputs{trace, nullptr, world});
    EXPECT_EQ(r.state, CheckState::Pending);
    EXPECT_EQ(std::string(r.detail.AsCStr()), "needs weeks 1..52, have 9");
    EXPECT_EQ(check.mCalls, 0);
}

TEST(SimRunnerKitChecks, PendingResultCarriesTheCheckIdentity)
{
    CheckRequirements req;
    req.minWeeks = 10;
    StubCheck check("stub.identity", req, CheckState::Pass, CheckKind::Default);
    ScriptedTrace trace(4, 2);
    const WorldInfo world;
    const CheckResult r = EvaluateWithGuards(check, CheckInputs{trace, nullptr, world});
    EXPECT_TRUE(r.id == Dia::Core::StringCRC("stub.identity"));
    EXPECT_EQ(r.test, 1);
    EXPECT_EQ(r.kind, CheckKind::Default);
}

TEST(SimRunnerKitChecks, PendingWhenComparisonNeededButNull)
{
    CheckRequirements req;
    req.minWeeks = 2;
    req.needsComparison = true;
    StubCheck check("stub.cmp", req);
    ScriptedTrace trace(4, 2);
    const WorldInfo world;
    const CheckResult r = EvaluateWithGuards(check, CheckInputs{trace, nullptr, world});
    EXPECT_EQ(r.state, CheckState::Pending);
    EXPECT_EQ(std::string(r.detail.AsCStr()), "needs a comparison run");
    EXPECT_EQ(check.mCalls, 0);
}

TEST(SimRunnerKitChecks, EvaluationProceedsWhenComparisonSupplied)
{
    CheckRequirements req;
    req.layers.Add(kM);
    req.minWeeks = 2;
    req.needsComparison = true;
    StubCheck check("stub.cmp2", req);
    ScriptedTrace a(4, 2), b(4, 2);
    const WorldInfo world;
    const CheckResult r = EvaluateWithGuards(check, CheckInputs{a, &b, world});
    EXPECT_EQ(r.state, CheckState::Pass);
    EXPECT_EQ(check.mCalls, 1);
}

TEST(SimRunnerKitChecks, InvalidWorldFromTheCheckPassesThroughAndIsNotAFail)
{
    StubCheck check("stub.empty_band", CheckRequirements{}, CheckState::InvalidWorld);
    ScriptedTrace trace(4, 2);
    const WorldInfo world;
    const CheckResult r = EvaluateWithGuards(check, CheckInputs{trace, nullptr, world});
    EXPECT_EQ(r.state, CheckState::InvalidWorld);
    EXPECT_NE(r.state, CheckState::Fail);
    EXPECT_EQ(check.mCalls, 1);
}

TEST(SimRunnerKitChecks, NoRequirementsAlwaysEvaluates)
{
    StubCheck check("stub.none", CheckRequirements{});
    ScriptedTrace trace(4, 1);
    trace.RemoveLayer(kM);
    const WorldInfo world;
    EXPECT_EQ(EvaluateWithGuards(check, CheckInputs{trace, nullptr, world}).state, CheckState::Pass);
}

TEST(SimRunnerKitChecks, EmptyLayerListNeedsNoLayersEvenWhenMinWeeksSet)
{
    CheckRequirements req;
    req.minWeeks = 3;
    StubCheck check("stub.nolayers", req);
    ScriptedTrace trace(4, 3);
    trace.RemoveLayer(kM);
    trace.RemoveLayer(kT);
    const WorldInfo world;
    EXPECT_EQ(EvaluateWithGuards(check, CheckInputs{trace, nullptr, world}).state, CheckState::Pass);
}

TEST(SimRunnerKitChecks, DuplicateLayerIdInRequirementsIsHarmless)
{
    CheckRequirements req;
    req.layers.Add(kM);
    req.layers.Add(kM);
    req.minWeeks = 2;
    StubCheck check("stub.dup", req);
    const WorldInfo world;

    ScriptedTrace good(4, 2);
    EXPECT_EQ(EvaluateWithGuards(check, CheckInputs{good, nullptr, world}).state, CheckState::Pass);

    ScriptedTrace bad(4, 2);
    bad.RemoveLayer(kM);
    EXPECT_EQ(EvaluateWithGuards(check, CheckInputs{bad, nullptr, world}).state, CheckState::Pending);
}

TEST(SimRunnerKitChecks, RequiredLayerUnknownToTheTraceIsPending)
{
    CheckRequirements req;
    req.layers.Add(LayerId("test.unknown"));
    req.minWeeks = 1;
    StubCheck check("stub.unknown", req);
    ScriptedTrace trace(4, 1);
    const WorldInfo world;
    const CheckResult r = EvaluateWithGuards(check, CheckInputs{trace, nullptr, world});
    EXPECT_EQ(r.state, CheckState::Pending);
    EXPECT_EQ(check.mCalls, 0);
}

// ---- Determinism ----

TEST(SimRunnerKitChecks, EvaluatingTwiceGivesBitIdenticalMeasured)
{
    CheckRequirements req;
    req.layers.Add(kM);
    req.minWeeks = 2;
    StubCheck check("stub.det", req);
    ScriptedTrace trace(4, 2);
    trace.DefineCells("a", {0, 1}).Set(kM, "a", 1, 0.37f).Set(kM, "a", 2, 0.91f);
    const WorldInfo world;
    const CheckInputs inputs{trace, nullptr, world};
    const CheckResult first = EvaluateWithGuards(check, inputs);
    const CheckResult second = EvaluateWithGuards(check, inputs);
    EXPECT_EQ(Bits(first.measured), Bits(second.measured));
    EXPECT_NE(first.measured, 0.0);
}
