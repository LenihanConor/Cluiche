// A5 hydrology presets: the data model of a scripted-water-input scenario file and its strict loader.
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-presets-and-regression.md ("Preset format")
//
// Loading is pure: it touches no HydrologySimulation. Selectors are the kit's CellSelectorSet blocks.
#pragma once

#include <DiaCore/Json/external/json/json.h>
#include <DiaCore/Strings/String128.h>
#include <DiaCore/Strings/String256.h>
#include <DiaCore/Strings/String64.h>
#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DraoiHexWorld/CellSelector.h>

#include <cstdint>
#include <utility>

namespace Draoi {
namespace HexWorld {

class WorldCellFields;

namespace Hydrology {

constexpr const char* kHydrologyPresetFormat = "draoi.hydro_preset";
constexpr int32_t     kHydrologyPresetVersion = 1;

constexpr uint32_t kMaxPresetFills = 16;
constexpr uint32_t kMaxPresetPhases = 16;
constexpr uint32_t kMaxPresetWeeks = 5200;
constexpr uint32_t kMaxInputWhere = 8;   // `where` entries per phase input

// Start-state fields a fill can set. Fraction fills are valid for SoilMoisture and GroundWater only.
enum class HydroFillField : uint8_t { SoilMoisture, GroundWater, SurfaceWater, Glacier, Ice };
constexpr uint32_t kHydroFillFieldCount = 5;

// JSON name of a fill field ("soilMoisture", ...).
const char* HydroFillFieldName(HydroFillField field);

// Sets `field` on the cells of `selector` (an index into HydrologyPreset::selectors; 0 is "all").
struct PresetFill
{
    HydroFillField                  field = HydroFillField::SoilMoisture;
    bool                            isFraction = false;   // value is a fraction of biome capacity (soil / ground only)
    float                           value = 0.0f;
    uint32_t                        selector = 0;
    Dia::Core::Containers::String64 selectorName;
};

// Sets selected basins to `fraction` of their spill volume.
struct PresetBasinFill
{
    uint32_t                        selector = 0;
    Dia::Core::Containers::String64 selectorName;
    float                           fraction = 0.0f;
};

struct PresetWhere
{
    uint32_t                        selector = 0;
    Dia::Core::Containers::String64 selectorName;
    float                           value = 0.0f;
};

// One scripted input: { base, where: [{selector, value}] (later wins), optional seasonAmplitude }.
struct PhaseInput
{
    bool         present = false;
    float        base = 0.0f;
    PresetWhere  where[kMaxInputWhere];
    uint32_t     whereCount = 0;
    bool         hasSeasonAmplitude = false;   // temperature and waterToGround only
    float        seasonAmplitude = 0.0f;
};

// A forced warm pulse: `perWeek` extra waterToGround on `selector` for `weeks` weeks.
struct PresetMelt
{
    bool                            present = false;
    uint32_t                        selector = 0;
    Dia::Core::Containers::String64 selectorName;
    float                           perWeek = 0.0f;
    uint32_t                        weeks = 0;
};

struct PresetPhase
{
    uint32_t   weeks = 0;
    PhaseInput waterToGround;
    PhaseInput temperature;
    PhaseInput snowPack;
    PhaseInput glacierInput;
    PresetMelt melt;
};

// First failure of a load. key: the offending path; reason: why.
struct PresetError
{
    Dia::Core::Containers::String128 key;
    Dia::Core::Containers::String256 reason;
};

struct HydrologyPreset
{
    HydrologyPreset() = default;
    HydrologyPreset(HydrologyPreset&&) = default;
    // DynamicArray assignment truncates to the destination capacity, so arrays are cleared, grown, then refilled.
    HydrologyPreset& operator=(HydrologyPreset&& rhs)
    {
        if (this == &rhs) return *this;
        name = rhs.name;
        startWeek = rhs.startWeek;
        selectors = std::move(rhs.selectors);
        CopyArray(fills, rhs.fills);
        CopyArray(basinFills, rhs.basinFills);
        CopyArray(phases, rhs.phases);
        return *this;
    }
    HydrologyPreset(const HydrologyPreset&) = delete;   // the selector set is move-only
    HydrologyPreset& operator=(const HydrologyPreset&) = delete;

    Dia::Core::Containers::String64                       name;
    uint32_t                                              startWeek = 0;   // 0-51; returned to the caller, not owned
    CellSelectorSet                                       selectors;       // `all` predefined
    Dia::Core::Containers::DynamicArray<PresetFill>       fills;
    Dia::Core::Containers::DynamicArray<PresetBasinFill>  basinFills;
    Dia::Core::Containers::DynamicArray<PresetPhase>      phases;

    uint32_t TotalWeeks() const
    {
        uint32_t total = 0;
        for (unsigned int i = 0; i < phases.Size(); ++i) total += phases[i].weeks;
        return total;
    }

private:
    template <class T>
    static void CopyArray(Dia::Core::Containers::DynamicArray<T>& dst, const Dia::Core::Containers::DynamicArray<T>& src)
    {
        dst.RemoveAll();
        if (dst.Capacity() < src.Size()) dst.Reserve(src.Size());
        for (unsigned int i = 0; i < src.Size(); ++i) dst.Add(src[i]);
    }
};

// Registers placeholder readers for the terrain.* and hydro.* fields presets may select on, so a preset can be
// validated without a world or simulation.
void RegisterHydrologyPresetFieldVocabulary(WorldCellFields& fields);

// Strict load: envelope {"format":"draoi.hydro_preset","version":1}. Selectors validate against `baseFields`.
// On failure `out` is untouched and `err` names the first offending key.
bool LoadHydrologyPreset(const Json::Value& doc, const WorldCellFields& baseFields, HydrologyPreset& out, PresetError& err);

// As above, validating selectors against the default vocabulary (RegisterHydrologyPresetFieldVocabulary).
bool LoadHydrologyPreset(const Json::Value& doc, HydrologyPreset& out, PresetError& err);

} // namespace Hydrology
} // namespace HexWorld
} // namespace Draoi
