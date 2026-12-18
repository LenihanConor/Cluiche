#pragma once
// A4 Climate Cycles: data types of the cycle catalogue (climate_cycles.json).
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/climate-cycles.md (Public API)

#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DiaCore/Containers/Arrays/DynamicArrayC.h>
#include <DraoiHexWorldWeather/WeatherTypes.h>

#include <cstdint>

namespace Draoi {
namespace HexWorld {
namespace Weather {

enum class CycleShape       : uint8_t { Sine, Keyframe };                          // JSON "SINE" / "KEYFRAME"
enum class CyclePatternType : uint8_t { Global, Latitude, CoastInland, Regions };

static const uint32_t kMaxClimateCycles      = 16;
static const uint32_t kMaxCycleKeyframes     = 64;
static const uint32_t kMinCycleKeyframes     = 2;
static const uint32_t kMaxCycleRegionIds     = 64;
static const uint32_t kMaxCycleIdLength      = 31;

struct CycleKeyframe  { float u = 0.0f; float value = 0.0f; };
struct CycleAmplitude { float temperature = 0.0f; float evaporation = 0.0f; float windLatitudeShift = 0.0f; };

struct CyclePattern
{
    CyclePatternType type = CyclePatternType::Global;
    float a = 1.0f;   // latitude: weight_at_equator; coast_inland: coast; regions: weight
    float b = 1.0f;   // latitude: weight_at_pole;    coast_inland: inland; regions: unused (outside weight is 0)
    Dia::Core::Containers::DynamicArrayC<uint16_t, kMaxCycleRegionIds> regionIds;   // regions only
};

struct ClimateCycleDef
{
    Dia::Core::StringCRC id;
    char                 idText[32] = { 0 };
    bool                 enabled = true;
    uint32_t             periodDays = 0;
    uint32_t             phaseDays = 0;           // 0 = start at the warm point
    bool                 hasPinned = false;
    uint32_t             pinnedPhaseDays = 0;
    CycleShape           shape = CycleShape::Sine;
    Dia::Core::Containers::DynamicArrayC<CycleKeyframe, kMaxCycleKeyframes> keyframes;   // Keyframe only
    CycleAmplitude       amplitude;
    CyclePattern         pattern;
};

struct ClimateCycleSet
{
    Dia::Core::Containers::DynamicArrayC<ClimateCycleDef, kMaxClimateCycles> cycles;     // at most 16
};

// Wave and phase maths (pure). Phase u in [0,1): integer position first, one divide.
double PhaseAt(const ClimateCycleDef& def, uint64_t day);
double WaveAtPhase(const ClimateCycleDef& def, double u);   // SINE cos(2*pi*u); KEYFRAME piecewise linear
double WaveAt(const ClimateCycleDef& def, uint64_t day);

// ---- Runtime (Feature 8): pattern weights, Evaluate, mutators ----

struct ClimateStartSpec;   // ClimateCycleFile.h

// The mutable per-cycle state: what a save records and RestorePhaseState puts back.
struct ClimatePhaseState
{
    Dia::Core::StringCRC id;
    bool                 enabled = true;
    uint32_t             phaseDays = 0;
    bool                 pinned = false;
    uint32_t             pinnedPhaseDays = 0;
};

// Per-cell offsets: tempOffset in [-0.3, 0.3], evapMultiplier in [0.25, 2.0], windShift in [-0.25, 0.25].
class ClimateCycles
{
public:
    // Copies the set, applies the start spec, and computes per-cell pattern weights once. False (and nothing changes,
    // a warning is logged naming the offending id) when the terrain is inconsistent, a REGIONS cycle has no regionOfCell
    // (or one of the wrong size), or lists a region id absent from regionOfCell.
    // COAST_INLAND weight = coast + (inland - coast) * clamp(d / 6, 0, 1), d = step distance to the nearest water
    // source (unreached cells get inland).
    bool Initialise(const ClimateCycleSet& set, const WeatherTerrain& terrain, const ClimateStartSpec& start,
                    uint64_t worldSeed, const Dia::Core::Containers::DynamicArray<uint16_t>* regionOfCell = nullptr);

    uint32_t GetCycleCount() const { return mSet.cycles.Size(); }
    uint32_t GetCellCount() const  { return mCellCount; }

    double WaveAt(uint32_t cycleIndex, uint64_t day) const;
    double PhaseAt(uint32_t cycleIndex, uint64_t day) const;

    // `out` is sized by the caller (ClimateOffsets::Resize(GetCellCount())). Allocates nothing. With no enabled cycle,
    // out.active is false and the arrays are not written.
    void Evaluate(uint64_t day, ClimateOffsets& out) const;

    // 0 (warmest) .. 1 (coldest) for hydrology spin-up: (Tmax - T) / (Tmax - Tmin) over the enabled cycles' temperature
    // terms (pins honoured, Evaluate clamps not applied). 0 when Tmax == Tmin or the cell is out of range.
    float Coldness(uint32_t cell, uint64_t day) const;

    // Mutators: false (a warning logged, warning counter bumped) on an unknown id.
    bool SetEnabled(Dia::Core::StringCRC id, bool enabled);
    bool Pin(Dia::Core::StringCRC id, uint32_t pinnedPhaseDays);
    bool Unpin(Dia::Core::StringCRC id);
    void DisableAll();

    ClimatePhaseState GetPhaseState(uint32_t cycleIndex) const;   // by value (state lives in the cycle defs)
    void RestorePhaseState(const ClimatePhaseState& state);   // unknown id: ignored (warning counter bumped)

    // Per-cell weights of a cycle; nullptr for a GLOBAL cycle (weight 1, nothing stored) or an out-of-range index.
    const float* CellWeights(uint32_t cycleIndex) const;

    // Read-only def accessors for the debug report; out-of-range index gives 0 / "" / zero amplitude.
    uint32_t       GetPeriodDays(uint32_t cycleIndex) const;
    const char*    GetIdText(uint32_t cycleIndex) const;
    CycleAmplitude GetAmplitude(uint32_t cycleIndex) const;

    uint32_t    GetWarningCount() const { return mWarningCount; }
    const char* GetLastError() const    { return mLastError; }

private:
    int  IndexOf(Dia::Core::StringCRC id) const;
    void Warn(const char* what, Dia::Core::StringCRC id);

    ClimateCycleSet mSet;
    uint32_t        mCellCount = 0;
    // Per cycle: offset of its weights in mWeights, or kNoWeights for GLOBAL.
    Dia::Core::Containers::DynamicArrayC<uint32_t, kMaxClimateCycles> mWeightOffset;
    Dia::Core::Containers::DynamicArray<float> mWeights;
    uint32_t mWarningCount = 0;
    char     mLastError[160] = { 0 };
};

// ---- Debug report (cow.weather.info what:cycles), pure ----

// Per-cycle contributions are amplitude * weight(cell) * wave (weight 1 when no cell is chosen); 0 when disabled.
struct CycleReportRow
{
    Dia::Core::StringCRC id;
    char                 idText[32] = { 0 };
    bool                 enabled = false;
    bool                 pinned = false;
    uint32_t             periodDays = 0;
    double               u = 0.0;
    double               wave = 0.0;
    float                temperature = 0.0f;
    float                evaporation = 0.0f;
    float                windLatitudeShift = 0.0f;
};

struct CycleReport
{
    Dia::Core::Containers::DynamicArrayC<CycleReportRow, kMaxClimateCycles> rows;
    float totalTemperature = 0.0f;        // sums over enabled cycles, unclamped
    float totalEvaporation = 0.0f;
    float totalWindLatitudeShift = 0.0f;
    float coldness = 0.0f;                // ClimateCycles::Coldness(cell, day); 0 with no cell
    bool  hasCell = false;
};

// cell -1 (or out of range) = no cell: global contributions, coldness 0, hasCell false. Never mutates `cycles`.
CycleReport BuildCycleReport(const ClimateCycles& cycles, uint64_t day, int64_t cell);

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
