#pragma once
// A4 Climate Cycles: strict loader for climate_cycles.json (envelope cow.climate_cycles v1).
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/climate-cycles.md ("The cycle file", AC 1-3, 5, 41)
//
// Same shape as InfluenceKindCatalogue::Load: the caller supplies the parsed data and the parsed sidecar
// (climate_cycles.schema.json, cow.climate_cycles value schema). Numeric ranges come from the sidecar entries
// `climate_cycles[].<field>`; structure, ids, pattern and keyframe rules are checked here. All-or-nothing: any
// fault leaves `out` empty (no active cycles) and fills `err` with the first offending path.

#include <DraoiHexWorldWeather/ClimateCycles.h>

#include <DiaCore/Strings/String64.h>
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

// ---- Definition hash and atomic reload (spec AC 4, AC 6) ----

// FNV-1a 64 over every definition field of every cycle, in a fixed order, byte by byte (no struct memory, so padding
// never matters): count, then per cycle id text, id crc, enabled, periodDays, phaseDays, hasPinned, pinnedPhaseDays,
// shape, keyframes (count, then u and value bit patterns), the three amplitudes, pattern type, a, b, regionIds (count,
// then values). A new field must be added here and to the per-field table in TestClimateCyclesFile.cpp.
uint64_t HashClimateCycles(const ClimateCycleSet& set);

// The pure part of the records-reload hook: loads into a temporary and swaps into `active` only on success. On failure
// `active` is untouched (the previous set stays active) and err names the path. (There is no ApplyCycleOverrides.)
bool ReloadClimateCycles(const Json::Value& data, const Json::Value& sidecar, const char* fileName,
                         ClimateCycleSet& active, ClimateCycleError& err);

// ---- Save codec (spec AC 34 codec half, AC 35) ----
// JSON: {"cycles_hash": <uint64>, "cycles": [{"id", "enabled", "phase_days", "pinned_phase_days" (only when pinned)}]}.
// No version key. An absent (null) block restores as "no active cycles": every cycle disabled, no warning.

struct ClimateCodecError
{
    Dia::Core::Containers::String64  key;      // e.g. cycles[2].phase_days
    Dia::Core::Containers::String256 reason;
    Dia::Core::Containers::String256 Message() const;
};

struct ClimateRestoreReport
{
    uint32_t droppedIds = 0;       // saved ids with no cycle in the current file
    uint32_t reducedPhases = 0;    // cycles whose saved phase was at or past the period (reduced modulo it, one warning each)
    bool     hashMismatch = false; // cycles_hash differs from the current file (caller warns); saved phases still kept
};

// `defs` supplies the id text of each cycle (ClimateCycles keeps only the id crc); the caller owns it. `cyclesHash` is
// HashClimateCycles of the loaded file's set.
void EncodeClimateState(const ClimateCycles& cycles, const ClimateCycleSet& defs, uint64_t cyclesHash, Json::Value& out);

// Consistency check only. Mutates nothing. Null is valid (absent block).
bool ValidateClimateState(const Json::Value& json, ClimateCodecError& err);

// Validates first (on false nothing is touched), then restores by id. `defs` supplies each cycle's current period.
bool DecodeClimateState(const Json::Value& json, uint64_t currentHash, const ClimateCycleSet& defs,
                        ClimateCycles& cycles, ClimateRestoreReport& report, ClimateCodecError& err);

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
