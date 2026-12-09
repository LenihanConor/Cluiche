// RunReport: the typed run report and its deterministic JSON builder. A data model; the runner fills it.
#pragma once

#include <DraoiHexWorldSimRunner/CheckTypes.h>
#include <DraoiHexWorldSimRunner/EdgeCaseTable.h>

#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DiaCore/Containers/Arrays/DynamicArrayC.h>
#include <DiaCore/Strings/String256.h>
#include <DiaCore/Strings/String128.h>
#include <DiaCore/Strings/String64.h>

#include <DiaCore/Json/external/json/json.h>

#include <cstdint>

namespace Draoi::HexWorld::SimRunner
{
    enum class Verdict : uint8_t { Pass, MagnitudeMisses, Incomplete, HardFail, InvalidWorld, Cancelled };
    enum class PerformanceLabel : uint8_t { Within, Over, NotMeasured };

    struct ReportWorld
    {
        Dia::Core::Containers::String64 id;
        Dia::Core::Containers::String64 preset;
        uint64_t                        seed = 0;
        uint32_t                        size = 0;
        Dia::Core::Containers::String64 revision;
    };

    struct ReportRun
    {
        Dia::Core::Containers::String64 id;
        uint32_t                        weeks = 0;
        Dia::Core::Containers::String64 executor;
        double                          elapsedMs = 0.0;
        Dia::Core::Containers::String256 error;      // why the run did not complete (world failure, adapter error); empty when it did
    };

    // CheckResult::id is only a CRC, so the report carries the check's name beside it.
    struct ReportCheck
    {
        Dia::Core::Containers::String64 name;
        CheckResult                     result;
        // Ids of the runs that fed this check (empty when the filler does not know them).
        Dia::Core::Containers::DynamicArrayC<Dia::Core::Containers::String64, 8> runs;
    };

    struct ReportBaseline
    {
        Dia::Core::Containers::DynamicArray<Dia::Core::Containers::String128> recorded;
        Dia::Core::Containers::DynamicArray<Dia::Core::Containers::String128> missed;
        Dia::Core::Containers::DynamicArray<Dia::Core::Containers::String128> unrecorded;
    };

    // Informational only; never changes the verdict.
    struct ReportPerformance
    {
        double           maxStepMs = 0.0;
        double           meanStepMs = 0.0;
        double           p95StepMs = 0.0;
        double           wallMs = 0.0;
        PerformanceLabel label = PerformanceLabel::NotMeasured;
    };

    struct ReportEnvironment
    {
        Dia::Core::Containers::String64 build;
        uint32_t                        cores = 0;
        uint32_t                        workerCap = 0;
        Dia::Core::Containers::String64 gitRevision;
    };

    struct RunReport
    {
        static constexpr const char* kFormat = "draoi.simrunner_report";
        static constexpr int         kVersion = 1;

        Verdict                                                  verdict = Verdict::Incomplete;
        ReportWorld                                              world;
        Dia::Core::Containers::DynamicArray<ReportRun>           runs;
        Dia::Core::Containers::DynamicArray<ReportCheck>         checks;
        ReportBaseline                                           baseline;
        EdgeCaseTable                                            edgeCases;
        bool                                                     hasPerformance = false;
        ReportPerformance                                        performance;
        bool                                                     hasSimBlock = false;
        Json::Value                                              simBlock;   // free-form per-sim block, written under "sim"
        ReportEnvironment                                        environment;
    };

    // Append helper: DynamicArray needs capacity reserved before Add.
    template <class T>
    void AppendTo(Dia::Core::Containers::DynamicArray<T>& list, const T& value)
    {
        if (list.Size() == list.Capacity())
        {
            list.Reserve(list.Capacity() < 8 ? 8 : list.Capacity() * 2);
        }
        list.Add(value);
    }

    const char* VerdictName(Verdict v);

    // Keys are emitted in jsoncpp's sorted order (the fixed order); checks keep the order given.
    // includeEnvironment == false omits the "environment" block (for byte-comparison across machines).
    void BuildReportJson(const RunReport& report, Json::Value& out, bool includeEnvironment = true);

    // Serialized text (2-space indent, 17 significant digits, trailing newline), no terminator; pass data()/Size() to AtomicWrite.
    void SerializeReport(const RunReport& report, bool includeEnvironment, Dia::Core::Containers::DynamicArray<char>& bytes);
}
