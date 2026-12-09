// SimRunner: the generic synchronous runner. Executes a RunPlan through an IWorldSimAdapter, evaluates the registered
// checks, judges Default checks against the baseline, derives one verdict and fills (and optionally writes) a RunReport.
// Holds no global or static state. Never throws; missing data is Pending or InvalidWorld, never a pass or a fail.
#pragma once

#include <DraoiHexWorldSimRunner/AtomicWrite.h>
#include <DraoiHexWorldSimRunner/BakedWorld.h>
#include <DraoiHexWorldSimRunner/BaselineStore.h>
#include <DraoiHexWorldSimRunner/CheckRegistry.h>
#include <DraoiHexWorldSimRunner/EdgeCaseTable.h>
#include <DraoiHexWorldSimRunner/RunPlan.h>
#include <DraoiHexWorldSimRunner/RunReport.h>
#include <DraoiHexWorldSimRunner/WorldSimAdapter.h>

#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Strings/String256.h>

namespace Draoi::HexWorld::SimRunner
{
    enum class TraceExportMode : uint8_t { Off, FailingRuns, AllRuns };

    // Caller-supplied writer for a run's trace (for example a dia.cell_history export). Called before the trace is released.
    class ITraceSink
    {
    public:
        virtual ~ITraceSink() = default;
        virtual void Export(const char* runId, const IWorldSimTrace& trace, const char* dir) = 0;
    };

    struct RunOptions
    {
        // Only runs on this world execute (and only checks they feed are reported). Plan validation still covers the whole plan.
        bool                 hasWorldFilter = false;
        Dia::Core::StringCRC worldFilter;

        // Caller-supplied output location (PD-009); null = build and return the report, write nothing.
        const char*          outputDir = nullptr;
        const char*          reportFileName = "report.json";

        // Explicit; Record is called once per world at the end, adding only absent entries.
        bool                 recordBaseline = false;
        bool                 forceBaseline = false;   // reserved: never used in version 1

        const NameLookup*    names = nullptr;         // default: the registry's lookup

        IBakedWorldSource*   source = nullptr;        // required
        IWorldSimAdapter*    adapter = nullptr;       // required

        const EdgeCaseTable* edgeCases = nullptr;     // already validated by the caller; copied into the report
        ReportEnvironment    environment;             // written as given

        // Optional trace export. FailingRuns = runs feeding at least one check that did not Pass. A null sink with the mode on
        // is an options error reported before any run starts.
        TraceExportMode      traceExportMode = TraceExportMode::Off;
        const char*          traceExportDir = nullptr;
        ITraceSink*          traceSink = nullptr;

        const AtomicWriteHooks* writeHooks = nullptr; // test-only failure injection
    };

    struct RunOutcome
    {
        Verdict                          verdict = Verdict::Incomplete;
        bool                             executed = false;     // false when plan or option validation stopped the run
        Dia::Core::Containers::String256 error;                // plan or option problems (nothing ran)
        bool                             reportWritten = false;
        Dia::Core::Containers::String256 reportPath;           // set when written
        Dia::Core::Containers::String256 writeError;           // set when the write failed
        Dia::Core::Containers::String256 baselineError;        // set when recording the baseline failed
    };

    class SimRunner
    {
    public:
        static RunOutcome Run(const RunPlan& plan, const CheckRegistry& checks, BaselineStore& baseline, const RunOptions& options, RunReport& report);
    };
}
