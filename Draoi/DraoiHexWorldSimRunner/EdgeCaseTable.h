// EdgeCaseTable: a sim's edge-case coverage file (covered with run ids, or untested with a reason), parsed and validated.
#pragma once

#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DiaCore/Containers/Arrays/DynamicArrayC.h>
#include <DiaCore/Strings/String256.h>
#include <DiaCore/Strings/String64.h>

#include <DiaCore/Json/external/json/json.h>

namespace Draoi::HexWorld::SimRunner
{
    struct EdgeCaseError
    {
        Dia::Core::Containers::String256 message;
    };

    // A borrowed list of names (ids supplied by the sim, run ids supplied by the plan).
    struct NameList
    {
        const char* const* names = nullptr;
        unsigned int       count = 0;
    };

    constexpr unsigned int kMaxRunsPerCase = 8;

    struct EdgeCaseEntry
    {
        Dia::Core::Containers::String64                         id;
        bool                                                    covered = false;   // false = untested
        // Fixed capacity: a DynamicArray nested in a DynamicArray element does not survive Add (operator= does not grow).
        Dia::Core::Containers::DynamicArrayC<Dia::Core::Containers::String64, kMaxRunsPerCase> runs;
        Dia::Core::Containers::String256                        reason;
    };

    struct EdgeCaseTable
    {
        static constexpr const char* kFormat = "draoi.simrunner_edge_cases";
        static constexpr int         kVersion = 1;

        Dia::Core::Containers::String64                          sim;
        Dia::Core::Containers::DynamicArray<EdgeCaseEntry>       cases;

        // Atomic: on failure the table is unchanged and err.message says why. Checks shape only; Validate checks coverage.
        bool Parse(const Json::Value& root, EdgeCaseError& err);

        // Fails on a missing, extra or duplicate id, an untested entry with no reason, a covered entry with no runs,
        // and a covered run id not in knownRunIds.
        bool Validate(const NameList& expectedIds, const NameList& knownRunIds, EdgeCaseError& err) const;

        // Envelope form; Parse(ToJson(t)) reproduces t.
        void ToJson(Json::Value& out) const;
    };
}
