// The tagged mutation-queue entry of the hydrology stage. Flat and trivially copyable (it rides the 128-entry queue by value).
// A pack's Json payload is not stored inline: the stage parks it in a small side store and the entry carries the slot.
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-module.md
#pragma once

#include <DraoiHexWorld/CellVocabulary.h>

#include <stdint.h>

namespace CoW {
namespace Hydrology {

enum class EntryKind : uint8_t
{
    kNone = 0,
    kSetParam,      // key + value: strict set of one live parameter
    kApplyPack,     // slot -> side store (Json object), lenient and atomic
    kReload,        // re-read the sidecar (strict; a failure keeps the previous values)
    kBiomeChange,   // cell + biome: effective at the next Capture
};

// Room for `hydro.biome.<column>.<BiomeId>` with a BiomeId including its `Biome.` prefix.
constexpr uint32_t kEntryKeyCapacity = 96;
constexpr uint32_t kNoSlot = 0xFFFFFFFFu;

struct HydrologyEntry
{
    EntryKind kind = EntryKind::kNone;
    char key[kEntryKeyCapacity] = {};                             // kSetParam dotted key, NUL-terminated
    float value = 0.0f;                                           // kSetParam
    uint32_t slot = kNoSlot;                                      // kApplyPack: side-store handle
    uint32_t cell = 0;                                            // kBiomeChange
    Draoi::HexWorld::BiomeIndex biome = Draoi::HexWorld::kNoBiome;   // kBiomeChange
};

} // namespace Hydrology
} // namespace CoW
