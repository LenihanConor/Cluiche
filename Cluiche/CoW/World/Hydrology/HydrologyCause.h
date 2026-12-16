// Failing / not-ready cause codes of the hydrology stage (WorldStepStageBase::CauseCode is uint32_t).
#pragma once

#include <stdint.h>

namespace CoW {
namespace Hydrology {

enum class CauseCode : uint32_t
{
    kNone = 0,
    kNoWaterInput,           // no water input source or fixed driver
    kParamLoadFailed,        // parameter sidecar failed to load or bind
    kInitFailed,             // HydrologySimulation::Initialise refused the terrain
    kGenerationFailed,       // WorldGenerationFailed event
    kNonFiniteTotal,         // a committed water total was NaN or infinite (hydrology-debug observation)
    kCount
};

inline const char* CauseText(CauseCode code)
{
    switch (code)
    {
    case CauseCode::kNone:               return "none";
    case CauseCode::kNoWaterInput:       return "no_water_input";
    case CauseCode::kParamLoadFailed:    return "param_load_failed";
    case CauseCode::kInitFailed:         return "init_failed";
    case CauseCode::kGenerationFailed:   return "generation_failed";
    case CauseCode::kNonFiniteTotal:     return "non_finite_total";
    default:                             return "unknown";
    }
}

// Degraded (not Failing) causes reported through the stage's health reporter.
constexpr const char* kCauseBadProviderOutput = "bad_provider_output";       // provider value was non-finite or negative
constexpr const char* kCauseInvalidOrDiscardedStep = "invalid_or_discarded_step"; // step was discarded
constexpr const char* kCauseQueueFull = "queue_full";                        // mutation queue exceeded 128 entries
constexpr const char* kCauseBalanceOverTolerance = "balance_over_tolerance"; // a week's |balance error| exceeded the tolerance
constexpr const char* kCauseSpinUpIncomplete = "spinup_incomplete";          // spin-up was requested but failed or was cut short

// Adapter for WorldStepStageBase::CauseTextFn (takes the raw uint32_t).
inline const char* CauseTextRaw(uint32_t code) { return CauseText(static_cast<CauseCode>(code)); }

} // namespace Hydrology
} // namespace CoW
