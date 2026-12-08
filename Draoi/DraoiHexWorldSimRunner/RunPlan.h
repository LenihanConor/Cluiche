// RunPlan: the data a game hands the runner (runs, which checks each feeds, budgets) and its validation.
#pragma once

#include <DraoiHexWorldSimRunner/CheckRegistry.h>
#include <DraoiHexWorldSimRunner/WorldSimAdapter.h>

#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DiaCore/Containers/Arrays/DynamicArrayC.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Strings/String256.h>
#include <DiaCore/Strings/String64.h>

#include <cstdint>

namespace Draoi::HexWorld::SimRunner
{
    // Game data. A limit <= 0 means absent; with both absent a run's performance is NotMeasured.
    struct PerfBudget
    {
        double wallMsLimit = 0.0;
        double stepCpuMsLimit = 0.0;   // compared with the run's p95 step CPU
    };

    // A run supplies `check` as primary; comparison checks also name the run whose trace is the comparison.
    struct RunFeed
    {
        Dia::Core::StringCRC            check;
        bool                            hasComparison = false;
        Dia::Core::Containers::String64 comparisonOf;      // a run id, used when hasComparison
    };

    constexpr unsigned int kMaxRunFeeds = 12;

    struct RunSpec
    {
        Dia::Core::Containers::String64                                  id;
        Dia::Core::StringCRC                                             world;
        uint32_t                                                         weeks = 0;
        uint32_t                                                         spinUpWeeks = 0;
        SimParams                                                        params;
        SetupList                                                        setup;
        ExecutorKind                                                     executor = ExecutorKind::Capped;
        Dia::Core::Containers::DynamicArrayC<RunFeed, kMaxRunFeeds>      feeds;
        bool                                                             exclusive = false;    // runs last and alone
        bool                                                             recordTrace = true;   // false = timings only (feeds must be empty)
        PerfBudget                                                       budget;
    };

    struct PlanError
    {
        Dia::Core::Containers::String256 message;   // every problem, by id, joined with "; "
    };

    struct RunPlan
    {
        Dia::Core::Containers::DynamicArray<RunSpec> runs;

        void AddRun(const RunSpec& run);
        // Index of the run with this id, or -1.
        int  FindRun(const char* id) const;

        // Fails (listing every problem by id) on a duplicate run id, a feed or comparisonOf that does not exist, a run
        // comparing with itself, a recordTrace=false run that feeds checks or is used as a comparison, and a registered
        // check that no run feeds. Nothing runs on failure.
        bool Validate(const CheckRegistry& checks, PlanError& err) const;
    };
}
