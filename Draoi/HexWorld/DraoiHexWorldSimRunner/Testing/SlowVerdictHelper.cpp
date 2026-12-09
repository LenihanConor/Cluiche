#include <DraoiHexWorldSimRunner/Testing/SlowVerdictHelper.h>

#include <DraoiHexWorldSimRunner/AtomicWrite.h>

#include <cmath>
#include <cstdio>
#include <filesystem>

namespace Draoi::HexWorld::SimRunner::Testing
{
    namespace
    {
        std::string Format(const char* fmt, const char* a, const char* b = "", const char* c = "")
        {
            char buf[1024];
            std::snprintf(buf, sizeof buf, fmt, a, b, c);
            return buf;
        }

        std::string WorldName(const RunReport& report)
        {
            return report.world.id.Length() > 0 ? report.world.id.AsCStr() : "(none)";
        }

        void DescribeCheck(const ReportCheck& c, const char* tag, std::string& out)
        {
            char buf[1024];
            std::snprintf(buf, sizeof buf, "%s [test %u] %s: %s", c.name.AsCStr(), unsigned(c.result.test), tag, c.result.detail.AsCStr());
            out = buf;
            if (c.result.reopenSection.Length() > 0)
            {
                out += " (reopen section ";
                out += c.result.reopenSection.AsCStr();
                out += ")";
            }
        }

        std::string WriteArchive(const RunReport& report, const SlowRunOptions& options, std::string& error)
        {
            std::error_code ec;
            std::filesystem::create_directories(options.archiveDir, ec);
            std::filesystem::path path = std::filesystem::path(options.archiveDir) / (options.reportFileName != nullptr ? options.reportFileName : "report.json");
            Dia::Core::Containers::DynamicArray<char> bytes;
            SerializeReport(report, true, bytes);
            AtomicWriteError err;
            if (bytes.Size() == 0 || !AtomicWrite(path.string().c_str(), &bytes[0], bytes.Size(), err))
            {
                error = err.message.Length() > 0 ? err.message.AsCStr() : "archive write failed";
                return std::string();
            }
            return path.string();
        }
    }

    void RunPlanForSlowTest(const RunPlan& plan, const CheckRegistry& checks, BaselineStore& baseline, const SlowRunOptions& options,
                            SlowVerdictOutcome& out)
    {
        out.archivePath.clear();
        out.archiveError.clear();
        if (options.outputDir == nullptr)
        {
            out.run = RunOutcome();
            out.run.error.SetText("slow verdict helper: outputDir is required");
            return;
        }
        std::error_code ec;
        std::filesystem::create_directories(options.outputDir, ec);

        RunOptions run;
        run.hasWorldFilter = options.hasWorldFilter;
        run.worldFilter = options.worldFilter;
        run.outputDir = options.outputDir;
        run.reportFileName = options.reportFileName;
        run.recordBaseline = options.recordBaseline;   // forwarded as given; never set here
        run.names = options.names;
        run.source = options.source;
        run.adapter = options.adapter;
        run.edgeCases = options.edgeCases;
        run.environment = options.environment;
        run.traceExportMode = options.traceExportMode;
        run.traceExportDir = options.traceExportDir;
        run.traceSink = options.traceSink;

        out.run = SimRunner::Run(plan, checks, baseline, run, out.report);

        if (options.archiveDir != nullptr && out.run.executed)
        {
            out.archivePath = WriteArchive(out.report, options, out.archiveError);
        }
    }

    SlowVerdictDecision DecideSlowVerdict(const SlowVerdictOutcome& outcome)
    {
        SlowVerdictDecision d;
        const RunOutcome& run = outcome.run;
        const RunReport&  report = outcome.report;

        if (!run.executed)
        {
            d.failures.push_back(Format("slow verdict: the plan or options were rejected, nothing ran: %s", run.error.AsCStr()));
            return d;
        }
        if (run.writeError.Length() > 0)
        {
            d.failures.push_back(Format("slow verdict: the report could not be written: %s", run.writeError.AsCStr()));
        }
        if (run.baselineError.Length() > 0)
        {
            d.failures.push_back(Format("slow verdict: recording the baseline failed: %s", run.baselineError.AsCStr()));
        }
        if (!outcome.archiveError.empty())
        {
            d.failures.push_back(Format("slow verdict: the archive copy could not be written: %s", outcome.archiveError.c_str()));
        }

        switch (run.verdict)
        {
        case Verdict::Pass:
            break;
        case Verdict::MagnitudeMisses:
            break;
        case Verdict::HardFail:
        {
            bool any = false;
            for (unsigned int i = 0; i < report.checks.Size(); ++i)
            {
                if (report.checks[i].result.state == CheckState::Fail)
                {
                    std::string text;
                    DescribeCheck(report.checks[i], "HARD FAIL", text);
                    d.failures.push_back("slow verdict HardFail: " + text);
                    any = true;
                }
            }
            if (!any)
            {
                d.failures.push_back("slow verdict HardFail: the verdict is HardFail but no check reports a failure");
            }
            break;
        }
        case Verdict::InvalidWorld:
        {
            std::string reason;
            for (unsigned int i = 0; i < report.runs.Size() && reason.empty(); ++i)
            {
                if (report.runs[i].error.Length() > 0)
                {
                    reason = report.runs[i].error.AsCStr();
                }
            }
            for (unsigned int i = 0; i < report.checks.Size() && reason.empty(); ++i)
            {
                if (report.checks[i].result.state == CheckState::InvalidWorld)
                {
                    reason = report.checks[i].result.detail.AsCStr();
                }
            }
            if (reason.empty())
            {
                reason = "no reason reported";
            }
            d.failures.push_back("slow verdict InvalidWorld: world '" + WorldName(report) + "' is not usable (bake or content problem): " + reason);
            break;
        }
        case Verdict::Incomplete:
        {
            bool any = false;
            for (unsigned int i = 0; i < report.checks.Size(); ++i)
            {
                if (report.checks[i].result.state == CheckState::Pending)
                {
                    std::string text;
                    DescribeCheck(report.checks[i], "PENDING", text);
                    d.failures.push_back("slow verdict Incomplete: " + text);
                    any = true;
                }
            }
            if (!any)
            {
                d.failures.push_back("slow verdict Incomplete: no check was evaluated (for example a world filter that matched no run)");
            }
            break;
        }
        case Verdict::Cancelled:
            d.failures.push_back("slow verdict Cancelled: the synchronous runner cannot cancel, this is a bug");
            break;
        }

        for (unsigned int i = 0; i < report.checks.Size(); ++i)
        {
            const ReportCheck& c = report.checks[i];
            if (c.result.state == CheckState::MagnitudeMiss)
            {
                char buf[512];
                std::snprintf(buf, sizeof buf, "%s: measured %.6g, baseline %.6g (%s)", c.name.AsCStr(), c.result.measured,
                              c.result.threshold, c.result.detail.AsCStr());
                d.warnings.push_back(buf);
            }
        }
        return d;
    }
}
