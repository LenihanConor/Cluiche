// SimRunner weather adapter (Feature 4): the SLOW_ hook. The decision is a plain function, so every verdict is proven without
// a real test failure; ExpectSlowVerdict itself is proven with gtest-spi.
#include <gtest/gtest.h>
#include <gtest/gtest-spi.h>

#include <DraoiHexWorldSimRunner/Testing/ScriptedAdapter.h>
#include <DraoiHexWorldSimRunner/Testing/ScriptedCheck.h>
#include <DraoiHexWorldSimRunner/Testing/SlowVerdictHelper.h>
#include <DraoiHexWorldSimRunner/Testing/StubWorldSource.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>

using namespace Draoi::HexWorld::SimRunner;
using namespace Draoi::HexWorld::SimRunner::Testing;
using Dia::Core::StringCRC;

namespace
{
    namespace fs = std::filesystem;

    void AddCheck(SlowVerdictOutcome& o, const char* name, CheckState state, const char* detail = "", const char* reopen = "",
                  double measured = 0.0, double threshold = 0.0, uint8_t test = 1)
    {
        ReportCheck c;
        c.name.SetText(name);
        c.result.id = StringCRC(name);
        c.result.state = state;
        c.result.test = test;
        c.result.measured = measured;
        c.result.threshold = threshold;
        c.result.detail.SetText(detail);
        c.result.reopenSection.SetText(reopen);
        AppendTo(o.report.checks, c);
    }

    void Begin(SlowVerdictOutcome& o, Verdict v)
    {
        o.run.executed = true;
        o.run.verdict = v;
        o.report.verdict = v;
        o.report.world.id.SetText("curated.small");
    }

    bool Has(const std::vector<std::string>& list, const char* needle)
    {
        for (const std::string& s : list)
            if (s.find(needle) != std::string::npos) return true;
        return false;
    }

    fs::path TempDir(const char* tag)
    {
        fs::path p = fs::temp_directory_path() / (std::string("simrunner_slow_") + tag);
        std::error_code ec;
        fs::remove_all(p, ec);
        return p;
    }

    std::string Slurp(const fs::path& p)
    {
        std::ifstream in(p, std::ios::binary);
        std::stringstream ss;
        ss << in.rdbuf();
        return ss.str();
    }

    struct Rig
    {
        StubWorldSource   source;
        ScriptedAdapter   adapter;
        CheckRegistry     registry;
        BaselineStore     baseline;
        RunPlan           plan;
        SlowRunOptions    options;
        std::vector<std::unique_ptr<ScriptedCheck>> checks;

        Rig()
        {
            source.AddWorld("w1", 4);
            options.source = &source;
            options.adapter = &adapter;
        }
        void AddCheck(const char* id, CheckKind kind = CheckKind::Hard, CheckState state = CheckState::Pass)
        {
            checks.push_back(std::make_unique<ScriptedCheck>(id, kind, state));
            checks.back()->Layer(LayerId("scripted.a")).MinWeeks(1);
            registry.Add(*checks.back());
        }
        void AddRun(const char* id, const char* world, const char* check)
        {
            RunSpec r;
            r.id.SetText(id);
            r.world = StringCRC(world);
            r.weeks = 2;
            RunFeed f;
            f.check = StringCRC(check);
            r.feeds.Add(f);
            plan.AddRun(r);
        }
    };
}

// ---- Decision (AC 11) ----------------------------------------------------------------------------------------------

TEST(SimRunnerSlowVerdict, HardFailNamesEachFailedCheckAndItsReopenSection)
{
    SlowVerdictOutcome o;
    Begin(o, Verdict::HardFail);
    AddCheck(o, "chk.rain", CheckState::Fail, "no rain", "sec-3", 0.0, 0.0, 4);
    AddCheck(o, "chk.snow", CheckState::Pass);
    AddCheck(o, "chk.wind", CheckState::Fail, "wind flat", "sec-7");
    const SlowVerdictDecision d = DecideSlowVerdict(o);
    EXPECT_FALSE(d.Passed());
    ASSERT_EQ(d.failures.size(), 2u);
    EXPECT_TRUE(Has(d.failures, "chk.rain")) << d.failures[0];
    EXPECT_TRUE(Has(d.failures, "sec-3"));
    EXPECT_TRUE(Has(d.failures, "no rain"));
    EXPECT_TRUE(Has(d.failures, "test 4"));
    EXPECT_TRUE(Has(d.failures, "chk.wind"));
    EXPECT_TRUE(Has(d.failures, "sec-7"));
    EXPECT_FALSE(Has(d.failures, "chk.snow"));
}

TEST(SimRunnerSlowVerdict, HardFailWithNoFailingCheckStillFails)
{
    SlowVerdictOutcome o;
    Begin(o, Verdict::HardFail);
    AddCheck(o, "chk.a", CheckState::Pass);
    const SlowVerdictDecision d = DecideSlowVerdict(o);
    ASSERT_EQ(d.failures.size(), 1u);
    EXPECT_TRUE(Has(d.failures, "no check reports a failure"));
}

TEST(SimRunnerSlowVerdict, InvalidWorldNamesTheWorldAndTheReason)
{
    SlowVerdictOutcome o;
    Begin(o, Verdict::InvalidWorld);
    ReportRun run;
    run.id.SetText("r1");
    run.error.SetText("unknown world 'curated.small'");
    AppendTo(o.report.runs, run);
    const SlowVerdictDecision d = DecideSlowVerdict(o);
    ASSERT_EQ(d.failures.size(), 1u);
    EXPECT_TRUE(Has(d.failures, "curated.small"));
    EXPECT_TRUE(Has(d.failures, "unknown world"));
    EXPECT_TRUE(Has(d.failures, "bake or content problem"));
}

TEST(SimRunnerSlowVerdict, InvalidWorldFallsBackToTheCheckDetailThenToNoReason)
{
    SlowVerdictOutcome fromCheck;
    Begin(fromCheck, Verdict::InvalidWorld);
    AddCheck(fromCheck, "chk.a", CheckState::InvalidWorld, "terrain has no ocean");
    EXPECT_TRUE(Has(DecideSlowVerdict(fromCheck).failures, "terrain has no ocean"));

    SlowVerdictOutcome bare;
    Begin(bare, Verdict::InvalidWorld);
    EXPECT_TRUE(Has(DecideSlowVerdict(bare).failures, "no reason reported"));
}

TEST(SimRunnerSlowVerdict, IncompleteNamesEachPendingCheckAndWhatItLacked)
{
    SlowVerdictOutcome o;
    Begin(o, Verdict::Incomplete);
    AddCheck(o, "chk.a", CheckState::Pending, "needs 52 weeks, run has 10");
    AddCheck(o, "chk.b", CheckState::Pass);
    AddCheck(o, "chk.c", CheckState::Pending, "layer weather.snow_pack missing");
    const SlowVerdictDecision d = DecideSlowVerdict(o);
    ASSERT_EQ(d.failures.size(), 2u);
    EXPECT_TRUE(Has(d.failures, "needs 52 weeks"));
    EXPECT_TRUE(Has(d.failures, "weather.snow_pack"));
    EXPECT_FALSE(Has(d.failures, "chk.b"));
}

TEST(SimRunnerSlowVerdict, IncompleteWithNothingEvaluatedStillFails)
{
    SlowVerdictOutcome o;
    Begin(o, Verdict::Incomplete);
    const SlowVerdictDecision d = DecideSlowVerdict(o);
    ASSERT_EQ(d.failures.size(), 1u);
    EXPECT_TRUE(Has(d.failures, "no check was evaluated"));
}

TEST(SimRunnerSlowVerdict, MagnitudeMissesWarnWithMeasuredAndBaselineAndPass)
{
    SlowVerdictOutcome o;
    Begin(o, Verdict::MagnitudeMisses);
    AddCheck(o, "chk.mean_precip", CheckState::MagnitudeMiss, "drifted", "", 0.42, 0.5);
    AddCheck(o, "chk.other", CheckState::Pass);
    const SlowVerdictDecision d = DecideSlowVerdict(o);
    EXPECT_TRUE(d.Passed());
    ASSERT_EQ(d.warnings.size(), 1u);
    EXPECT_TRUE(Has(d.warnings, "chk.mean_precip"));
    EXPECT_TRUE(Has(d.warnings, "0.42"));
    EXPECT_TRUE(Has(d.warnings, "0.5"));
}

TEST(SimRunnerSlowVerdict, PassHasNoFailuresAndNoWarnings)
{
    SlowVerdictOutcome o;
    Begin(o, Verdict::Pass);
    AddCheck(o, "chk.a", CheckState::Pass);
    const SlowVerdictDecision d = DecideSlowVerdict(o);
    EXPECT_TRUE(d.Passed());
    EXPECT_TRUE(d.warnings.empty());
}

TEST(SimRunnerSlowVerdict, CancelledFailsAsABug)
{
    SlowVerdictOutcome o;
    Begin(o, Verdict::Cancelled);
    const SlowVerdictDecision d = DecideSlowVerdict(o);
    ASSERT_EQ(d.failures.size(), 1u);
    EXPECT_TRUE(Has(d.failures, "bug"));
}

TEST(SimRunnerSlowVerdict, RejectedPlanWriteBaselineAndArchiveProblemsAllFail)
{
    SlowVerdictOutcome rejected;
    rejected.run.executed = false;
    rejected.run.error.SetText("run r1 feeds unknown check");
    EXPECT_TRUE(Has(DecideSlowVerdict(rejected).failures, "unknown check"));

    SlowVerdictOutcome write;
    Begin(write, Verdict::Pass);
    write.run.writeError.SetText("disk full");
    write.run.baselineError.SetText("no name");
    write.archiveError = "archive denied";
    const SlowVerdictDecision d = DecideSlowVerdict(write);
    EXPECT_EQ(d.failures.size(), 3u);
    EXPECT_TRUE(Has(d.failures, "disk full"));
    EXPECT_TRUE(Has(d.failures, "no name"));
    EXPECT_TRUE(Has(d.failures, "archive denied"));
}

TEST(SimRunnerSlowVerdict, FailuresAndWarningsAreBothReportedTogether)
{
    SlowVerdictOutcome o;
    Begin(o, Verdict::HardFail);
    AddCheck(o, "chk.hard", CheckState::Fail, "bad", "sec-1");
    AddCheck(o, "chk.soft", CheckState::MagnitudeMiss, "drift", "", 1.0, 2.0);
    const SlowVerdictDecision d = DecideSlowVerdict(o);
    EXPECT_EQ(d.failures.size(), 1u);
    EXPECT_EQ(d.warnings.size(), 1u);
}

// ---- The gtest glue ------------------------------------------------------------------------------------------------

TEST(SimRunnerSlowVerdict, ExpectSlowVerdictFailsOnHardFailInvalidWorldAndIncomplete)
{
    SlowVerdictOutcome hard;
    Begin(hard, Verdict::HardFail);
    AddCheck(hard, "chk.rain", CheckState::Fail, "no rain", "sec-3");
    EXPECT_NONFATAL_FAILURE(ExpectSlowVerdict(hard), "sec-3");

    SlowVerdictOutcome invalid;
    Begin(invalid, Verdict::InvalidWorld);
    EXPECT_NONFATAL_FAILURE(ExpectSlowVerdict(invalid), "curated.small");

    SlowVerdictOutcome incomplete;
    Begin(incomplete, Verdict::Incomplete);
    AddCheck(incomplete, "chk.a", CheckState::Pending, "lacked data");
    EXPECT_NONFATAL_FAILURE(ExpectSlowVerdict(incomplete), "lacked data");

    SlowVerdictOutcome cancelled;
    Begin(cancelled, Verdict::Cancelled);
    EXPECT_NONFATAL_FAILURE(ExpectSlowVerdict(cancelled), "Cancelled");
}

TEST(SimRunnerSlowVerdict, ExpectSlowVerdictPassesOnPassAndOnMagnitudeMisses)
{
    SlowVerdictOutcome pass;
    Begin(pass, Verdict::Pass);
    ExpectSlowVerdict(pass);

    SlowVerdictOutcome miss;
    Begin(miss, Verdict::MagnitudeMisses);
    AddCheck(miss, "chk.soft", CheckState::MagnitudeMiss, "drift", "", 1.0, 2.0);
    ExpectSlowVerdict(miss);   // prints a warning, adds no failure
}

// ---- The run (AC 12) -----------------------------------------------------------------------------------------------

TEST(SimRunnerSlowVerdict, RunWritesTheReportToTheCallersPathAndNeverRecordsTheBaseline)
{
    const fs::path out = TempDir("out");
    Rig rig;
    rig.AddCheck("chk.hard");
    rig.AddCheck("chk.soft", CheckKind::Default, CheckState::Pass);
    rig.AddRun("r1", "w1", "chk.hard");
    rig.plan.runs[0u].feeds.Add([] { RunFeed f; f.check = StringCRC("chk.soft"); return f; }());
    const std::string outStr = out.string();
    rig.options.outputDir = outStr.c_str();
    SlowVerdictOutcome result;
    RunPlanForSlowTest(rig.plan, rig.registry, rig.baseline, rig.options, result);
    ASSERT_TRUE(result.run.executed) << result.run.error.AsCStr();
    EXPECT_TRUE(result.run.reportWritten);
    EXPECT_TRUE(fs::exists(out / "report.json"));
    EXPECT_EQ(rig.baseline.EntryCount(), 0u);   // recordBaseline is never set by the helper
    EXPECT_TRUE(result.report.baseline.recorded.Size() == 0u);
    EXPECT_NE(Slurp(out / "report.json").find("chk.hard"), std::string::npos);
    EXPECT_TRUE(result.archivePath.empty());
    EXPECT_FALSE(fs::exists(out / "report.json.tmp"));
    std::error_code ec;
    fs::remove_all(out, ec);
}

TEST(SimRunnerSlowVerdict, RecordBaselineIsForwardedOnlyWhenTheCallerAsksForIt)
{
    const fs::path out = TempDir("rec");
    Rig rig;
    rig.AddCheck("chk.soft", CheckKind::Default, CheckState::Pass);
    rig.AddRun("r1", "w1", "chk.soft");
    const std::string outStr = out.string();
    rig.options.outputDir = outStr.c_str();
    rig.options.recordBaseline = true;
    SlowVerdictOutcome result;
    RunPlanForSlowTest(rig.plan, rig.registry, rig.baseline, rig.options, result);
    ASSERT_TRUE(result.run.executed) << result.run.error.AsCStr();
    EXPECT_EQ(rig.baseline.EntryCount(), 1u);
    std::error_code ec;
    fs::remove_all(out, ec);
}

TEST(SimRunnerSlowVerdict, ArchiveCopyIsTheSameBytesAsTheReport)
{
    const fs::path out = TempDir("a_out");
    const fs::path archive = TempDir("a_arch") / "nested" / "deeper";
    Rig rig;
    rig.AddCheck("chk.hard");
    rig.AddRun("r1", "w1", "chk.hard");
    const std::string outStr = out.string(), archStr = archive.string();
    rig.options.outputDir = outStr.c_str();
    rig.options.archiveDir = archStr.c_str();
    SlowVerdictOutcome result;
    RunPlanForSlowTest(rig.plan, rig.registry, rig.baseline, rig.options, result);
    ASSERT_TRUE(result.run.executed) << result.run.error.AsCStr();
    ASSERT_TRUE(result.archiveError.empty()) << result.archiveError;
    ASSERT_FALSE(result.archivePath.empty());
    EXPECT_EQ(Slurp(out / "report.json"), Slurp(archive / "report.json"));
    EXPECT_FALSE(Slurp(archive / "report.json").empty());
    std::error_code ec;
    fs::remove_all(out, ec);
    fs::remove_all(archive.parent_path().parent_path(), ec);
}

TEST(SimRunnerSlowVerdict, UnknownWorldReportsInvalidWorldAndStillWritesTheReport)
{
    const fs::path out = TempDir("iw");
    Rig rig;
    rig.AddCheck("chk.hard");
    rig.AddRun("r1", "ghost", "chk.hard");
    const std::string outStr = out.string();
    rig.options.outputDir = outStr.c_str();
    SlowVerdictOutcome result;
    RunPlanForSlowTest(rig.plan, rig.registry, rig.baseline, rig.options, result);
    ASSERT_TRUE(result.run.executed);
    EXPECT_EQ(result.run.verdict, Verdict::InvalidWorld);
    EXPECT_TRUE(fs::exists(out / "report.json"));
    const SlowVerdictDecision d = DecideSlowVerdict(result);
    ASSERT_FALSE(d.Passed());
    EXPECT_TRUE(Has(d.failures, "unknown world"));
    std::error_code ec;
    fs::remove_all(out, ec);
}

TEST(SimRunnerSlowVerdict, MissingOutputDirIsReportedNotCrashed)
{
    Rig rig;
    rig.AddCheck("chk.hard");
    rig.AddRun("r1", "w1", "chk.hard");
    SlowVerdictOutcome result;
    RunPlanForSlowTest(rig.plan, rig.registry, rig.baseline, rig.options, result);
    EXPECT_FALSE(result.run.executed);
    EXPECT_TRUE(Has(DecideSlowVerdict(result).failures, "outputDir"));
}

TEST(SimRunnerSlowVerdict, InvalidPlanIsReportedAsFailureNotCrashed)
{
    const fs::path out = TempDir("badplan");
    Rig rig;
    rig.AddCheck("chk.orphan");   // no run feeds it
    const std::string outStr = out.string();
    rig.options.outputDir = outStr.c_str();
    SlowVerdictOutcome result;
    RunPlanForSlowTest(rig.plan, rig.registry, rig.baseline, rig.options, result);
    EXPECT_FALSE(result.run.executed);
    EXPECT_TRUE(Has(DecideSlowVerdict(result).failures, "chk.orphan"));
    EXPECT_FALSE(fs::exists(out / "report.json"));
    std::error_code ec;
    fs::remove_all(out, ec);
}
