// A5 Hydrology-Debug task 15: ExplainHydroCell. Pure explainer of one cell of a committed hydrology state: typed values
// plus a flat list of (label, text) rows (no JSON, no view-builder dependency; task 22 adapts the rows into the view's
// CellDetailBuilder). Calls the pipeline's own helpers (ReleaseRate, BasinCurve, DerivePassability, IsInundated); the
// only rule restated here is the flood threshold (pass 8 keeps it in a lambda), and the passability REASON, which mirrors
// DerivePassability's branch order and is tested against it. Reads committed state only; changes nothing.
// Spec: hydrology-debug.md "Per-cell detail rows", AC 7, AC 8 (pure half).
#pragma once

#include <DraoiHexWorld/CellVocabulary.h>
#include <DraoiHexWorldHydrology/HydrologyParameters.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <DraoiHexWorldHydrology/HydrologyTypes.h>

#include <cstdint>

namespace CoW::Hydrology {

// The view's per-cell row cap (CellDetailBuilder).
constexpr uint32_t kMaxExplainRows = 64;
constexpr uint32_t kNoBasinId = 0xFFFFFFFFu;

// Why a cell has the passability it has (first match wins, same order as DerivePassability).
enum class PassabilityReason : uint8_t
{
    Dry,                  // not inundated, not flooded
    Wet,                  // flooded flag set
    FrozenLake,           // inundated and basin iceFraction >= freeze.ice_crossing_min
    FrozenRiver,          // river cell with ice >= freeze.ice_crossing_min
    FordableShallow,      // inundated, depth <= basin.ford_depth
    FordableCrossingCap,  // inundated, would be Deep, capped to Fordable because the cell is protected
    Deep,                 // inundated, depth > basin.ford_depth
    DeepLakesOnly,        // lakes-only world: every inundated unprotected cell is Deep
};

struct ExplainRow
{
    char label[32] = {};
    char text[96] = {};
};

struct HydroCellExplanation
{
    bool valid = false;   // false for an out-of-range cell or an uninitialised simulation (no rows)

    // Committed values.
    float surfaceWater = 0, soilMoisture = 0, groundWater = 0, riverStore = 0, riverFlow = 0, meanFlow = 0, ice = 0, glacier = 0;

    // Static / derived.
    bool     isRiver = false, isProtected = false;
    float    releaseRate = 0.0f;          // ReleaseRate(params, isRiver, drop)
    float    drop = 0.0f;                 // elevation[cell] - elevation[downstream], >= 0; 0 at a terminal
    uint32_t downstream = 0xFFFFFFFFu;
    float    soilCapacity = 0.0f;         // biome-map soil_capacity for the cell's biome
    float    soilDepthMult = 0.0f;        // terrain soil_depth_mult for the cell
    float    effectiveSoilCapacity = 0.0f;  // soilCapacity * soilDepthMult

    // Flood threshold (river cells only): bankfull_factor * max(meanFlow, min_flow), and riverFlow / threshold.
    bool  hasFloodRatio = false;
    float floodThreshold = 0.0f;
    float floodRatio = 0.0f;

    // Basin (only when the cell is in a working basin).
    bool     inBasin = false;
    uint32_t basinId = kNoBasinId;        // working-basin index
    bool     basinIsLake = false;
    float    basinLevel = 0.0f, basinVolume = 0.0f, basinCapacity = 0.0f, basinIceFraction = 0.0f;
    float    percentOfSpill = 0.0f;       // 100 * volume / capacity, 0 when capacity is 0
    uint32_t spillCell = 0;
    bool     inundated = false;
    float    basinDepth = 0.0f;           // (level - bed) * basin.depth_scale at this cell, 0 when not inundated

    Draoi::HexWorld::Hydrology::Passability passability = Draoi::HexWorld::Hydrology::Passability::Dry;
    PassabilityReason passabilityReason = PassabilityReason::Dry;

    uint32_t   rowCount = 0;
    ExplainRow rows[kMaxExplainRows];
};

// Appends one row; returns false (and adds nothing) once kMaxExplainRows rows exist. Truncation is therefore
// deterministic: the first 64 rows in emission order are kept.
bool AppendExplainRow(HydroCellExplanation& out, const char* label, const char* text);

// Explains `cell` of `sim`'s committed state under `params` (the effective parameter set; flood, routing and basin.*
// values are read from it, so pass the set the sim is running with). Returns valid == false with no rows when the
// simulation is not initialised or `cell` is out of range.
HydroCellExplanation ExplainHydroCell(const Draoi::HexWorld::Hydrology::HydrologySimulation& sim,
                                      const Draoi::HexWorld::Hydrology::HydrologyParameters& params, uint32_t cell);

const char* PassabilityReasonText(PassabilityReason reason);

} // namespace CoW::Hydrology
