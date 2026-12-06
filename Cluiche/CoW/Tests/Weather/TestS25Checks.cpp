// Weather testbed checks tests (Feature 2): the requirement guard and the table-driven pass/fail harness.
#include <gtest/gtest.h>

#include <Shared/Weather/WeatherTestbed/CheckTypes.h>
#include <Shared/Weather/WeatherTestbed/Testing/ScriptedTrace.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedWeatherChecks.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>

using namespace CoW::WeatherTestbed;

namespace
{
constexpr WeatherLayer kM = WeatherLayer::Moisture;
constexpr WeatherLayer kT = WeatherLayer::Temperature;

using TraceBuilder = std::function<std::unique_ptr<ScriptedTrace>()>;

// One row per registered check id. comparison builders are set only for two-trace checks.
struct CheckRow
{
    std::string  id;
    TraceBuilder passTrace;
    TraceBuilder failTrace;
    TraceBuilder passComparison;
    TraceBuilder failComparison;
};

// Rows for the shipped checks. Tasks 7-15 add one row per check as the check arrives.
std::vector<CheckRow> Rows()
{
    return {};
}

// Stub checks.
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

// Returns one problem string per violation of the harness contract; empty when every check has a row that behaves.
std::vector<std::string> HarnessProblems(const std::vector<const ICheck*>& checks, const std::vector<CheckRow>& rows)
{
    std::vector<std::string> problems;
    const WorldInfo world;

    for (const ICheck* check : checks)
    {
        const CheckRow* row = nullptr;
        for (const CheckRow& r : rows)
            if (Dia::Core::StringCRC(r.id.c_str()) == check->Id()) { row = &r; break; }
        if (row == nullptr)
        {
            problems.push_back(std::string("no pass+fail trace row for check ") + check->Id().AsChar());
            continue;
        }
        const std::string id = check->Id().AsChar();
        const CheckKind kind = check->Kind();

        auto run = [&](const TraceBuilder& trace, const TraceBuilder& cmp) {
            std::unique_ptr<ScriptedTrace> primary = trace();
            std::unique_ptr<ScriptedTrace> second = cmp ? cmp() : nullptr;
            const CheckInputs inputs{*primary, second.get(), world};
            return EvaluateWithGuards(*check, inputs);
        };

        const CheckResult pass = run(row->passTrace, row->passComparison);
        if (pass.state != CheckState::Pass) problems.push_back(id + ": pass trace did not return Pass");
        if (pass.detail.Length() == 0) problems.push_back(id + ": pass detail empty");

        const CheckResult fail = run(row->failTrace, row->failComparison);
        const CheckState expected = (kind == CheckKind::Hard) ? CheckState::Fail : CheckState::MagnitudeMiss;
        if (fail.state != expected) problems.push_back(id + ": fail trace did not return the failing state for its kind");
        if (fail.detail.Length() == 0) problems.push_back(id + ": fail detail empty");
        if (std::isnan(fail.measured) && kind == CheckKind::Default) problems.push_back(id + ": measured not populated");
        if (kind == CheckKind::Hard && fail.state == CheckState::Fail && fail.reopenSection.Length() == 0 &&
            check->Test() != 7 && check->Test() != 9)
            problems.push_back(id + ": hard fail has no reopenSection");
    }
    return problems;
}

std::unique_ptr<ScriptedTrace> Trace(uint32_t weeks) { return std::make_unique<ScriptedTrace>(4, weeks); }

uint64_t Bits(double d) { uint64_t u; std::memcpy(&u, &d, sizeof u); return u; }
}  // namespace

// ---- Table-driven harness ----

TEST(WeatherTestbedChecks, EveryRegisteredCheckHasAPassAndFailRowThatBehaves)
{
    const std::vector<std::string> problems = HarnessProblems(WeatherTestbedWeatherChecks::AllChecks(), Rows());
    for (const std::string& p : problems) ADD_FAILURE() << p;
    EXPECT_TRUE(problems.empty());
}

TEST(WeatherTestbedChecks, HarnessReportsACheckWithNoRow)
{
    StubCheck rowless("stub.rowless", CheckRequirements{});
    const std::vector<std::string> problems = HarnessProblems({&rowless}, Rows());
    ASSERT_EQ(problems.size(), 1u);
    EXPECT_NE(problems[0].find("stub.rowless"), std::string::npos);
}

TEST(WeatherTestbedChecks, HarnessAcceptsAStubWithBehavingRow)
{
    StubCheck good("stub.good", CheckRequirements{}, CheckState::Pass);
    // A Hard stub always returns Pass, so its fail trace cannot give Fail: the harness must flag that.
    CheckRow row{"stub.good", [] { return Trace(2); }, [] { return Trace(2); }, nullptr, nullptr};
    const std::vector<std::string> problems = HarnessProblems({&good}, {row});
    ASSERT_EQ(problems.size(), 1u);
    EXPECT_NE(problems[0].find("fail trace"), std::string::npos);
}

// ---- Requirement guard ----

TEST(WeatherTestbedChecks, PendingWhenARequiredLayerIsMissing)
{
    CheckRequirements req;
    req.layers = LayerBit(kM) | LayerBit(kT);
    req.minWeeks = 3;
    StubCheck check("stub.layers", req);
    ScriptedTrace trace(4, 3);
    trace.RemoveLayer(kT);
    const WorldInfo world;
    const CheckResult r = EvaluateWithGuards(check, CheckInputs{trace, nullptr, world});
    EXPECT_EQ(r.state, CheckState::Pending);
    EXPECT_NE(std::string(r.detail.AsCStr()).find("Temperature"), std::string::npos) << r.detail.AsCStr();
    EXPECT_EQ(check.mCalls, 0);
}

TEST(WeatherTestbedChecks, PendingWhenALayerIsMissingOnlyInARequiredWeek)
{
    CheckRequirements req;
    req.layers = LayerBit(kM);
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

TEST(WeatherTestbedChecks, PendingWhenTooFewWeeksAndDetailHasTheCounts)
{
    CheckRequirements req;
    req.layers = LayerBit(kM);
    req.minWeeks = 52;
    StubCheck check("stub.weeks", req);
    ScriptedTrace trace(4, 9);
    const WorldInfo world;
    const CheckResult r = EvaluateWithGuards(check, CheckInputs{trace, nullptr, world});
    EXPECT_EQ(r.state, CheckState::Pending);
    EXPECT_EQ(std::string(r.detail.AsCStr()), "needs weeks 1..52, have 9");
    EXPECT_EQ(check.mCalls, 0);
}

TEST(WeatherTestbedChecks, PendingResultCarriesTheCheckIdentity)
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

TEST(WeatherTestbedChecks, PendingWhenComparisonNeededButNull)
{
    CheckRequirements req;
    req.minWeeks = 2;
    req.needsComparison = true;
    StubCheck check("stub.cmp", req);
    ScriptedTrace trace(4, 2);
    const WorldInfo world;
    const CheckResult r = EvaluateWithGuards(check, CheckInputs{trace, nullptr, world});
    EXPECT_EQ(r.state, CheckState::Pending);
    EXPECT_NE(std::string(r.detail.AsCStr()).find("comparison"), std::string::npos);
    EXPECT_EQ(check.mCalls, 0);
}

TEST(WeatherTestbedChecks, EvaluationProceedsWhenComparisonSupplied)
{
    CheckRequirements req;
    req.layers = LayerBit(kM);
    req.minWeeks = 2;
    req.needsComparison = true;
    StubCheck check("stub.cmp2", req);
    ScriptedTrace a(4, 2), b(4, 2);
    const WorldInfo world;
    const CheckResult r = EvaluateWithGuards(check, CheckInputs{a, &b, world});
    EXPECT_EQ(r.state, CheckState::Pass);
    EXPECT_EQ(check.mCalls, 1);
}

TEST(WeatherTestbedChecks, InvalidWorldFromTheCheckPassesThroughAndIsNotAFail)
{
    StubCheck check("stub.empty_band", CheckRequirements{}, CheckState::InvalidWorld);
    ScriptedTrace trace(4, 2);
    const WorldInfo world;
    const CheckResult r = EvaluateWithGuards(check, CheckInputs{trace, nullptr, world});
    EXPECT_EQ(r.state, CheckState::InvalidWorld);
    EXPECT_NE(r.state, CheckState::Fail);
    EXPECT_EQ(check.mCalls, 1);
}

TEST(WeatherTestbedChecks, NoRequirementsAlwaysEvaluates)
{
    StubCheck check("stub.none", CheckRequirements{});
    ScriptedTrace trace(4, 1);
    trace.RemoveLayer(kM);
    const WorldInfo world;
    EXPECT_EQ(EvaluateWithGuards(check, CheckInputs{trace, nullptr, world}).state, CheckState::Pass);
}

// ---- Determinism ----

TEST(WeatherTestbedChecks, EvaluatingTwiceGivesBitIdenticalMeasured)
{
    CheckRequirements req;
    req.layers = LayerBit(kM);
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
