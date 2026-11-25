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

// ---- World start phase (spec "Start phase (per world)", AC 19-21) ----

enum class ClimateStartMode : uint8_t { Warm, Fraction, Seeded };

struct ClimateStartSpec
{
    ClimateStartMode mode = ClimateStartMode::Warm;
    Dia::Core::Containers::DynamicArrayC<Dia::Core::StringCRC, kMaxClimateCycles> ids;   // Fraction only
    Dia::Core::Containers::DynamicArrayC<float, kMaxClimateCycles>                fractions;   // parallel to ids, each in [0, 1]
};

// Sets each cycle's phaseDays from the start spec. Warm leaves the file's value; Fraction sets round(f * period) % period
// for each listed id; Seeded sets Fnv1a64(worldSeed as 8 little-endian bytes, then idText) % periodDays (no RNG state).
// Returns the number of Fraction ids that matched no cycle (ignored; the caller warns). 0 for the other modes.
uint32_t ApplyClimateStart(ClimateCycleSet& set, const ClimateStartSpec& spec, uint64_t worldSeed);

// AC 21 precedence: the preset/bundle spec, then the .diaapp config spec; nullptr (both null) means the default, warm.
const ClimateStartSpec* ChooseStartSpec(const ClimateStartSpec* preset, const ClimateStartSpec* config);

// The .diaapp module config block: "climate": {"file": "...", "start": "warm" | "seeded" | {"<id>": <fraction>}}.
struct ClimateConfig
{
    bool                                  present = false;    // false: no block (no cycles, not an error)
    Dia::Core::Containers::String256      file;
    bool                                  hasStart = false;   // false: start key omitted (falls through to warm)
    ClimateStartSpec                      start;
};

// Absent or null block: out is default (present false), returns true. Unknown key, wrong type or a fraction outside
// [0, 1]: returns false, out is default and err.path names the key (e.g. climate.start.ice_age_40y).
bool ParseClimateConfig(const Json::Value& block, ClimateConfig& out, ClimateCycleError& err);

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
