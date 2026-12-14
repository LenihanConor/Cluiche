// The tagged mutation-queue entry of the hydrology stage. Flat and trivially copyable (it rides the 128-entry queue by value).
// Task 11 carries only the biome edit; Task 13 adds SetParam / ApplyPack / Reload next to it.
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-module.md
#pragma once

#include <DraoiHexWorld/CellVocabulary.h>

#include <stdint.h>

namespace CoW {
namespace Hydrology {

enum class EntryKind : uint8_t
{
    kNone = 0,
    kBiomeChange,   // cell + biome: effective at the next Capture
};

struct HydrologyEntry
{
    EntryKind kind = EntryKind::kNone;
    uint32_t cell = 0;                                            // kBiomeChange
    Draoi::HexWorld::BiomeIndex biome = Draoi::HexWorld::kNoBiome;   // kBiomeChange
};

} // namespace Hydrology
} // namespace CoW
