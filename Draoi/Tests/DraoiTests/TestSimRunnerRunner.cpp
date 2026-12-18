// SimRunner runner core: SimRunner::Run over the scripted adapter and stub world source (AC 2-10, 14-17).
#include <gtest/gtest.h>

#include <DraoiHexWorldSimRunner/PerformanceBlock.h>
#include <DraoiHexWorldSimRunner/SimRunner.h>
#include <DraoiHexWorldSimRunner/Testing/ScriptedAdapter.h>
#include <DraoiHexWorldSimRunner/Testing/ScriptedCheck.h>
#include <DraoiHexWorldSimRunner/Testing/StubWorldSource.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

using namespace Draoi::HexWorld::SimRunner;
using namespace Draoi::HexWorld::SimRunner::Testing;
using Dia::Core::StringCRC;

namespace
{
    namespace fs = std::filesystem;
    const LayerId kLayerA("scripted.a");

    struct Rig
    {
        StubWorldSource   source;
        ScriptedAdapter   adapter;
        CheckRegistry     registry;
        BaselineStore     baseline;
        RunPlan           plan;
        RunOptions        options;
        RunReport         report;
        std::vector<std::unique_ptr<ScriptedCheck>> checks;

        Rig()
        {
            source.AddWorld("w1", 4, 0xABCDull);
            options.source = &source;
            options.adapter = &adapter;
        }

        ScriptedCheck& AddCheck(const char* id, CheckKind kind = CheckKind::Hard, CheckState state = CheckState::Pass)
        {
            checks.push_back(std::make_unique<ScriptedCheck>(id, kind, state));
            checks.back()->Layer(kLayerA).MinWeeks(1);
            registry.Add(*checks.back());
            return *checks.back();
        }

        RunSpec& AddRun(const char* id, const char* world = "w1", uint32_t weeks = 3)
        {
            RunSpec r;
            r.id.SetText(id);
            r.world = StringCRC(world);
            r.weeks = weeks;
            plan.AddRun(r);
            return plan.runs[plan.runs.Size() - 1];
        }

        static void Feed(RunSpec& run, const char* check, const char* comparisonOf = nullptr)
        {
            RunFeed f;
            f.check = StringCRC(check);
            if (comparisonOf != nullptr)
            {
                f.hasComparison = true;
                f.comparisonOf.SetText(comparisonOf);
            }
            run.feeds.Add(f);
        }

        RunOutcome Go() { return SimRunner::Run(plan, registry, baseline, options, report); }

        const ReportCheck* Check(const char* name) const
        {
            for (unsigned int i = 0; i < report.checks.Size(); ++i)
                if (std::strcmp(report.checks[i].name.AsCStr(), name) == 0) return &report.checks[i];
            return nullptr;
        }
    };

    std::string BaselineBytes(const BaselineStore& b)
    {
        Json::Value v;
        b.Serialize(v);
        Json::StreamWriterBuilder w;
        w["precisionType"] = "significant";
        w["precision"] = 17;
        return Json::writeString(w, v);
    }

    // The report as JSON text without the environment, elapsed times and the performance block.
    std::string StableReport(const RunReport& r)
    {
        Json::Value v;
        BuildReportJson(r, v, false);
        v.removeMember("performance");
        for (Json::Value& run : v["runs"]) run.removeMember("elapsedMs");
        Json::StreamWriterBuilder w;
        w["precisionType"] = "significant";
        w["precision"] = 17;
        return Json::writeString(w, v);
    }

    fs::path TempDir(const char* tag)
    {
        fs::path p = fs::temp_directory_path() / (std::string("simrunner_core_") + tag);
        { std::error_code ec; fs::remove_all(p, ec); }
        fs::create_directories(p);
        return p;
    }

    bool FailImmediately(size_t) { return true; }
}

// ---- Plan and runner ----

TEST(SimRunnerRunner, InvalidPlanStopsBeforeAnyRunAndNamesTheProblem)
{
    Rig rig;
    rig.AddCheck("chk.a");
    rig.AddCheck("chk.orphan");
    RunSpec& r = rig.AddRun("r1");
    Rig::Feed(r, "chk.a");
    const RunOutcome out = rig.Go();
    EXPECT_FALSE(out.executed);
    EXPECT_NE(std::string(out.error.AsCStr()).find("chk.orphan"), std::string::npos) << out.error.AsCStr();
    EXPECT_TRUE(rig.adapter.starts.empty());
    EXPECT_EQ(rig.source.LoadCount("w1"), 0);
}

TEST(SimRunnerRunner, MissingSourceOrAdapterIsAnOptionsError)
{
    Rig rig;
    rig.AddCheck("chk.a");
    Rig::Feed(rig.AddRun("r1"), "chk.a");
    rig.options.adapter = nullptr;
    EXPECT_FALSE(rig.Go().executed);
    rig.options.adapter = &rig.adapter;
    rig.options.source = nullptr;
    EXPECT_FALSE(rig.Go().executed);
}

TEST(SimRunnerRunner, ARunProducesAReportWithEverySection)
{
    Rig rig;
    rig.AddCheck("chk.a");
    rig.AddCheck("chk.d", CheckKind::Default);
    RunSpec& r = rig.AddRun("r1");
    Rig::Feed(r, "chk.a");
    Rig::Feed(r, "chk.d");
    EdgeCaseTable edge;
    edge.sim.SetText("scripted");
    EdgeCaseEntry e;
    e.id.SetText("EC-01");
    e.covered = false;
    e.reason.SetText("not exercised");
    AppendTo(edge.cases, e);
    rig.options.edgeCases = &edge;
    rig.options.environment.build.SetText("Debug");
    rig.options.environment.cores = 8;

    const RunOutcome out = rig.Go();
    ASSERT_TRUE(out.executed) << out.error.AsCStr();
    EXPECT_EQ(out.verdict, Verdict::Pass);

    Json::Value v;
    BuildReportJson(rig.report, v, true);
    EXPECT_EQ(v["verdict"].asString(), "pass");
    EXPECT_EQ(v["world"]["id"].asString(), "w1");
    EXPECT_EQ(v["world"]["size"].asUInt(), 4u);
    EXPECT_EQ(v["runs"].size(), 1u);
    EXPECT_EQ(v["runs"][0]["id"].asString(), "r1");
    EXPECT_EQ(v["checks"].size(), 2u);
    EXPECT_TRUE(v.isMember("baseline"));
    EXPECT_EQ(v["edgeCases"]["cases"].size(), 1u);
    EXPECT_TRUE(v.isMember("performance"));
    EXPECT_EQ(v["environment"]["cores"].asUInt(), 8u);
}

TEST(SimRunnerRunner, ChecksAreReportedInRegistryOrder)
{
    Rig rig;
    rig.AddCheck("chk.first");
    rig.AddCheck("chk.second");
    RunSpec& r = rig.AddRun("r1");
    Rig::Feed(r, "chk.second");   // fed in the opposite order
    Rig::Feed(r, "chk.first");
    ASSERT_TRUE(rig.Go().executed);
    ASSERT_EQ(rig.report.checks.Size(), 2u);
    EXPECT_STREQ(rig.report.checks[0].name.AsCStr(), "chk.first");
    EXPECT_STREQ(rig.report.checks[1].name.AsCStr(), "chk.second");
}

TEST(SimRunnerRunner, StartReceivesTheRunsWorldParamsSetupAndExecutorAsStated)
{
    Rig rig;
    rig.AddCheck("chk.a");
    RunSpec& r = rig.AddRun("r1", "w1", 5);
    Rig::Feed(r, "chk.a");
    r.spinUpWeeks = 2;
    r.executor = ExecutorKind::ReverseOrder7;
    SimParam p;
    p.key = StringCRC("offset");
    p.number = 7.0;
    r.params.Add(p);
    SetupCommand c1, c2;
    c1.week = 2;
    c1.name = StringCRC("storm");
    SimParam arg;
    arg.key = StringCRC("strength");
    arg.number = 0.5;
    c1.args.Add(arg);
    c2.week = 4;
    c2.name = StringCRC("clear");
    r.setup.Add(c1);
    r.setup.Add(c2);

    ASSERT_TRUE(rig.Go().executed);
    ASSERT_EQ(rig.adapter.starts.size(), 1u);
    const auto& s = rig.adapter.starts[0];
    EXPECT_EQ(s.world, "w1");
    EXPECT_EQ(s.cells, 4u);
    EXPECT_EQ(s.config.weeks, 5u);
    EXPECT_EQ(s.config.spinUpWeeks, 2u);
    EXPECT_EQ(s.config.executor, ExecutorKind::ReverseOrder7);
    ASSERT_EQ(s.params.Size(), 1u);
    EXPECT_EQ(s.params[0].number, 7.0);
    ASSERT_EQ(s.setup.Size(), 2u);
    EXPECT_EQ(s.setup[0].week, 2u);
    EXPECT_EQ(s.setup[0].name, StringCRC("storm"));
    EXPECT_EQ(s.setup[0].args[0].number, 0.5);
    EXPECT_EQ(s.setup[1].week, 4u);
    EXPECT_EQ(rig.adapter.stepCalls, 5);
}

TEST(SimRunnerRunner, ExclusiveRunsExecuteLastInPlanOrderWhereverTheyAppear)
{
    Rig rig;
    rig.AddCheck("chk.a");
    RunSpec& e1 = rig.AddRun("ex1", "w1", 11);
    e1.exclusive = true;
    Rig::Feed(e1, "chk.a");
    rig.AddRun("n1", "w1", 12);
    RunSpec& e2 = rig.AddRun("ex2", "w1", 13);
    e2.exclusive = true;
    rig.AddRun("n2", "w1", 14);
    ASSERT_TRUE(rig.Go().executed);
    ASSERT_EQ(rig.adapter.startOrder.size(), 4u);
    EXPECT_EQ(rig.adapter.startOrder[0], "w1/12");
    EXPECT_EQ(rig.adapter.startOrder[1], "w1/14");
    EXPECT_EQ(rig.adapter.startOrder[2], "w1/11");
    EXPECT_EQ(rig.adapter.startOrder[3], "w1/13");
    ASSERT_EQ(rig.report.runs.Size(), 4u);
    EXPECT_STREQ(rig.report.runs[3].id.AsCStr(), "ex2");
}

TEST(SimRunnerRunner, WorldThatFailsToLoadMakesItsRunsInvalidWorldAndOthersStillRun)
{
    Rig rig;
    rig.source.AddWorld("w2", 6).FailWorld("bad", "bake missing");
    rig.AddCheck("chk.good");
    rig.AddCheck("chk.bad");
    Rig::Feed(rig.AddRun("good", "w2"), "chk.good");
    Rig::Feed(rig.AddRun("broken", "bad"), "chk.bad");
    const RunOutcome out = rig.Go();
    ASSERT_TRUE(out.executed);
    EXPECT_EQ(out.verdict, Verdict::InvalidWorld);
    EXPECT_EQ(rig.Check("chk.good")->result.state, CheckState::Pass);
    const ReportCheck* bad = rig.Check("chk.bad");
    ASSERT_NE(bad, nullptr);
    EXPECT_EQ(bad->result.state, CheckState::InvalidWorld);
    EXPECT_NE(std::string(bad->result.detail.AsCStr()).find("bake missing"), std::string::npos);
    ASSERT_EQ(rig.adapter.starts.size(), 1u);   // only the good world started
    EXPECT_EQ(rig.adapter.starts[0].world, "w2");
    ASSERT_EQ(rig.report.runs.Size(), 2u);
    EXPECT_NE(std::string(rig.report.runs[1].error.AsCStr()).find("bake missing"), std::string::npos);
}

TEST(SimRunnerRunner, EmptyWorldIsInvalidWorld)
{
    Rig rig;
    rig.source.EmptyWorld("hollow");
    rig.AddCheck("chk.a");
    Rig::Feed(rig.AddRun("r1", "hollow"), "chk.a");
    const RunOutcome out = rig.Go();
    EXPECT_EQ(out.verdict, Verdict::InvalidWorld);
    EXPECT_EQ(rig.Check("chk.a")->result.state, CheckState::InvalidWorld);
    EXPECT_TRUE(rig.adapter.starts.empty());
}

TEST(SimRunnerRunner, UnknownWorldIsInvalidWorldWithTheSourcesReason)
{
    Rig rig;
    rig.AddCheck("chk.a");
    Rig::Feed(rig.AddRun("r1", "nowhere"), "chk.a");
    const RunOutcome out = rig.Go();
    EXPECT_EQ(out.verdict, Verdict::InvalidWorld);
    EXPECT_NE(std::string(rig.Check("chk.a")->result.detail.AsCStr()).find("unknown world"), std::string::npos);
}

TEST(SimRunnerRunner, EachWorldIsLoadedOncePerRunAndReusedAcrossRuns)
{
    Rig rig;
    rig.AddCheck("chk.a");
    rig.AddCheck("chk.b");
    Rig::Feed(rig.AddRun("r1"), "chk.a");
    Rig::Feed(rig.AddRun("r2"), "chk.b");
    rig.AddRun("r3");
    ASSERT_TRUE(rig.Go().executed);
    EXPECT_EQ(rig.source.LoadCount("w1"), 1);
    EXPECT_EQ(rig.adapter.starts.size(), 3u);
}

TEST(SimRunnerRunner, WorldFilterRunsOnlyThatWorldsRuns)
{
    Rig rig;
    rig.source.AddWorld("w2", 2);
    rig.AddCheck("chk.a");
    rig.AddCheck("chk.b");
    Rig::Feed(rig.AddRun("r1", "w1"), "chk.a");
    Rig::Feed(rig.AddRun("r2", "w2"), "chk.b");
    rig.options.hasWorldFilter = true;
    rig.options.worldFilter = StringCRC("w2");
    const RunOutcome out = rig.Go();
    ASSERT_TRUE(out.executed);
    ASSERT_EQ(rig.adapter.starts.size(), 1u);
    EXPECT_EQ(rig.adapter.starts[0].world, "w2");
    EXPECT_EQ(rig.source.LoadCount("w1"), 0);
    ASSERT_EQ(rig.report.checks.Size(), 1u);
    EXPECT_STREQ(rig.report.checks[0].name.AsCStr(), "chk.b");
    EXPECT_EQ(out.verdict, Verdict::Pass);
}

TEST(SimRunnerRunner, TraceLessRunAppendsNothingButStillTimes)
{
    Rig rig;
    rig.AddCheck("chk.a");
    Rig::Feed(rig.AddRun("r1", "w1", 3), "chk.a");
    RunSpec& perf = rig.AddRun("perf", "w1", 6);
    perf.recordTrace = false;
    perf.exclusive = true;
    ASSERT_TRUE(rig.Go().executed);
    EXPECT_EQ(rig.adapter.stepCalls, 9);
    EXPECT_EQ(rig.adapter.committedCalls, 3);   // only the recorded run's weeks
    EXPECT_TRUE(rig.report.hasPerformance);
    EXPECT_GT(rig.report.performance.maxStepMs, 0.0);
}

TEST(SimRunnerRunner, ComparisonCheckGetsTheComparisonRunsTrace)
{
    Rig rig;
    rig.AddCheck("chk.same").NeedsComparison();
    rig.AddRun("base-a");
    Rig::Feed(rig.AddRun("base-b"), "chk.same", "base-a");
    const RunOutcome out = rig.Go();
    ASSERT_TRUE(out.executed) << out.error.AsCStr();
    EXPECT_EQ(rig.Check("chk.same")->result.state, CheckState::Pass);
    EXPECT_EQ(out.verdict, Verdict::Pass);
}

TEST(SimRunnerRunner, ComparisonRunPlannedLaterStillResolves)
{
    Rig rig;
    rig.AddCheck("chk.same").NeedsComparison();
    Rig::Feed(rig.AddRun("base-b"), "chk.same", "base-a");
    rig.AddRun("base-a");
    ASSERT_TRUE(rig.Go().executed);
    EXPECT_EQ(rig.Check("chk.same")->result.state, CheckState::Pass);
}

TEST(SimRunnerRunner, ComparisonCheckWithoutAComparisonRunIsPending)
{
    Rig rig;
    rig.AddCheck("chk.same").NeedsComparison();
    Rig::Feed(rig.AddRun("only"), "chk.same");   // no comparisonOf
    const RunOutcome out = rig.Go();
    EXPECT_EQ(rig.Check("chk.same")->result.state, CheckState::Pending);
    EXPECT_EQ(out.verdict, Verdict::Incomplete);
}

TEST(SimRunnerRunner, ComparisonRunThatFailedToStartLeavesTheCheckPending)
{
    Rig rig;
    rig.source.AddWorld("w2", 4);
    rig.adapter.failStartForWorld = "w2";
    rig.AddCheck("chk.same").NeedsComparison();
    rig.AddRun("base-a", "w2");
    Rig::Feed(rig.AddRun("base-b", "w1"), "chk.same", "base-a");
    const RunOutcome out = rig.Go();
    EXPECT_EQ(rig.Check("chk.same")->result.state, CheckState::Pending);
    EXPECT_EQ(out.verdict, Verdict::Incomplete);
}

// ---- Determinism ----

TEST(SimRunnerRunner, TwoRunsOfTheSamePlanGiveIdenticalMeasuredAndReport)
{
    auto build = [](Rig& rig) {
        rig.AddCheck("chk.a", CheckKind::Default).FixedMeasured(std::numeric_limits<double>::quiet_NaN());
        rig.AddCheck("chk.b");
        RunSpec& r = rig.AddRun("r1", "w1", 4);
        Rig::Feed(r, "chk.a");
        Rig::Feed(r, "chk.b");
    };
    Rig first, second;
    build(first);
    build(second);
    ASSERT_TRUE(first.Go().executed);
    ASSERT_TRUE(second.Go().executed);
    // The same Rig twice in one process too (no static state).
    ASSERT_TRUE(first.Go().executed);
    for (unsigned int i = 0; i < first.report.checks.Size(); ++i)
    {
        EXPECT_EQ(first.report.checks[i].result.measured, second.report.checks[i].result.measured);
        EXPECT_NE(first.report.checks[i].result.measured, 0.0);
    }
    EXPECT_EQ(StableReport(first.report), StableReport(second.report));
}

TEST(SimRunnerRunner, ReportBytesAreIdenticalAcrossRunsApartFromTimingsAndEnvironment)
{
    auto build = [](Rig& rig, const char* build) {
        rig.AddCheck("chk.a");
        Rig::Feed(rig.AddRun("r1"), "chk.a");
        rig.options.environment.build.SetText(build);
    };
    Rig a, b;
    build(a, "Debug machine one");
    build(b, "Release machine two");
    ASSERT_TRUE(a.Go().executed);
    ASSERT_TRUE(b.Go().executed);
    EXPECT_EQ(StableReport(a.report), StableReport(b.report));
}

TEST(SimRunnerRunner, CappedAndReverseOrderRunsComparePassOnADeterministicAdapter)
{
    Rig rig;
    rig.AddCheck("chk.same").NeedsComparison();
    rig.AddRun("capped").executor = ExecutorKind::Capped;
    RunSpec& rev = rig.AddRun("reverse");
    rev.executor = ExecutorKind::ReverseOrder7;
    Rig::Feed(rev, "chk.same", "capped");
    ASSERT_TRUE(rig.Go().executed);
    EXPECT_EQ(rig.Check("chk.same")->result.state, CheckState::Pass);
    EXPECT_EQ(rig.adapter.starts[0].config.executor, ExecutorKind::Capped);
    EXPECT_EQ(rig.adapter.starts[1].config.executor, ExecutorKind::ReverseOrder7);
}

TEST(SimRunnerRunner, AnAdapterThatDivergesByOneValueFailsTheComparison)
{
    Rig rig;
    rig.adapter.divergeOnReverse = true;
    rig.AddCheck("chk.same").NeedsComparison();
    rig.AddRun("capped").executor = ExecutorKind::Capped;
    RunSpec& rev = rig.AddRun("reverse");
    rev.executor = ExecutorKind::ReverseOrder7;
    Rig::Feed(rev, "chk.same", "capped");
    const RunOutcome out = rig.Go();
    EXPECT_EQ(rig.Check("chk.same")->result.state, CheckState::Fail);
    EXPECT_EQ(out.verdict, Verdict::HardFail);
}

// ---- Verdict through the runner ----

TEST(SimRunnerRunner, HardFailVerdictCarriesTheReopenSection)
{
    Rig rig;
    rig.AddCheck("chk.bad", CheckKind::Hard, CheckState::Fail);
    rig.AddCheck("chk.ok");
    RunSpec& r = rig.AddRun("r1");
    Rig::Feed(r, "chk.bad");
    Rig::Feed(r, "chk.ok");
    const RunOutcome out = rig.Go();
    EXPECT_EQ(out.verdict, Verdict::HardFail);
    EXPECT_STREQ(rig.Check("chk.bad")->result.reopenSection.AsCStr(), "sec-1");
    Json::Value v;
    BuildReportJson(rig.report, v, false);
    EXPECT_EQ(v["checks"][0]["reopenSection"].asString(), "sec-1");
}

TEST(SimRunnerRunner, StartFailureMakesFedChecksPendingAndOtherRunsContinue)
{
    Rig rig;
    rig.source.AddWorld("w2", 4);
    rig.adapter.failStartForWorld = "w2";
    rig.AddCheck("chk.a");
    rig.AddCheck("chk.b");
    Rig::Feed(rig.AddRun("fails", "w2"), "chk.a");
    Rig::Feed(rig.AddRun("works", "w1"), "chk.b");
    const RunOutcome out = rig.Go();
    EXPECT_EQ(out.verdict, Verdict::Incomplete);
    EXPECT_EQ(rig.Check("chk.a")->result.state, CheckState::Pending);
    EXPECT_NE(std::string(rig.Check("chk.a")->result.detail.AsCStr()).find("scripted start failure"), std::string::npos);
    EXPECT_EQ(rig.Check("chk.b")->result.state, CheckState::Pass);
    EXPECT_NE(std::string(rig.report.runs[0].error.AsCStr()).find("scripted start failure"), std::string::npos);
}

TEST(SimRunnerRunner, MidRunStepFailureMakesFedChecksPending)
{
    Rig rig;
    rig.adapter.failStepAtWeek = 2;
    rig.AddCheck("chk.a");
    Rig::Feed(rig.AddRun("r1", "w1", 4), "chk.a");
    const RunOutcome out = rig.Go();
    EXPECT_EQ(out.verdict, Verdict::Incomplete);
    EXPECT_EQ(rig.Check("chk.a")->result.state, CheckState::Pending);
    EXPECT_NE(std::string(rig.report.runs[0].error.AsCStr()).find("week 2"), std::string::npos);
    EXPECT_EQ(rig.adapter.stepCalls, 2);   // stopped at the failing week
}

TEST(SimRunnerRunner, ACheckFedByTwoRunsReportsTheWorstResultAndBothRunIds)
{
    Rig rig;
    ScriptedCheck& c = rig.AddCheck("chk.a", CheckKind::Hard, CheckState::Pass);
    (void)c;
    rig.source.AddWorld("w2", 4);
    rig.source.FailWorld("w3", "gone");
    Rig::Feed(rig.AddRun("ok", "w1"), "chk.a");
    Rig::Feed(rig.AddRun("lost", "w3"), "chk.a");
    const RunOutcome out = rig.Go();
    EXPECT_EQ(out.verdict, Verdict::InvalidWorld);
    ASSERT_EQ(rig.report.checks.Size(), 1u);
    const ReportCheck& chk = rig.report.checks[0];
    EXPECT_EQ(chk.result.state, CheckState::InvalidWorld);
    ASSERT_EQ(chk.runs.Size(), 2u);
    EXPECT_STREQ(chk.runs[0].AsCStr(), "ok");
    EXPECT_STREQ(chk.runs[1].AsCStr(), "lost");
}

TEST(SimRunnerRunner, CheckEntriesListTheRunIdsThatFedThemInTheJson)
{
    Rig rig;
    rig.AddCheck("chk.same").NeedsComparison();
    rig.AddRun("base-a");
    Rig::Feed(rig.AddRun("base-b"), "chk.same", "base-a");
    ASSERT_TRUE(rig.Go().executed);
    Json::Value v;
    BuildReportJson(rig.report, v, false);
    ASSERT_EQ(v["checks"][0]["runs"].size(), 1u);
    EXPECT_EQ(v["checks"][0]["runs"][0].asString(), "base-b");
}

// ---- Performance never changes the verdict ----

TEST(SimRunnerRunner, OverBudgetRunIsReportedButDoesNotChangeTheVerdict)
{
    Rig rig;
    rig.AddCheck("chk.a");
    RunSpec& r = rig.AddRun("r1");
    Rig::Feed(r, "chk.a");
    r.budget.wallMsLimit = 1e-9;
    r.budget.stepCpuMsLimit = 1e-9;
    const RunOutcome out = rig.Go();
    EXPECT_EQ(out.verdict, Verdict::Pass);
    ASSERT_TRUE(rig.report.hasPerformance);
    EXPECT_EQ(rig.report.performance.label, IsDebugBuild() ? PerformanceLabel::NotMeasured : PerformanceLabel::Over);
    Json::Value v;
    BuildReportJson(rig.report, v, true);
    EXPECT_TRUE(v.isMember("performance"));
}

// ---- Baseline ----

TEST(SimRunnerRunner, RecordBaselineFalseLeavesTheStoreByteIdentical)
{
    Rig rig;
    rig.AddCheck("chk.d", CheckKind::Default).FixedMeasured(5.0);
    Rig::Feed(rig.AddRun("r1"), "chk.d");
    const std::string before = BaselineBytes(rig.baseline);
    ASSERT_TRUE(rig.Go().executed);
    EXPECT_EQ(BaselineBytes(rig.baseline), before);
    EXPECT_EQ(rig.baseline.EntryCount(), 0u);
}

TEST(SimRunnerRunner, RecordBaselineTrueAddsOnlyAbsentEntries)
{
    Rig rig;
    rig.AddCheck("chk.old", CheckKind::Default).FixedMeasured(7.0);
    rig.AddCheck("chk.new", CheckKind::Default).FixedMeasured(3.0);
    RunSpec& r = rig.AddRun("r1");
    Rig::Feed(r, "chk.old");
    Rig::Feed(r, "chk.new");

    // Seed an existing entry for chk.old, different from what the run measures.
    {
        Json::Value root;
        root["format"] = "draoi.simrunner_baseline";
        root["version"] = 1;
        Json::Value entry;
        entry["value"] = 100.0;
        root["worlds"]["w1"]["checks"]["chk.old"] = entry;
        BaselineError err;
        // The store's own envelope is used when it accepts the shape; otherwise record via a first run.
        if (!rig.baseline.Load(root, err))
        {
            std::vector<CheckResult> none;
            Dia::Core::Containers::DynamicArray<CheckResult> seed;
            seed.Reserve(2);
            CheckResult cr;
            cr.id = StringCRC("chk.old");
            cr.kind = CheckKind::Default;
            cr.state = CheckState::Pass;
            cr.measured = 100.0;
            seed.Add(cr);
            const NameLookup lookup = rig.registry.AsNameLookup();
            ASSERT_TRUE(rig.baseline.Record(StringCRC("w1"), "w1", seed, lookup, false, err)) << err.message.AsCStr();
        }
    }
    double oldBefore = 0.0;
    ASSERT_TRUE(rig.baseline.Lookup(StringCRC("w1"), StringCRC("chk.old"), oldBefore));
    EXPECT_EQ(oldBefore, 100.0);

    rig.options.recordBaseline = true;
    const RunOutcome out = rig.Go();
    ASSERT_TRUE(out.executed);
    EXPECT_EQ(out.baselineError.Length(), 0u) << out.baselineError.AsCStr();

    double oldAfter = 0.0, newValue = 0.0;
    ASSERT_TRUE(rig.baseline.Lookup(StringCRC("w1"), StringCRC("chk.old"), oldAfter));
    EXPECT_EQ(oldAfter, 100.0);                                  // untouched
    ASSERT_TRUE(rig.baseline.Lookup(StringCRC("w1"), StringCRC("chk.new"), newValue));
    EXPECT_EQ(newValue, 3.0);                                    // recorded

    // chk.old was judged against its entry (miss); chk.new had none (unrecorded).
    ASSERT_EQ(rig.report.baseline.recorded.Size(), 1u);
    EXPECT_STREQ(rig.report.baseline.recorded[0].AsCStr(), "chk.old");
    ASSERT_EQ(rig.report.baseline.missed.Size(), 1u);
    EXPECT_STREQ(rig.report.baseline.missed[0].AsCStr(), "chk.old");
    ASSERT_EQ(rig.report.baseline.unrecorded.Size(), 1u);
    EXPECT_STREQ(rig.report.baseline.unrecorded[0].AsCStr(), "chk.new");
    EXPECT_EQ(out.verdict, Verdict::MagnitudeMisses);
}

TEST(SimRunnerRunner, DefaultCheckWithNoBaselineEntryIsUnrecordedAndStillPasses)
{
    Rig rig;
    rig.AddCheck("chk.d", CheckKind::Default).FixedMeasured(5.0);
    Rig::Feed(rig.AddRun("r1"), "chk.d");
    const RunOutcome out = rig.Go();
    EXPECT_EQ(out.verdict, Verdict::Pass);
    EXPECT_EQ(rig.Check("chk.d")->result.state, CheckState::Pass);
    ASSERT_EQ(rig.report.baseline.unrecorded.Size(), 1u);
    EXPECT_STREQ(rig.report.baseline.unrecorded[0].AsCStr(), "chk.d");
    EXPECT_EQ(rig.report.baseline.recorded.Size(), 0u);
}

TEST(SimRunnerRunner, DefaultCheckWithNoEntryAndAMissOnItsOwnThresholdIsAMiss)
{
    Rig rig;
    rig.AddCheck("chk.d", CheckKind::Default, CheckState::MagnitudeMiss).FixedMeasured(5.0);
    Rig::Feed(rig.AddRun("r1"), "chk.d");
    EXPECT_EQ(rig.Go().verdict, Verdict::MagnitudeMisses);
}

TEST(SimRunnerRunner, PendingDefaultCheckIsNeverTurnedIntoAMissByTheBaseline)
{
    Rig rig;
    rig.AddCheck("chk.d", CheckKind::Default).MinWeeks(99);   // needs more weeks than the run has
    Rig::Feed(rig.AddRun("r1", "w1", 3), "chk.d");
    const RunOutcome out = rig.Go();
    EXPECT_EQ(rig.Check("chk.d")->result.state, CheckState::Pending);
    EXPECT_EQ(out.verdict, Verdict::Incomplete);
    EXPECT_EQ(rig.report.baseline.unrecorded.Size(), 0u);
}

// ---- Output ----

TEST(SimRunnerRunner, ReportIsWrittenToTheCallerSuppliedDirectory)
{
    const fs::path dir = TempDir("write");
    Rig rig;
    rig.AddCheck("chk.a");
    Rig::Feed(rig.AddRun("r1"), "chk.a");
    const std::string dirStr = dir.string();
    rig.options.outputDir = dirStr.c_str();
    const RunOutcome out = rig.Go();
    EXPECT_TRUE(out.reportWritten);
    EXPECT_EQ(out.writeError.Length(), 0u);
    const fs::path file = dir / "report.json";
    ASSERT_TRUE(fs::exists(file));
    std::stringstream ss;
    {
        std::ifstream in(file, std::ios::binary);
        ss << in.rdbuf();
    }
    Json::Value parsed;
    Json::Reader reader;
    ASSERT_TRUE(reader.parse(ss.str(), parsed));
    EXPECT_EQ(parsed["format"].asString(), "draoi.simrunner_report");
    EXPECT_EQ(parsed["verdict"].asString(), "pass");
    EXPECT_EQ(std::string(out.reportPath.AsCStr()).find("report.json") != std::string::npos, true);
    { std::error_code ec; fs::remove_all(dir, ec); }
}

TEST(SimRunnerRunner, NullOutputDirWritesNothingButStillReturnsTheReport)
{
    Rig rig;
    rig.AddCheck("chk.a");
    Rig::Feed(rig.AddRun("r1"), "chk.a");
    rig.options.outputDir = nullptr;
    const RunOutcome out = rig.Go();
    EXPECT_FALSE(out.reportWritten);
    EXPECT_EQ(out.reportPath.Length(), 0u);
    EXPECT_EQ(rig.report.checks.Size(), 1u);
}

TEST(SimRunnerRunner, InjectedWriteFailureLeavesNoPartialFileAndStillReturnsTheVerdict)
{
    const fs::path dir = TempDir("fail");
    Rig rig;
    rig.AddCheck("chk.a");
    Rig::Feed(rig.AddRun("r1"), "chk.a");
    const std::string dirStr = dir.string();
    rig.options.outputDir = dirStr.c_str();
    AtomicWriteHooks hooks;
    hooks.failAfterBytes = &FailImmediately;
    rig.options.writeHooks = &hooks;
    const RunOutcome out = rig.Go();
    EXPECT_EQ(out.verdict, Verdict::Pass);
    EXPECT_FALSE(out.reportWritten);
    EXPECT_GT(out.writeError.Length(), 0u);
    EXPECT_TRUE(fs::is_empty(dir));
    { std::error_code ec; fs::remove_all(dir, ec); }
}

TEST(SimRunnerRunner, OutputToAMissingDirectoryReportsAWriteErrorNotACrash)
{
    Rig rig;
    rig.AddCheck("chk.a");
    Rig::Feed(rig.AddRun("r1"), "chk.a");
    rig.options.outputDir = "Z:/definitely/not/a/dir";
    const RunOutcome out = rig.Go();
    EXPECT_EQ(out.verdict, Verdict::Pass);
    EXPECT_FALSE(out.reportWritten);
    EXPECT_GT(out.writeError.Length(), 0u);
}

TEST(SimRunnerRunner, CancelledIsNeverReturned)
{
    Rig rig;
    rig.AddCheck("chk.a");
    Rig::Feed(rig.AddRun("r1"), "chk.a");
    EXPECT_NE(rig.Go().verdict, Verdict::Cancelled);
}
