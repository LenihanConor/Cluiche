// The SLOW_ test hook: runs a plan synchronously and turns the verdict into test failures and warnings the same way for every
// sim (Weather now, Hydrology and Ecology later). The decision is a plain function so it is provable without a real test failure.
//   HardFail      fails, naming each failed check and its reopen section
//   InvalidWorld  fails, naming the world and the reason ("bake or content problem")
//   Incomplete    fails, naming each Pending check and what it lacked
//   MagnitudeMiss prints a warning per check and passes
//   Pass          passes;  Cancelled fails (it cannot happen with the synchronous runner, so it means a bug)
// A report write failure, a baseline record failure, or a plan/option problem also fails. Header-only gtest glue
// (ExpectSlowVerdict); everything else is gtest-free.
#pragma once

#include <DraoiHexWorldSimRunner/SimRunner.h>

#include <cstdio>
#include <string>
#include <vector>

namespace Draoi::HexWorld::SimRunner::Testing
{
    struct SlowRunOptions
    {
        IWorldSimAdapter*   adapter = nullptr;          // required
        IBakedWorldSource*  source = nullptr;           // required
        const char*         outputDir = nullptr;        // caller-supplied (PD-009); the report is always written here; required
        const char*         archiveDir = nullptr;       // optional: the same report bytes are also written here
        const char*         reportFileName = "report.json";

        // Explicit, forwarded to the runner. The helper never turns it on by itself.
        bool                recordBaseline = false;

        bool                hasWorldFilter = false;
        Dia::Core::StringCRC worldFilter;
        const NameLookup*   names = nullptr;
        const EdgeCaseTable* edgeCases = nullptr;
        ReportEnvironment   environment;
        TraceExportMode     traceExportMode = TraceExportMode::Off;
        const char*         traceExportDir = nullptr;
        ITraceSink*         traceSink = nullptr;
    };

    // The result of one run. Not copyable (RunReport holds arrays); the caller owns it and passes it to the runner by reference.
    struct SlowVerdictOutcome
    {
        RunOutcome  run;
        RunReport   report;
        std::string archivePath;    // set when the archive copy was written
        std::string archiveError;   // set when it was wanted and failed
    };

    // Runs `plan` through SimRunner::Run (synchronous) with the options, writes the report to outputDir, copies it to archiveDir
    // when given. Creates the directories. Never throws.
    void RunPlanForSlowTest(const RunPlan& plan, const CheckRegistry& checks, BaselineStore& baseline, const SlowRunOptions& options,
                            SlowVerdictOutcome& out);

    struct SlowVerdictDecision
    {
        std::vector<std::string> failures;   // each is a complete message
        std::vector<std::string> warnings;
        bool Passed() const { return failures.empty(); }
    };

    // The pure decision: what the outcome means for a test.
    SlowVerdictDecision DecideSlowVerdict(const SlowVerdictOutcome& outcome);
}

#if defined(GTEST_INCLUDE_GTEST_GTEST_H_) || __has_include(<gtest/gtest.h>)
#include <gtest/gtest.h>

namespace Draoi::HexWorld::SimRunner::Testing
{
    // Applies the decision to GoogleTest: ADD_FAILURE per failure, a printed warning per warning.
    inline void ExpectSlowVerdict(const SlowVerdictOutcome& outcome)
    {
        const SlowVerdictDecision decision = DecideSlowVerdict(outcome);
        for (const std::string& w : decision.warnings)
        {
            std::printf("[  SLOW WARN ] %s\n", w.c_str());
        }
        for (const std::string& f : decision.failures)
        {
            ADD_FAILURE() << f;
        }
    }
}
#endif
