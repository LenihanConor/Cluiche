// A5 Hydrology-Debug task 16: reply builders for `cow.hydro.state`, `cow.hydro.basins` and `cow.hydro.find`.
// Spec: hydrology-debug.md "Commands", AC 22 to 25 (live-record half). Pure over a const HydrologySimulation (committed
// state), the parsed typed command and plain caller inputs; returns the reply object. The handlers (task 24) call these.
// Success replies carry "success": true. Errors are { "success": false, "error": "<field>: <why>", "field": "<field>" }.
// Replies stay under kHydroReplyBudgetBytes (the sim-hosted payload cap is 16384).
#pragma once

#include <DiaCore/Json/external/json/json.h>
#include <DraoiHexWorldHydrology/HydrologyParameters.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>

#include <World/Hydrology/Debug/HydrologyCommand.h>
#include <World/Hydrology/Debug/LakeRecordTracker.h>

#include <cstdint>

namespace CoW {
namespace Hydrology {

// Byte budget for a paged reply body (kSimPayloadBytes 16384 minus headroom for the envelope).
constexpr uint32_t kHydroReplyBudgetBytes = 12 * 1024;

// { "success": false, "error": "<field>: <message>", "field": "<field>" }
Json::Value HydroQueryError(const char* field, const char* message);

// Caller-supplied facts the simulation does not know.
struct HydroStateInputs
{
    const char* inputSource = "fixed";        // "weather" or "fixed"
    const char* parameterSource = "fallback"; // "file" or "fallback"
};

// state. Without a cell: { success, week, cellCount, basinCount, droppedBasins, basinsFromLakesOnly, inputSource,
//   parameterSource, error, largestTreeNodes, floodedCells, deepCells, glacierCells,
//   water: { surface, soil, ground, riverStore, ice, glacier, basins, storage },
//   flows: { in, seaOut, etOut, drawOut, drawUnmet, basinEvapOut, fixedLakeMakeup } }.
// With a cell: { success, cell, passability (enum value), passabilityReason (text), rows: [ { label, text } ] } (the
//   ExplainHydroCell rows, at most 64).
Json::Value BuildStateReply(const Draoi::HexWorld::Hydrology::HydrologySimulation& sim,
                            const Draoi::HexWorld::Hydrology::HydrologyParameters& params, const HydrologyCommand& cmd,
                            const HydroStateInputs& inputs);

// basins. Without an id: { success, count, from, basins: [ { id, level, volume, capacity, percentOfSpill, spillCell,
//   isLake, inundatedCells } ], next?: { "from": N } } paged by cmd.cursor, cmd.limit and `byteBudget` (at least one
//   basin per page). `next` is present only when more basins remain.
// With an id: { success, basin: { the fields above plus iceFraction, footprintCells, spillHeight, lowestBed, pitCell } }.
Json::Value BuildBasinsReply(const Draoi::HexWorld::Hydrology::HydrologySimulation& sim,
                             const Draoi::HexWorld::Hydrology::HydrologyParameters& params, const HydrologyCommand& cmd,
                             uint32_t byteBudget = kHydroReplyBudgetBytes);

// Inputs for `find` that the committed state does not carry.
struct HydroFindInputs
{
    const LakeRecordTracker* records = nullptr;  // live tracker (records)
    uint32_t floodMinSize = 1;                   // flooded sets smaller than this are not listed
    uint32_t dryMinCells = 1;                    // `dry_min_cells`
    const uint32_t* regionOf = nullptr;          // optional per-cell region id for dry_rivers (0 when null)
};

// find. Every reply: { success, kind, count (total found), <list>, truncated?: true, limit }.
//   floods:     floods: [ { size, anchor, peakRatio } ]   (connected flooded sets, largest first, ties lowest anchor)
//   dry_rivers: dryRivers: [ { size, anchor, region } ]
//   records:    records: [ { basin, high, low } ]   (the tracker's live records; basins without one are omitted)
//   deep:       deep: [ { cell, basin, depth } ]   (cells with Passability::Deep, ascending cell; basin -1 outside one)
Json::Value BuildFindReply(const Draoi::HexWorld::Hydrology::HydrologySimulation& sim,
                           const Draoi::HexWorld::Hydrology::HydrologyParameters& params, const HydrologyCommand& cmd,
                           const HydroFindInputs& inputs);

}  // namespace Hydrology
}  // namespace CoW
