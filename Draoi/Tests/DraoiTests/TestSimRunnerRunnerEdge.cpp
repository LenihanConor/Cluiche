// SimRunner runner core: edge cases found by the gap audit of AC 1-19.
#include <gtest/gtest.h>

#include <DraoiHexWorldSimRunner/SimRunner.h>
#include <DraoiHexWorldSimRunner/Testing/ScriptedAdapter.h>
#include <DraoiHexWorldSimRunner/Testing/ScriptedCheck.h>
#include <DraoiHexWorldSimRunner/Testing/StubWorldSource.h>

#include <filesystem>
#include <fstream>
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
        StubWorldSource source;
        ScriptedAdapter adapter;
        CheckRegistry   registry;
        BaselineStore   baseline;
        RunPlan         plan;
        RunOptions      options;
        RunReport       report;
        std::vector<std::unique_ptr<ScriptedCheck>> checks;

        Rig()
        {
            source.AddWorld("w1", 4);
            options.source = &source;
            options.adapter = &adapter;
        }
        ScriptedCheck& AddCheck(const char* id, CheckKind kind = CheckKind::Hard)
        {
            checks.push_back(std::make_unique<ScriptedCheck>(id, kind, CheckState::Pass));
            checks.back()->Layer(kLayerA).MinWeeks(1);
            registry.Add(*checks.back());
            return *checks.back();
        }
        RunSpec& AddRun(const char* id, const char* check, const char* world = "w1", uint32_t weeks = 2)
        {
            RunSpec r;
            r.id.SetText(id);
            r.world = StringCRC(world);
            r.weeks = weeks;
            if (check != nullptr)
            {
                RunFeed f;
                f.check = StringCRC(check);
                r.feeds.Add(f);
            }
            plan.AddRun(r);
            return plan.runs[plan.runs.Size() - 1];
        }
        RunOutcome Go() { return SimRunner::Run(plan, registry, baseline, options, report); }
    };
}

TEST(SimRunnerRunnerEdge, EmptyPlanAndEmptyRegistryExecutesToAnEmptyPass)
{
    Rig rig;
    const RunOutcome out = rig.Go();
    EXPECT_TRUE(out.executed);
    EXPECT_EQ(out.verdict, Verdict::Pass);
    EXPECT_EQ(rig.report.runs.Size(), 0u);
}

TEST(SimRunnerRunnerEdge, WorldFilterMatchingNoRunIsIncompleteNeverAVacuousPass)
{
    Rig rig;
    rig.AddCheck("chk.a");
    rig.AddRun("r1", "chk.a");
    rig.options.hasWorldFilter = true;
    rig.options.worldFilter = StringCRC("nonexistent");
    const RunOutcome out = rig.Go();
    EXPECT_TRUE(out.executed);
    EXPECT_EQ(out.verdict, Verdict::Incomplete);
    EXPECT_TRUE(rig.adapter.starts.empty());
}

TEST(SimRunnerRunnerEdge, ZeroWeekRunLeavesTraceCheckPending)
{
    Rig rig;
    rig.AddCheck("chk.a");
    rig.AddRun("r1", "chk.a", "w1", 0);
    const RunOutcome out = rig.Go();
    EXPECT_EQ(out.verdict, Verdict::Incomplete);
    EXPECT_EQ(rig.report.checks[0].result.state, CheckState::Pending);
    EXPECT_EQ(rig.adapter.stepCalls, 0);
}

TEST(SimRunnerRunnerEdge, ReusingOneReportObjectDoesNotAccumulateAcrossRuns)
{
    Rig rig;
    rig.AddCheck("chk.a");
    rig.AddRun("r1", "chk.a");
    ASSERT_TRUE(rig.Go().executed);
    ASSERT_TRUE(rig.Go().executed);
    EXPECT_EQ(rig.report.runs.Size(), 1u);
    EXPECT_EQ(rig.report.checks.Size(), 1u);
    EXPECT_EQ(rig.report.baseline.unrecorded.Size(), 0u);
}

TEST(SimRunnerRunnerEdge, ReusedReportDoesNotKeepEdgeCasesFromAPreviousRun)
{
    Rig rig;
    rig.AddCheck("chk.a");
    rig.AddRun("r1", "chk.a");
    EdgeCaseTable edge;
    edge.sim.SetText("scripted");
    EdgeCaseEntry e;
    e.id.SetText("EC-01");
    e.reason.SetText("x");
    AppendTo(edge.cases, e);
    rig.options.edgeCases = &edge;
    ASSERT_TRUE(rig.Go().executed);
    EXPECT_EQ(rig.report.edgeCases.cases.Size(), 1u);
    rig.options.edgeCases = nullptr;
    ASSERT_TRUE(rig.Go().executed);
    EXPECT_EQ(rig.report.edgeCases.cases.Size(), 0u);
}

TEST(SimRunnerRunnerEdge, BaselineIsRecordedPerWorldAndForceIsIgnored)
{
    Rig rig;
    rig.source.AddWorld("w2", 4);
    rig.AddCheck("chk.d", CheckKind::Default).FixedMeasured(5.0);
    rig.AddRun("r1", "chk.d", "w1");
    rig.AddRun("r2", "chk.d", "w2");
    rig.options.recordBaseline = true;
    rig.options.forceBaseline = true;   // reserved: must not replace anything
    ASSERT_TRUE(rig.Go().executed);
    double v = 0.0;
    EXPECT_TRUE(rig.baseline.Lookup(StringCRC("w1"), StringCRC("chk.d"), v));
    EXPECT_TRUE(rig.baseline.Lookup(StringCRC("w2"), StringCRC("chk.d"), v));
    EXPECT_EQ(rig.baseline.EntryCount(), 2u);

}

TEST(SimRunnerRunnerEdge, RecordingTwiceNeverChangesExistingEntryBytes)
{
    Rig rig;
    rig.AddCheck("chk.d", CheckKind::Default).FixedMeasured(5.0);
    rig.AddRun("r1", "chk.d");
    rig.options.recordBaseline = true;
    ASSERT_TRUE(rig.Go().executed);
    Json::Value first;
    rig.baseline.Serialize(first);
    // Change what the check measures; a second recording run must not overwrite.
    rig.checks[0]->FixedMeasured(500.0);
    const RunOutcome out = rig.Go();
    Json::Value second;
    rig.baseline.Serialize(second);
    EXPECT_EQ(first, second);
    EXPECT_EQ(out.verdict, Verdict::MagnitudeMisses);   // 500 against a recorded 5
}

TEST(SimRunnerRunnerEdge, WorldLoadFailureInOneWorldDoesNotStopRecordingAnother)
{
    Rig rig;
    rig.source.FailWorld("bad", "gone");
    rig.AddCheck("chk.d", CheckKind::Default).FixedMeasured(5.0);
    rig.AddRun("ok", "chk.d", "w1");
    rig.AddRun("lost", "chk.d", "bad");
    rig.options.recordBaseline = true;
    const RunOutcome out = rig.Go();
    EXPECT_EQ(out.verdict, Verdict::InvalidWorld);
    double v = 0.0;
    EXPECT_TRUE(rig.baseline.Lookup(StringCRC("w1"), StringCRC("chk.d"), v));
    EXPECT_FALSE(rig.baseline.Lookup(StringCRC("bad"), StringCRC("chk.d"), v));
}

TEST(SimRunnerRunnerEdge, ComparisonAcrossDifferentWorldsUsesEachRunsOwnWorld)
{
    Rig rig;
    rig.source.AddWorld("w2", 4);
    rig.AddCheck("chk.same").NeedsComparison();
    rig.AddRun("a", nullptr, "w2");
    RunFeed f;
    f.check = StringCRC("chk.same");
    f.hasComparison = true;
    f.comparisonOf.SetText("a");
    RunSpec& b = rig.AddRun("b", nullptr, "w1");
    b.feeds.Add(f);
    ASSERT_TRUE(rig.Go().executed);
    EXPECT_EQ(rig.report.checks[0].result.state, CheckState::Pass);
    EXPECT_STREQ(rig.report.world.id.AsCStr(), "w2");   // first selected run's world
}

TEST(SimRunnerRunnerEdge, RewritingTheReportReplacesTheFileAtomically)
{
    std::error_code ec;
    const fs::path dir = fs::temp_directory_path() / "simrunner_core_edge_rewrite";
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    Rig rig;
    rig.AddCheck("chk.a");
    rig.AddRun("r1", "chk.a");
    const std::string d = dir.string();
    rig.options.outputDir = d.c_str();
    ASSERT_TRUE(rig.Go().reportWritten);
    ASSERT_TRUE(rig.Go().reportWritten);
    size_t files = 0;
    for (const auto& e : fs::directory_iterator(dir)) { (void)e; ++files; }
    EXPECT_EQ(files, 1u);   // no stray temp file
    fs::remove_all(dir, ec);
}

TEST(SimRunnerRunnerEdge, CustomReportFileNameAndTrailingSlashAreHonoured)
{
    std::error_code ec;
    const fs::path dir = fs::temp_directory_path() / "simrunner_core_edge_name";
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    Rig rig;
    rig.AddCheck("chk.a");
    rig.AddRun("r1", "chk.a");
    const std::string d = dir.string() + "/";
    rig.options.outputDir = d.c_str();
    rig.options.reportFileName = "custom.json";
    ASSERT_TRUE(rig.Go().reportWritten);
    EXPECT_TRUE(fs::exists(dir / "custom.json"));
    fs::remove_all(dir, ec);
}

TEST(SimRunnerRunnerEdge, ExecutorKindAndWeeksAreRecordedInTheReportRuns)
{
    Rig rig;
    rig.AddCheck("chk.a");
    rig.AddRun("r1", "chk.a", "w1", 5).executor = ExecutorKind::ReverseOrder7;
    ASSERT_TRUE(rig.Go().executed);
    EXPECT_EQ(rig.report.runs[0].weeks, 5u);
    EXPECT_STREQ(rig.report.runs[0].executor.AsCStr(), "reverse-order-7");
}

TEST(SimRunnerRunnerEdge, AdapterWithoutLayersLeavesLayerCheckPendingNotPass)
{
    Rig rig;
    rig.adapter = ScriptedAdapter(std::vector<std::string>{});   // commits no layers
    rig.AddCheck("chk.a");
    rig.AddRun("r1", "chk.a");
    const RunOutcome out = rig.Go();
    EXPECT_EQ(rig.report.checks[0].result.state, CheckState::Pending);
    EXPECT_EQ(out.verdict, Verdict::Incomplete);
}
