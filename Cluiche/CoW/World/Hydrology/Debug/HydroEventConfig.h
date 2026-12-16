// Hydrology debug: history-event thresholds, overlay config validation and the per-week event cap (pure).
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-debug.md (History, AC 6, 16, 40).
// Thresholds are provisional config (.diaapp `hydro_events` and `hydro_overlay` blocks), not code constants in the
// detectors. The physics-owned values (river.low_flow_fraction, flood.min_flow, freeze.ice_crossing_min) belong to the
// ParameterFile and are passed in when the per-detector configs are built.
#pragma once

#include <World/Hydrology/Debug/DryRiverDetector.h>
#include <World/Hydrology/Debug/FloodEpisodeDetector.h>
#include <World/Hydrology/Debug/FreezeUpDetector.h>
#include <World/Hydrology/Debug/LakeRecordTracker.h>

#include <DiaCore/Json/external/json/json.h>
#include <DiaCore/Strings/String256.h>
#include <DiaCore/Strings/String64.h>

#include <cstdint>

namespace CoW {
namespace Hydrology {

struct HydroConfigError
{
    Dia::Core::Containers::String64  key;
    Dia::Core::Containers::String256 message;

    void Set(const char* k, const char* m) { key.SetText(k); message.SetText(m); }
    bool IsSet() const { return !key.IsEmpty(); }
};

// The `hydro_events` block. Keys: flood_min_cells, dry_min_cells, record_margin, record_warmup_weeks,
// freeze_up_fraction, balance_tolerance.
struct HydroEventConfig
{
    uint32_t floodMinCells = 3;        // `flood_min_cells`, 1 to 1,000,000
    uint32_t dryMinCells = 3;          // `dry_min_cells`, 1 to 1,000,000
    float    recordMargin = 0.05f;     // `record_margin`, finite and >= 0 (level units)
    uint32_t recordWarmupWeeks = 4;    // `record_warmup_weeks`, 0 to 520
    float    freezeUpFraction = 0.5f;  // `freeze_up_fraction`, in (0, 1]
    // `balance_tolerance`, finite and > 0: relative weekly water-balance tolerance. A week is over tolerance when
    // |error| > balanceTolerance * max(in, out, 1) (spec Instrumentation: Feature 2's weekly tolerance; Feature 2 exports no
    // constant, so 1e-4 is this feature's provisional default).
    float    balanceTolerance = 1e-4f;

    FloodEpisodeConfig FloodConfig() const;
    DryRiverConfig     DryConfig(float lowFlowFraction, float floodMinFlow) const;
    LakeRecordConfig   LakeConfig() const;
    FreezeUpConfig     FreezeConfig(float iceCrossingMin, float floodMinFlow) const;
};

// Reads the `hydro_events` block. Missing keys keep defaults; a null block is valid defaults. On any invalid key
// returns false, names the key in `err` and leaves `out` at the DEFAULTS. Non-numeric, non-integral (integer keys),
// NaN, infinite and out-of-range values are rejected.
bool ValidateHydroEventConfig(const Json::Value& block, HydroEventConfig& out, HydroConfigError& err);

// The `hydro_overlay` block: sub-blocks `inundation`, `basin_fullness`, `flow_arrows`.
struct HydroOverlayConfig
{
    static constexpr uint32_t kMaxPrimitivesCeiling = 20000;

    struct Inundation
    {
        uint32_t maxPrimitives = 4000;                 // `max_primitives`, 1 to kMaxPrimitivesCeiling
    };
    struct BasinFullness
    {
        uint32_t maxPrimitives = 4000;
        Dia::Core::Containers::String64 ramp;          // `ramp`: sidecar ramp id, 1 to 63 chars
        BasinFullness() { ramp.SetText("basin_fullness"); }
    };
    struct FlowArrows
    {
        uint32_t maxPrimitives = 4000;
        Dia::Core::Containers::String64 ramp;          // `ramp`: sidecar ramp id, 1 to 63 chars
        float scale = 1.0f;                            // `scale`: finite and > 0
        float threshold = 0.05f;                       // `threshold`: finite and >= 0; riverFlow below it is skipped
        FlowArrows() { ramp.SetText("river_flow"); }
    };

    Inundation    inundation;
    BasinFullness basinFullness;
    FlowArrows    flowArrows;
};

// Error keys are dotted ("flow_arrows.scale"). Same contract as ValidateHydroEventConfig (defaults on rejection).
bool ValidateHydroOverlayConfig(const Json::Value& block, HydroOverlayConfig& out, HydroConfigError& err);

// Per-type weekly cap (AC 16).
constexpr uint32_t kMaxEventsPerTypePerWeek = 4;

struct EventCapResult
{
    uint32_t kept[kMaxEventsPerTypePerWeek] = {};  // input indices, largest first, ties by lowest index
    uint32_t keptCount = 0;
    uint32_t dropped = 0;                          // count - keptCount (feeds cow.hydro.events_dropped)
};

// `sizes[i]` is the ranking key of event i (cell count for floods and dry rivers; for events without a size the caller
// supplies its own, e.g. |level - previous| for lake records). NaN ranks last. Keeps at most
// kMaxEventsPerTypePerWeek.
EventCapResult ApplyEventCaps(const float* sizes, uint32_t count);

}  // namespace Hydrology
}  // namespace CoW
