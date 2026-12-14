// Which hydrology parameters are init-only (D1): read once by HydrologySimulation::Initialise, so a live `params set` of one is
// refused (it would not change the running sim) while packs and reloads store them for the next world. CoW adapter data; the
// keys are the sidecar's dotted keys (Global/Hydrology/hydro_parameters.schema.json).
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-module.md (D1; ACs 66, 68)
#pragma once

#include <stdint.h>

namespace CoW {
namespace Hydrology {
namespace ParameterRules {

// Exact init-only keys, and prefixes (a key starting with one is init-only; the prefix includes the trailing dot).
const char* const* InitOnlyKeys(uint32_t& count);
const char* const* InitOnlyPrefixes(uint32_t& count);

bool IsInitOnlyKey(const char* dottedKey);

} // namespace ParameterRules
} // namespace Hydrology
} // namespace CoW
