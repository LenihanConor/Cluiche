// A4 Weather Feature 6: the preset "inland" / "seaward" direction clause.
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/presets-and-regression.md (gap amendment 1)
#pragma once

#include <stdint.h>

namespace Dia { namespace Geometry2D { class HexTopology; } }

namespace Draoi {
namespace HexWorld {
namespace Weather {

enum class InlandKind : uint8_t { Inland, Seaward };

// Pure over a distance field (one uint32_t per cell, Dia::Pathfinding::kUnreached for unreached cells).
// At each selector cell the gradient is the sum over its in-grid neighbours n of
// DirectionVector(d) * (distance(n) - distance(c)); neighbours past the edge and unreached cells contribute
// nothing. The gradients are summed over the selector cells (exactly, in integers) and snapped with
// SnapWindDirection; the tie column is the column of the first selector cell. Seaward is the opposite vector.
// Returns false (outDirection untouched) when the summed vector is exactly zero ("no inland direction").
bool ResolveInlandDirection(const Dia::Geometry2D::HexTopology& topology, const uint32_t* distance,
                            const uint32_t* selectorCells, uint32_t selectorCount,
                            InlandKind kind, uint8_t& outDirection);

// Convenience: computes the distance field with Dia::Pathfinding::MultiSourceSteps over HexNeighbours,
// seeded with every cell where waterMask[cell] != 0 (the same helper the kit's `distance` derived field uses).
bool ResolveInlandDirectionFromWater(const Dia::Geometry2D::HexTopology& topology, const uint8_t* waterMask,
                                     const uint32_t* selectorCells, uint32_t selectorCount,
                                     InlandKind kind, uint8_t& outDirection);

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
