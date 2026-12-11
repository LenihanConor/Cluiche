// SimRunner runner core: trace export option and ITraceSink seam (AC 19).
#include <gtest/gtest.h>

#include <DraoiHexWorldSimRunner/SimRunner.h>
#include <DraoiHexWorldSimRunner/Testing/ScriptedAdapter.h>
#include <DraoiHexWorldSimRunner/Testing/ScriptedCheck.h>
#include <DraoiHexWorldSimRunner/Testing/StubWorldSource.h>

#include <memory>
#include <string>
#include <vector>

using namespace Draoi::HexWorld::SimRunner;
using namespace Draoi::HexWorld::SimRunner::Testing;
using Dia::Core::StringCRC;

namespace
{
    const LayerId kLayerA("scripted.a");

    class RecordingSink final : public ITraceSink
    {
    public:
        struct Call { std::string runId; std::string dir; uint32_t weeks; float firstValue; };
        void Export(const char* runId, const IWorldSimTrace& trace, const char* dir) override
        {
            calls.push_back({runId, dir ? dir : "", trace.WeekCount(), trace.Cell(kLayerA, 1, 0)});
        }
        std::vector<Call> calls;
    };

    struct Rig
    {
        StubWorldSource source;
        ScriptedAdapter adapter;
        CheckRegistry   registry;
        BaselineStore   baseline;
        RunPlan         plan;
        RunOptions      options;
        RunReport       report;
        RecordingSink   sink;
        std::vector<std::unique_ptr<ScriptedCheck>> checks;

        Rig()
        {
            source.AddWorld("w1", 4);
            options.source = &source;
            options.adapter = &adapter;
        }
        void AddCheck(const char* id, CheckState state)
        {
            checks.push_back(std::make_unique<ScriptedCheck>(id, CheckKind::Hard, state));
            checks.back()->Layer(kLayerA).MinWeeks(1);
            registry.Add(*checks.back());
        }
        void AddRun(const char* id, const char* check, bool recordTrace = true)
        {
            RunSpec r;
            r.id.SetText(id);
            r.world = StringCRC("w1");
            r.weeks = 2;
            r.recordTrace = recordTrace;
            if (check != nullptr)
            {
                RunFeed f;
                f.check = StringCRC(check);
                r.feeds.Add(f);
            }
            plan.AddRun(r);
        }
        RunOutcome Go() { return SimRunner::Run(plan, registry, baseline, options, report); }
    };
}

TEST(SimRunnerTraceExport, OffNeverCallsTheSink)
{
    Rig rig;
    rig.AddCheck("chk.fail", CheckState::Fail);
    rig.AddRun("r1", "chk.fail");
    rig.options.traceExportMode = TraceExportMode::Off;
    rig.options.traceSink = &rig.sink;
    ASSERT_TRUE(rig.Go().executed);
    EXPECT_TRUE(rig.sink.calls.empty());
}

TEST(SimRunnerTraceExport, FailingRunsCallsTheSinkOnceForTheFailingRunOnly)
{
    Rig rig;
    rig.AddCheck("chk.fail", CheckState::Fail);
    rig.AddCheck("chk.ok", CheckState::Pass);
    rig.AddRun("bad", "chk.fail");
    rig.AddRun("good", "chk.ok");
    rig.AddRun("noFeeds", nullptr);
    rig.options.traceExportMode = TraceExportMode::FailingRuns;
    rig.options.traceExportDir = "out/exports";
    rig.options.traceSink = &rig.sink;
    ASSERT_TRUE(rig.Go().executed);
    ASSERT_EQ(rig.sink.calls.size(), 1u);
    EXPECT_EQ(rig.sink.calls[0].runId, "bad");
    EXPECT_EQ(rig.sink.calls[0].dir, "out/exports");
    EXPECT_EQ(rig.sink.calls[0].weeks, 2u);          // the full trace is still alive at export time
    EXPECT_FLOAT_EQ(rig.sink.calls[0].firstValue, 100.0f);
}

TEST(SimRunnerTraceExport, AllRunsCallsTheSinkForEveryRecordedRunButNotTraceLessOnes)
{
    Rig rig;
    rig.AddCheck("chk.ok", CheckState::Pass);
    rig.AddRun("a", "chk.ok");
    rig.AddRun("b", nullptr);
    rig.AddRun("perf", nullptr, false);
    rig.options.traceExportMode = TraceExportMode::AllRuns;
    rig.options.traceSink = &rig.sink;
    ASSERT_TRUE(rig.Go().executed);
    ASSERT_EQ(rig.sink.calls.size(), 2u);
    EXPECT_EQ(rig.sink.calls[0].runId, "a");
    EXPECT_EQ(rig.sink.calls[1].runId, "b");
}

TEST(SimRunnerTraceExport, NullSinkWithTheOptionOnFailsOptionValidationBeforeAnyRun)
{
    Rig rig;
    rig.AddCheck("chk.ok", CheckState::Pass);
    rig.AddRun("a", "chk.ok");
    rig.options.traceExportMode = TraceExportMode::FailingRuns;
    rig.options.traceSink = nullptr;
    const RunOutcome out = rig.Go();
    EXPECT_FALSE(out.executed);
    EXPECT_GT(out.error.Length(), 0u);
    EXPECT_TRUE(rig.adapter.starts.empty());
    EXPECT_EQ(rig.source.LoadCount("w1"), 0);
    rig.options.traceExportMode = TraceExportMode::AllRuns;
    EXPECT_FALSE(rig.Go().executed);
}

TEST(SimRunnerTraceExport, ComparisonTraceIsExportedBeforeItIsReleased)
{
    Rig rig;
    rig.checks.push_back(std::make_unique<ScriptedCheck>("chk.same", CheckKind::Hard, CheckState::Pass));
    rig.checks.back()->Layer(kLayerA).MinWeeks(1).NeedsComparison();
    rig.registry.Add(*rig.checks.back());
    rig.AddRun("base-a", nullptr);
    RunSpec b;
    b.id.SetText("base-b");
    b.world = StringCRC("w1");
    b.weeks = 2;
    RunFeed f;
    f.check = StringCRC("chk.same");
    f.hasComparison = true;
    f.comparisonOf.SetText("base-a");
    b.feeds.Add(f);
    rig.plan.AddRun(b);
    rig.options.traceExportMode = TraceExportMode::AllRuns;
    rig.options.traceSink = &rig.sink;
    ASSERT_TRUE(rig.Go().executed);
    ASSERT_EQ(rig.sink.calls.size(), 2u);
    EXPECT_EQ(rig.sink.calls[0].weeks, 2u);
    EXPECT_EQ(rig.sink.calls[1].weeks, 2u);
}

TEST(SimRunnerTraceExport, FailedRunsAreNeverExported)
{
    Rig rig;
    rig.adapter.failStepAtWeek = 1;
    rig.AddCheck("chk.a", CheckState::Pass);
    rig.AddRun("a", "chk.a");
    rig.options.traceExportMode = TraceExportMode::AllRuns;
    rig.options.traceSink = &rig.sink;
    ASSERT_TRUE(rig.Go().executed);
    EXPECT_TRUE(rig.sink.calls.empty());
}
