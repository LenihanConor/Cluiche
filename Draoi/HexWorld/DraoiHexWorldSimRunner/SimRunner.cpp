#include <DraoiHexWorldSimRunner/SimRunner.h>

#include <DraoiHexWorldSimRunner/CheckGuards.h>
#include <DraoiHexWorldSimRunner/PerformanceBlock.h>
#include <DraoiHexWorldSimRunner/RecordingTrace.h>
#include <DraoiHexWorldSimRunner/VerdictRule.h>

#include <chrono>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace Draoi::HexWorld::SimRunner
{
    namespace
    {
        using Dia::Core::StringCRC;
        using Dia::Core::Containers::String128;
        using Dia::Core::Containers::String256;
        using Dia::Core::Containers::String64;

        using DynamicArrayResults = Dia::Core::Containers::DynamicArray<CheckResult>;

        double NowMs()
        {
            using namespace std::chrono;
            return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
        }

        const char* ExecutorName(ExecutorKind k)
        {
            return k == ExecutorKind::ReverseOrder7 ? "reverse-order-7" : "capped";
        }

        int Rank(CheckState s)
        {
            switch (s)
            {
            case CheckState::Pass:          return 0;
            case CheckState::MagnitudeMiss: return 1;
            case CheckState::Pending:       return 2;
            case CheckState::Fail:          return 3;
            case CheckState::InvalidWorld:  return 4;
            }
            return 0;
        }

        struct WorldSlot
        {
            StringCRC        id;
            bool             failed = false;
            String256        error;
            BakedWorld       world;
        };

        enum class Phase { Pending, Done, Failed, InvalidWorld };

        struct RunSlot
        {
            const RunSpec*                  spec = nullptr;
            bool                            selected = false;
            int                             world = -1;
            Phase                           phase = Phase::Pending;
            String256                       error;
            std::unique_ptr<RecordingTrace> trace;
            double                          elapsedMs = 0.0;
        };

        struct FeedSlot
        {
            int         run = -1;
            int         check = -1;      // registry index
            int         cmpRun = -1;
            bool        evaluated = false;
            CheckResult result;
        };

        CheckResult Synthetic(const ICheck& check, CheckState state, const char* detail)
        {
            CheckResult r;
            r.id = check.Id();
            r.test = check.Test();
            r.kind = check.Kind();
            r.state = state;
            r.measured = std::numeric_limits<double>::quiet_NaN();
            r.detail.SetText(detail);
            return r;
        }

        void Hex64(uint64_t v, String64& out)
        {
            char buf[32];
            std::snprintf(buf, sizeof buf, "%016llx", static_cast<unsigned long long>(v));
            out.SetText(buf);
        }

        void NoteError(String256& dst, const char* prefix, const char* id, const char* reason)
        {
            char buf[320];
            std::snprintf(buf, sizeof buf, "%s%s%s%s", prefix, id, *id ? ": " : "", reason);
            dst.SetText(buf);
        }

        // The state of one run of the runner. Lives on the stack of Run; nothing is kept between calls.
        class Execution
        {
        public:
            Execution(const RunPlan& plan, const CheckRegistry& checks, BaselineStore& baseline, const RunOptions& options, RunReport& report)
                : mPlan(plan), mChecks(checks), mBaseline(baseline), mOptions(options), mReport(report) {}

            RunOutcome Go();

        private:
            void LoadWorlds();
            void ExecuteRun(int index);
            void Pump();
            void EvaluateFeed(FeedSlot& feed);
            bool Finished(const RunSlot& run) const { return !run.selected || run.phase != Phase::Pending; }
            bool StillReferenced(int runIndex) const;
            void ReleaseTraces();
            void FillReport(RunOutcome& outcome);
            void RecordBaseline(RunOutcome& outcome);
            void Write(RunOutcome& outcome);

            const RunPlan&       mPlan;
            const CheckRegistry& mChecks;
            BaselineStore&       mBaseline;
            const RunOptions&    mOptions;
            RunReport&           mReport;

            std::vector<WorldSlot> mWorlds;
            std::vector<RunSlot>   mRuns;
            std::vector<FeedSlot>  mFeeds;
            std::vector<int>       mOrder;

            // Baseline judging lists (check names).
            std::vector<std::string> mRecordedNames, mMissedNames, mUnrecordedNames;

            // Performance aggregate.
            bool                mHasPerf = false;
            std::vector<double> mAllSamples;
            double              mWallMs = 0.0;
            PerformanceLabel    mPerfLabel = PerformanceLabel::NotMeasured;
        };

        void Execution::LoadWorlds()
        {
            for (RunSlot& run : mRuns)
            {
                if (!run.selected)
                {
                    continue;
                }
                int found = -1;
                for (size_t w = 0; w < mWorlds.size(); ++w)
                {
                    if (mWorlds[w].id == run.spec->world)
                    {
                        found = static_cast<int>(w);
                        break;
                    }
                }
                if (found < 0)
                {
                    mWorlds.emplace_back();
                    found = static_cast<int>(mWorlds.size()) - 1;
                    WorldSlot& slot = mWorlds.back();
                    slot.id = run.spec->world;
                    WorldSourceError err;
                    if (!mOptions.source->Load(slot.id, slot.world, err))
                    {
                        slot.failed = true;
                        slot.error.SetText(err.message.Length() > 0 ? err.message.AsCStr() : "world failed to load");
                    }
                    else if (!slot.world.terrain)
                    {
                        slot.failed = true;
                        slot.error.SetText("world loaded empty (no terrain)");
                    }
                }
                run.world = found;
            }
        }

        void Execution::ExecuteRun(int index)
        {
            RunSlot& run = mRuns[index];
            const RunSpec& spec = *run.spec;
            WorldSlot& world = mWorlds[run.world];
            if (world.failed)
            {
                run.phase = Phase::InvalidWorld;
                run.error = world.error;
                return;
            }

            RunConfig config;
            config.weeks = spec.weeks;
            config.spinUpWeeks = spec.spinUpWeeks;
            config.executor = spec.executor;

            AdapterError ae;
            const double t0 = NowMs();
            const bool started = mOptions.adapter->Start(world.world, spec.params, spec.setup, config, ae);
            const double spinUpMs = NowMs() - t0;
            if (!started)
            {
                run.phase = Phase::Failed;
                NoteError(run.error, "start failed: ", "", ae.message.AsCStr());
                run.elapsedMs = spinUpMs;
                return;
            }

            if (spec.recordTrace)
            {
                run.trace = std::make_unique<RecordingTrace>(mOptions.adapter->SimKind(), *world.world.terrain);
                run.trace->SetRunData(mOptions.adapter->RunData());
            }
            std::vector<double> samples;
            uint32_t rangeCount = 0;
            double steppingMs = 0.0;
            bool ok = true;
            for (uint32_t w = 1; w <= spec.weeks; ++w)
            {
                const double s0 = NowMs();
                const bool stepped = mOptions.adapter->StepWeek(ae);
                steppingMs += NowMs() - s0;
                if (!stepped)
                {
                    char buf[64];
                    std::snprintf(buf, sizeof buf, "week %u failed: ", w);
                    NoteError(run.error, buf, "", ae.message.AsCStr());
                    ok = false;
                    break;
                }
                const StepProfile profile = mOptions.adapter->GetLastProfile();
                samples.push_back(profile.cpuMs);
                rangeCount = profile.rangeCount;
                if (run.trace)
                {
                    run.trace->BeginWeek();
                    mOptions.adapter->CommittedLayers(*run.trace);
                }
            }
            run.elapsedMs = spinUpMs + steppingMs;
            if (!ok)
            {
                run.phase = Phase::Failed;
                run.trace.reset();   // a partial trace is never evaluated
                return;
            }
            run.phase = Phase::Done;

            const RunPerformance perf = ComputeRunPerformance(spinUpMs, steppingMs, samples.data(), static_cast<unsigned int>(samples.size()),
                                                              rangeCount, spec.executor, spec.budget, IsDebugBuild());
            mHasPerf = true;
            mWallMs += spinUpMs + steppingMs;
            mAllSamples.insert(mAllSamples.end(), samples.begin(), samples.end());
            mPerfLabel = CombineLabels(mPerfLabel, perf.label);
        }

        void Execution::EvaluateFeed(FeedSlot& feed)
        {
            const ICheck& check = mChecks.At(feed.check);
            RunSlot& run = mRuns[feed.run];
            feed.evaluated = true;

            if (run.phase == Phase::InvalidWorld)
            {
                feed.result = Synthetic(check, CheckState::InvalidWorld, run.error.AsCStr());
            }
            else if (run.phase == Phase::Failed || !run.trace)
            {
                feed.result = Synthetic(check, CheckState::Pending, run.error.Length() > 0 ? run.error.AsCStr() : "run produced no trace");
            }
            else
            {
                const IWorldSimTrace* comparison = (feed.cmpRun >= 0 && mRuns[feed.cmpRun].trace) ? mRuns[feed.cmpRun].trace.get() : nullptr;
                WorldInfo info;
                info.world = mWorlds[run.world].id;
                info.view = mWorlds[run.world].world.terrain.get();
                const CheckInputs inputs{*run.trace, comparison, info};
                feed.result = EvaluateWithGuards(check, inputs);
            }

            // Default checks that produced a magnitude are judged against the baseline.
            CheckResult& r = feed.result;
            if (r.kind == CheckKind::Default && (r.state == CheckState::Pass || r.state == CheckState::MagnitudeMiss))
            {
                const BaselineStore::CompareResult cr = mBaseline.Compare(r, mWorlds[run.world].id);
                r.state = cr.state;
                const std::string name = check.Id().AsChar();
                if (cr.recorded)
                {
                    mRecordedNames.push_back(name);
                    if (r.state == CheckState::MagnitudeMiss)
                    {
                        mMissedNames.push_back(name);
                    }
                }
                else
                {
                    mUnrecordedNames.push_back(name);
                }
            }
        }

        bool Execution::StillReferenced(int runIndex) const
        {
            for (const FeedSlot& f : mFeeds)
            {
                if (!f.evaluated && (f.run == runIndex || f.cmpRun == runIndex))
                {
                    return true;
                }
            }
            return false;
        }

        void Execution::ReleaseTraces()
        {
            for (size_t i = 0; i < mRuns.size(); ++i)
            {
                if (mRuns[i].trace && !StillReferenced(static_cast<int>(i)))
                {
                    bool export_ = mOptions.traceExportMode == TraceExportMode::AllRuns;
                    if (mOptions.traceExportMode == TraceExportMode::FailingRuns)
                    {
                        for (const FeedSlot& f : mFeeds)
                        {
                            export_ = export_ || (f.run == static_cast<int>(i) && f.result.state != CheckState::Pass);
                        }
                    }
                    if (export_)
                    {
                        mOptions.traceSink->Export(mRuns[i].spec->id.AsCStr(), *mRuns[i].trace, mOptions.traceExportDir);
                    }
                    mRuns[i].trace.reset();
                }
            }
        }

        void Execution::Pump()
        {
            for (FeedSlot& f : mFeeds)
            {
                if (f.evaluated || mRuns[f.run].phase == Phase::Pending)
                {
                    continue;
                }
                if (f.cmpRun >= 0 && !Finished(mRuns[f.cmpRun]))
                {
                    continue;
                }
                EvaluateFeed(f);
            }
            ReleaseTraces();
        }

        RunOutcome Execution::Go()
        {
            RunOutcome outcome;

            // Options.
            if (mOptions.source == nullptr || mOptions.adapter == nullptr)
            {
                outcome.error.SetText("options: a world source and an adapter are required");
                return outcome;
            }

            if (mOptions.traceExportMode != TraceExportMode::Off && mOptions.traceSink == nullptr)
            {
                outcome.error.SetText("options: trace export is on but no trace sink was supplied");
                return outcome;
            }

            // Plan.
            PlanError planErr;
            if (!mPlan.Validate(mChecks, planErr))
            {
                outcome.error = planErr.message;
                return outcome;
            }

            mRuns.resize(mPlan.runs.Size());
            for (unsigned int i = 0; i < mPlan.runs.Size(); ++i)
            {
                RunSlot& slot = mRuns[i];
                slot.spec = &mPlan.runs[i];
                slot.selected = !mOptions.hasWorldFilter || slot.spec->world == mOptions.worldFilter;
            }
            LoadWorlds();

            for (unsigned int i = 0; i < mPlan.runs.Size(); ++i)
            {
                if (!mRuns[i].selected)
                {
                    continue;
                }
                const RunSpec& spec = mPlan.runs[i];
                for (unsigned int f = 0; f < spec.feeds.Size(); ++f)
                {
                    FeedSlot feed;
                    feed.run = static_cast<int>(i);
                    for (unsigned int c = 0; c < mChecks.Count(); ++c)
                    {
                        if (mChecks.At(c).Id() == spec.feeds[f].check)
                        {
                            feed.check = static_cast<int>(c);
                            break;
                        }
                    }
                    if (spec.feeds[f].hasComparison)
                    {
                        feed.cmpRun = mPlan.FindRun(spec.feeds[f].comparisonOf.AsCStr());
                    }
                    mFeeds.push_back(feed);
                }
            }

            // Non-exclusive runs in plan order, then exclusive runs in plan order.
            for (int pass = 0; pass < 2; ++pass)
            {
                for (unsigned int i = 0; i < mPlan.runs.Size(); ++i)
                {
                    if (mRuns[i].selected && mPlan.runs[i].exclusive == (pass == 1))
                    {
                        mOrder.push_back(static_cast<int>(i));
                    }
                }
            }
            for (int index : mOrder)
            {
                ExecuteRun(index);
                Pump();
            }
            Pump();

            outcome.executed = true;
            FillReport(outcome);
            if (mOptions.recordBaseline)
            {
                RecordBaseline(outcome);
            }
            Write(outcome);
            return outcome;
        }

        void Execution::FillReport(RunOutcome& outcome)
        {
            RunReport& r = mReport;
            r.runs.RemoveAll();
            r.checks.RemoveAll();
            r.baseline.recorded.RemoveAll();
            r.baseline.missed.RemoveAll();
            r.baseline.unrecorded.RemoveAll();
            r.edgeCases.cases.RemoveAll();
            r.edgeCases.sim.SetText("");
            r.hasPerformance = false;
            r.performance = ReportPerformance();

            // Checks in registry order; one aggregated entry per check fed by a selected run.
            DynamicArrayResults results;
            results.Reserve(mChecks.Count() > 0 ? mChecks.Count() : 1);
            for (unsigned int c = 0; c < mChecks.Count(); ++c)
            {
                const FeedSlot* worst = nullptr;
                ReportCheck entry;
                for (const FeedSlot& f : mFeeds)
                {
                    if (f.check != static_cast<int>(c))
                    {
                        continue;
                    }
                    if (worst == nullptr || Rank(f.result.state) > Rank(worst->result.state))
                    {
                        worst = &f;
                    }
                    const char* runId = mRuns[f.run].spec->id.AsCStr();
                    bool seen = false;
                    for (unsigned int k = 0; k < entry.runs.Size(); ++k)
                    {
                        seen = seen || std::strcmp(entry.runs[k].AsCStr(), runId) == 0;
                    }
                    if (!seen && !entry.runs.IsFull())
                    {
                        entry.runs.Add(String64(runId));
                    }
                }
                if (worst == nullptr)
                {
                    continue;
                }
                entry.name.SetText(mChecks.At(c).Id().AsChar());
                entry.result = worst->result;
                AppendTo(r.checks, entry);
                results.Add(entry.result);
            }

            unsigned int worldFailures = 0;
            for (const WorldSlot& w : mWorlds)
            {
                worldFailures += w.failed ? 1u : 0u;
            }
            r.verdict = VerdictRule::Derive(results, worldFailures);
            if (r.verdict == Verdict::Pass && r.checks.Size() == 0 && mChecks.Count() > 0)
            {
                r.verdict = Verdict::Incomplete;   // nothing was evaluated (for example a world filter that matches no run): never a vacuous pass
            }
            outcome.verdict = r.verdict;

            // World block: the first selected run's world.
            r.world = ReportWorld();
            if (!mOrder.empty())
            {
                const WorldSlot* ws = nullptr;
                for (unsigned int i = 0; i < mRuns.size() && ws == nullptr; ++i)
                {
                    if (mRuns[i].selected)
                    {
                        ws = &mWorlds[mRuns[i].world];
                    }
                }
                if (ws != nullptr)
                {
                    r.world.id.SetText(ws->id.AsChar());
                    if (!ws->failed)
                    {
                        r.world.size = ws->world.size;
                        Hex64(ws->world.hash, r.world.revision);
                    }
                }
            }

            for (int index : mOrder)
            {
                const RunSlot& run = mRuns[index];
                ReportRun rr;
                rr.id = run.spec->id;
                rr.weeks = run.spec->weeks;
                rr.executor.SetText(ExecutorName(run.spec->executor));
                rr.elapsedMs = run.elapsedMs;
                rr.error = run.error;
                AppendTo(r.runs, rr);
            }

            for (const std::string& n : mRecordedNames)   { AppendTo(r.baseline.recorded, String128(n.c_str())); }
            for (const std::string& n : mMissedNames)     { AppendTo(r.baseline.missed, String128(n.c_str())); }
            for (const std::string& n : mUnrecordedNames) { AppendTo(r.baseline.unrecorded, String128(n.c_str())); }

            if (mOptions.edgeCases != nullptr)
            {
                r.edgeCases.sim = mOptions.edgeCases->sim;
                for (unsigned int i = 0; i < mOptions.edgeCases->cases.Size(); ++i)
                {
                    AppendTo(r.edgeCases.cases, mOptions.edgeCases->cases[i]);
                }
            }

            if (mHasPerf)
            {
                r.hasPerformance = true;
                double sum = 0.0;
                double mx = 0.0;
                for (double s : mAllSamples)
                {
                    sum += s;
                    mx = s > mx ? s : mx;
                }
                r.performance.maxStepMs = mx;
                r.performance.meanStepMs = mAllSamples.empty() ? 0.0 : sum / static_cast<double>(mAllSamples.size());
                r.performance.p95StepMs = Percentile(mAllSamples.data(), static_cast<unsigned int>(mAllSamples.size()), 0.95);
                r.performance.wallMs = mWallMs;
                r.performance.label = mPerfLabel;
            }
            r.environment = mOptions.environment;
        }

        void Execution::RecordBaseline(RunOutcome& outcome)
        {
            const NameLookup lookup = mOptions.names != nullptr ? *mOptions.names : mChecks.AsNameLookup();
            for (size_t w = 0; w < mWorlds.size(); ++w)
            {
                if (mWorlds[w].failed)
                {
                    continue;
                }
                DynamicArrayResults results;
                results.Reserve(8);
                for (const FeedSlot& f : mFeeds)
                {
                    if (f.run >= 0 && mRuns[f.run].world == static_cast<int>(w) && f.result.kind == CheckKind::Default)
                    {
                        if (results.Size() == results.Capacity())
                        {
                            results.Reserve(results.Capacity() * 2);
                        }
                        results.Add(f.result);
                    }
                }
                if (results.Size() == 0)
                {
                    continue;
                }
                BaselineError err;
                if (!mBaseline.Record(mWorlds[w].id, mWorlds[w].id.AsChar(), results, lookup, false, err))
                {
                    outcome.baselineError = err.message;
                }
            }
        }

        void Execution::Write(RunOutcome& outcome)
        {
            if (mOptions.outputDir == nullptr)
            {
                return;
            }
            const char* fileName = mOptions.reportFileName != nullptr ? mOptions.reportFileName : "report.json";
            std::string path = mOptions.outputDir;
            if (!path.empty() && path.back() != '/' && path.back() != '\\')
            {
                path += '/';
            }
            path += fileName;
            if (path.size() >= String256::Capacity())
            {
                outcome.writeError.SetText("report path too long");
                return;
            }
            Dia::Core::Containers::DynamicArray<char> bytes;
            SerializeReport(mReport, true, bytes);
            AtomicWriteError err;
            if (bytes.Size() == 0 || !AtomicWrite(path.c_str(), &bytes[0], bytes.Size(), err, mOptions.writeHooks))
            {
                outcome.writeError = err.message;
                return;
            }
            outcome.reportWritten = true;
            outcome.reportPath.SetText(path.c_str());
        }
    }

    RunOutcome SimRunner::Run(const RunPlan& plan, const CheckRegistry& checks, BaselineStore& baseline, const RunOptions& options, RunReport& report)
    {
        Execution execution(plan, checks, baseline, options, report);
        return execution.Go();
    }
}
