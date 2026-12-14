// A5 hydrology data types: per-cell and per-basin state, terrain input, saved-field lists.
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology (Feature 1)
#pragma once

#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DraoiHexWorld/CellVocabulary.h>
#include <DraoiHexWorld/HexWorldSaveCodec.h>

#include <cstdint>

namespace Draoi {
namespace HexWorld {
namespace Hydrology {

enum class Passability : uint8_t { Dry, Wet, Fordable, Deep, Frozen };
enum class RiverState  : uint8_t { Dry, Low, Normal, Flood, Frozen };
// What a cell is part of among the working basins: a lake footprint, a real dry basin footprint, or neither.
enum class BasinKind   : uint8_t { None = 0, Lake = 1, Dry = 2 };

// Structure-of-arrays hydrology state, one entry per cell.
struct HydrologyFields
{
    Dia::Core::Containers::DynamicArray<float> surfaceWater, soilMoisture, groundWater, riverStore, riverFlow, meanFlow,
                                               ice, glacier;                       // saved
    Dia::Core::Containers::DynamicArray<float> openWater;                          // derived [0, 1], not saved
    Dia::Core::Containers::DynamicArray<uint16_t> inundatedWeeks, exposedWeeks, snowYears, lowFlowWeeks, glacierWeeks,
                                                  glacierFreeWeeks;                // saved
    Dia::Core::Containers::DynamicArray<uint8_t> glacierEligible, flooded;         // saved
    Dia::Core::Containers::DynamicArray<uint8_t> passability;                      // derived (Passability), not saved

    // Fully replaces every array with n zeros (a smaller second Resize leaves no stale values).
    void Resize(uint32_t n);
    uint32_t CellCount() const { return surfaceWater.Size(); }
};

// One entry per working basin.
struct BasinState
{
    Dia::Core::Containers::DynamicArray<float> volume, iceFraction;   // saved; iceFraction in [0, 1]
    Dia::Core::Containers::DynamicArray<float> level;                 // derived, not saved

    void Resize(uint32_t basinCount);
};

struct BasinRecord
{
    uint32_t firstCell = 0, cellCount = 0;
    float    spillHeight = 0.0f;
    uint32_t spillCell = 0;
    uint8_t  isLake = 0;
};

// Copied at Initialise. Read-only afterwards.
struct HydrologyTerrain
{
    uint16_t width = 0, height = 0;
    Dia::Core::Containers::DynamicArray<float>     elevation;       // lake surface on lakes
    Dia::Core::Containers::DynamicArray<float>     bedElevation;    // == elevation off-lake
    Dia::Core::Containers::DynamicArray<uint8_t>   flowDirection;   // 0..5, 6 = sink
    Dia::Core::Containers::DynamicArray<uint8_t>   waterSource;     // opaque id
    Dia::Core::Containers::DynamicArray<uint8_t>   isRiver, isProtected;
    Dia::Core::Containers::DynamicArray<float>     flowAccumulation; // World Generation drainage accumulation; init weight only (river seed)
    Dia::Core::Containers::DynamicArray<uint8_t>   terrainType;     // opaque id
    Dia::Core::Containers::DynamicArray<float>     soilDepthMult;
    Dia::Core::Containers::DynamicArray<BiomeIndex> biome;
    Dia::Core::Containers::DynamicArray<uint32_t>  basinCells;      // concatenated, per BasinRecord
    Dia::Core::Containers::DynamicArray<BasinRecord> basins;
    bool basinsFromLakesOnly = false;

    // True when every per-cell array has width*height entries, the cell count is non-zero, and every basin's range
    // lies inside basinCells.
    bool IsConsistent() const;
};

struct SavedFieldInfo
{
    const char* name;
    SavedKind   kind;
    SavedScope  scope;
};

static constexpr uint32_t kSavedCellFieldCount  = 16;
static constexpr uint32_t kSavedBasinFieldCount = 2;

static constexpr SavedFieldInfo kSavedCellFields[kSavedCellFieldCount] = {
    { "surface_water",      SavedKind::F32, SavedScope::PerCell },
    { "soil_moisture",      SavedKind::F32, SavedScope::PerCell },
    { "ground_water",       SavedKind::F32, SavedScope::PerCell },
    { "river_store",        SavedKind::F32, SavedScope::PerCell },
    { "river_flow",         SavedKind::F32, SavedScope::PerCell },
    { "mean_flow",          SavedKind::F32, SavedScope::PerCell },
    { "ice",                SavedKind::F32, SavedScope::PerCell },
    { "glacier",            SavedKind::F32, SavedScope::PerCell },
    { "inundated_weeks",    SavedKind::U16, SavedScope::PerCell },
    { "exposed_weeks",      SavedKind::U16, SavedScope::PerCell },
    { "snow_years",         SavedKind::U16, SavedScope::PerCell },
    { "low_flow_weeks",     SavedKind::U16, SavedScope::PerCell },
    { "glacier_weeks",      SavedKind::U16, SavedScope::PerCell },
    { "glacier_free_weeks", SavedKind::U16, SavedScope::PerCell },
    { "glacier_eligible",   SavedKind::U8,  SavedScope::PerCell },
    { "flooded",            SavedKind::U8,  SavedScope::PerCell },
};

static constexpr SavedFieldInfo kSavedBasinFields[kSavedBasinFieldCount] = {
    { "volume",       SavedKind::F32, SavedScope::PerBasin },
    { "ice_fraction", SavedKind::F32, SavedScope::PerBasin },
};

} // namespace Hydrology
} // namespace HexWorld
} // namespace Draoi
