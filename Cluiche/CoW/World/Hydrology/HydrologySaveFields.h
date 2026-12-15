// Hydrology save: the saved field table and the record codec. The field list is the Draoi one
// (kSavedCellFields / kSavedBasinFields), so a field added there is covered here; ranges come from the
// `draoi.hydro_state` sidecar entries, never from code. The array writer, Validate and the header are the Draoi
// kit's (HexWorldSaveCodec.h) and are called, not copied.
#pragma once

#include <stdint.h>

#include <string>

#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DiaCore/Json/external/json/json.h>
#include <DraoiHexWorld/BiomeRegistry.h>
#include <DraoiHexWorld/HexWorldSaveCodec.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <DraoiHexWorldHydrology/HydrologyTypes.h>
#include <Shared/WorldSimNames.h>
#include <World/WorldStep/WorldSimSaveCodec.h>

namespace CoW {
namespace Hydrology {

// Cell fields first (kSavedCellFields order), then basin fields (kSavedBasinFields order).
constexpr uint32_t kHydrologySaveFieldCount =
    Draoi::HexWorld::Hydrology::kSavedCellFieldCount + Draoi::HexWorld::Hydrology::kSavedBasinFieldCount;

// The decl table, built once from the Draoi lists. Index i matches index i of the resolved SavedField array.
const WorldStep::FieldDecl* HydrologySaveFieldDecls();

// Fills out[0..count) from the sidecar schema (ValueSchemaRegistry or ValueSchemaService). false + err naming the
// first field with no entry (or no min/max).
template <class TSchema>
bool ResolveHydrologySaveFields(const TSchema& schema, Draoi::HexWorld::SavedField (&out)[kHydrologySaveFieldCount],
                                Draoi::HexWorld::SaveError& err)
{
    return WorldStep::ResolveSavedFields(schema, World::kHydro, HydrologySaveFieldDecls(), kHydrologySaveFieldCount,
                                         out, err);
}

// Most basins a saved record may declare. Cells are capped by the kit (kMaxSaveCells).
constexpr uint32_t kHydrologyMaxBasins = 4096;

// WorldGenerationModule::GetWorldContentHash() text (exactly 16 hex digits) as the header's world_hash. 0 = absent: an empty
// or malformed text parses to 0, so a bad hash skips the comparison rather than failing the load.
uint64_t ParseWorldContentHash(const std::string& text);

// The record spec the kit validates against: the resolved fields, basin cap kHydrologyMaxBasins, hasBiome true. `fields` must outlive the returned spec.
WorldStep::RecordSpec HydrologySaveRecordSpec(const Draoi::HexWorld::SavedField (&fields)[kHydrologySaveFieldCount]);

// A decoded hydrology record (what DecodeRecord produces; the participant hands it to RestoreCommitted).
struct HydrologyRecord
{
    bool                                                      ready = false;   // false for a ready:false record
    uint64_t                                                  week = 0;        // WeekOf(step_day)
    uint64_t                                                  paramsHash = 0;
    uint64_t                                                  worldHash = 0;   // 0 = absent
    uint32_t                                                  width = 0;
    uint32_t                                                  height = 0;
    Draoi::HexWorld::Hydrology::HydrologyFields               fields;          // saved arrays filled; derived zero
    Draoi::HexWorld::Hydrology::BasinState                    basins;          // volume, iceFraction filled
    Dia::Core::Containers::DynamicArray<Draoi::HexWorld::BiomeIndex> biomes;   // remapped into the supplied registry
};

// Writes the whole record into `out`: ready:false only for an uninitialised sim; otherwise the kit header
// (step_day = committed week * kDaysPerWeek, basin_count = working basins), every saved array and the biome
// palette + cells (sim.Terrain().biome under `registry`). Returns false with `out` untouched (and an Error logged) when the cell count or basin count is over its cap, or step_day would not
// fit the int32 the kit writes.
bool EncodeRecord(const Draoi::HexWorld::Hydrology::HydrologySimulation& sim, uint64_t paramsHash, uint64_t worldHash,
                  const Draoi::HexWorld::BiomeRegistry& registry, Json::Value& out);

// Validates `root` against `spec` (kit Validate), reads the arrays and remaps the biome palette into `registry`
// (unknown id -> fallback with one kit Warning per id). A ready:false record succeeds with out.ready false. On failure
// returns false with `err` naming the field and `out` reset to empty.
bool DecodeRecord(const Json::Value& root, const WorldStep::RecordSpec& spec,
                  const Draoi::HexWorld::BiomeRegistry& registry, HydrologyRecord& out,
                  Draoi::HexWorld::SaveError& err);

// A decoded pending blob (the in-flight step's working set). valid false = {pending_version, valid:false} and nothing else.
// No biome: the hydrology biome is committed state, not part of a pending step.
struct HydrologyPending
{
    bool                                                valid = false;
    uint32_t                                            stepDay = 0;
    Draoi::HexWorld::Hydrology::HydrologyFields         fields;   // saved arrays filled
    Draoi::HexWorld::Hydrology::BasinState              basins;   // volume, iceFraction filled
    Draoi::HexWorld::Hydrology::WaterTotals             totals;
};

// Pending blob, after the kit's WritePendingHeader: the 16 cell arrays of sim.WorkingFields(), the 2 basin arrays of
// sim.GetWorkingBasinState() and a `totals` object (sim.GetWorkingTotals(): doubles as doubles, counters as integers).
// The doubles reach 17 digits when the kit's Serialize writes the text.
void WritePendingFields(Json::Value& blob, const Draoi::HexWorld::Hydrology::HydrologySimulation& sim);

// Validates `blob` (kit ValidatePendingBlob against its committed record; a valid:false blob needs none), then reads it.
// valid:false succeeds with out.valid false and nothing else read. On failure returns false with `err` naming the
// field and `out` reset to empty. A valid blob needs step_day (kit), a finite `totals` object and exact counters.
bool DecodePending(const Json::Value& blob, const Json::Value* committed, const WorldStep::RecordSpec& spec,
                   HydrologyPending& out, Draoi::HexWorld::SaveError& err);

// The part of a valid pending blob the kit's validation does not know: the `totals` object (finite doubles, unsigned
// counters). Reads nothing into the sim. valid:false blobs pass; a blob without `valid` true is not this function's concern.
bool ValidatePendingTotals(const Json::Value& blob, Draoi::HexWorld::SaveError& err);

} // namespace Hydrology
} // namespace CoW
