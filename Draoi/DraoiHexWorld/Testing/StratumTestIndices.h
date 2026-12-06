// Test-only names for the shipped stratum indices (Shore, Reach, Interior).
// Production code addresses strata by index/table position; tests keep readable intent with these constants.
// Visible from Draoi::HexWorld so one `using namespace` finds them.
#pragma once

#include <DraoiHexWorld/CellVocabulary.h>

namespace Draoi {
namespace HexWorld {

constexpr StratumIndex kStratumFirst   = 1;   // shipped stratum 1: Shore
constexpr StratumIndex kStratumWild    = 2;   // shipped stratum 2: Reach
constexpr StratumIndex kStratumAncient = 3;   // shipped stratum 3: Interior

} // namespace HexWorld
} // namespace Draoi
