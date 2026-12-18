// A5 hydrology debug (Feature 5, task 28): everything the debug card shows, as plain values. Built on SimPU by the module at each
// applied commit (a VALUE COPY, no cross-thread reads) and handed to the debug domain, which renders only from it (task 29).
// Present in every configuration (not DIA_DEBUG): the module builds it whenever a sink is set. There is deliberately no overlay
// toggle field and no step_ms field (AC 28): the stage base owns cow.hydro.step_ms and the hex overlays toggle in the viewer.
// Spec: hydrology-debug.md (card section, AC 28, AC 42).
#pragma once

#include <World/Hydrology/Debug/WaterByStore.h>

#include <cstdint>
#include <string>
#include <vector>

namespace Draoi::HexWorld::Hydrology { class HydrologySimulation; struct HydrologyParameters; }

namespace CoW::Hydrology {

class HydrologyStage;

// History events emitted since the world was announced (reset with the world).
struct HydrologyEventCounts
{
    uint32_t floodStart = 0, floodEnd = 0, riverDry = 0, lakeRecord = 0, freezeUp = 0;
    uint32_t Total() const { return floodStart + floodEnd + riverDry + lakeRecord + freezeUp; }
};

// One parameter row of the card's parameters panel.
struct HydrologyParamRow
{
    std::string key;              // the sidecar's dotted key, e.g. "basin.depth_scale"
    float stored = 0.0f;          // the value in the live parameter file
    float minimum = 0.0f;         // the sidecar's range
    float maximum = 0.0f;
    bool  initOnly = false;       // read once at Initialise: a change is stored and waits for the next world
    bool  inUseKnown = false;     // init-only rows only: a sim exists, so `inUse` is what it was initialised with
    float inUse = 0.0f;           // the value the running sim lives with (init-only rows; equals `stored` when unknown)
    bool  pendingUntilNextWorld = false;   // init-only, inUseKnown, and stored != inUse (AC 42); never true for other rows
};

struct HydrologyDebugStats
{
    // Flow and store numbers of the latest applied week.
    bool          committed = false;     // a committed week exists (false: the card waits for the world)
    uint64_t      week = 0;
    WaterByStore  water;                 // water by store, flows, balance error (water.error), largest tree (water.largestTreeNodes*)

    // The Succession counters row is omitted: the Succession module does not exist yet.
    bool          successionKnown = false;

    // Presets (Feature 6). Empty until it exists; forced wet/dry year buttons render only when available.
    std::string              presetName;               // empty: none active
    std::vector<std::string> presetNames;
    bool                     forcedYearPresetsAvailable = false;

    // Parameters panel: every scalar parameter of the sidecar (per-biome table columns are not listed).
    bool                           paramsLoaded = false;
    std::vector<HydrologyParamRow> params;
    uint32_t                       pendingInitOnlyCount = 0;   // rows with pendingUntilNextWorld

    // Sources, health, counts.
    std::string   inputSource = "fixed";       // "weather" or "fixed"
    bool          inputKnown = false;          // a step has been applied: the two means below are real
    float         meanWater = 0.0f;
    float         meanTemperature = 0.0f;
    std::string   parameterSource = "none";    // "file" when the sidecar is loaded
    std::string   healthText;                  // empty when healthy; else the Degraded/Failing cause
    bool          degraded = false;
    bool          failing = false;
    bool          commandsRegistered = false;
    HydrologyEventCounts events;               // this world
};

// The value of the init-only key `key` in `p` (the parameters a sim was initialised with); false for a key that is not one of
// the init-only parameters the struct carries.
bool InitOnlyValueOf(const char* key, const Draoi::HexWorld::Hydrology::HydrologyParameters& p, float& value);

// Builds one row. An init-only row is pending only when the in-use value is known and differs from the stored one.
HydrologyParamRow MakeParamRow(const char* key, float stored, float minimum, float maximum, bool initOnly, bool inUseKnown,
                               float inUse);

// Builds the stats value from the stage's pieces. `sim` is the just-committed sim (null: no committed week, e.g. at world announce
// or stop) and `week` its committed week. SimPU only.
HydrologyDebugStats BuildHydrologyDebugStats(HydrologyStage& stage, const Draoi::HexWorld::Hydrology::HydrologySimulation* sim,
                                             uint64_t week, const HydrologyEventCounts& events, bool commandsRegistered);

} // namespace CoW::Hydrology
