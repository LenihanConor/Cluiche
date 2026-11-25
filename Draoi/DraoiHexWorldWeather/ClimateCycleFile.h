#pragma once
// A4 Climate Cycles: strict loader for climate_cycles.json (envelope cow.climate_cycles v1).
// Spec: docs/specs/applications/cow/systems/a4-weather/climate-cycles.md ("The cycle file", AC 1-3, 5, 41)
//
// Same shape as InfluenceKindCatalogue::Load: the caller supplies the parsed data and the parsed sidecar
// (climate_cycles.schema.json, cow.climate_cycles value schema). Numeric ranges come from the sidecar entries
// `climate_cycles[].<field>`; structure, ids, pattern and keyframe rules are checked here. All-or-nothing: any
// fault leaves `out` empty (no active cycles) and fills `err` with the first offending path.

#include <DraoiHexWorldWeather/ClimateCycles.h>

#include <DiaCore/Strings/String256.h>
#include <DiaCore/Json/external/json/json.h>

namespace Draoi {
namespace HexWorld {
namespace Weather {

struct ClimateCycleError
{
    Dia::Core::Containers::String256 file;
    Dia::Core::Containers::String256 path;     // e.g. climate_cycles[1].amplitude.temperature
    Dia::Core::Containers::String256 reason;
    Dia::Core::Containers::String256 Message() const;   // "<file>: <path>: <reason>"
};

enum class ClimateCycleLoadStatus : uint8_t
{
    Loaded,    // file valid; out holds its cycles
    Missing,   // no data file: no cycles, not an error (cycles are optional)
    Invalid,   // bad file: no cycles, err filled (caller sets health Failing)
};

// Loads from parsed JSON. False on any fault: out is emptied and err names the path.
bool LoadClimateCycles(const Json::Value& data, const Json::Value& sidecar, const char* fileName,
                       ClimateCycleSet& out, ClimateCycleError& err);

// Reads and parses both files, then loads. A missing data file is Missing (out empty, err untouched). An unreadable or
// unparsable data file, or a missing sidecar, is Invalid.
ClimateCycleLoadStatus LoadClimateCyclesFile(const char* dataPath, const char* sidecarPath,
                                             ClimateCycleSet& out, ClimateCycleError& err);

// The two shipped defaults (GDD 10b): oscillation_4y and ice_age_40y. Equal to the shipped climate_cycles.json.
ClimateCycleSet DefaultCycles();

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
