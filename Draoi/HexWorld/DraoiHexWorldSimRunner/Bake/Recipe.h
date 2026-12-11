// Bake recipes: plain data describing a test world (preset, seed, size) and the prechecks it must pass.
// The shipped recipe table is CoW content; this library only validates recipes and runs their prechecks.
// No module, singleton, logging or exceptions: errors are returned values.
#pragma once

#include <DraoiHexWorldSimRunner/Bake/Prechecks.h>

#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Strings/String256.h>
#include <DiaCore/Strings/String64.h>

#include <cstdint>

namespace Draoi::HexWorld::SimRunner::Bake
{
    // Only Small is supported in version 1. This mirrors WorldSize::Small (0) in DraoiHexWorldTerrain; it is a local
    // constant so recipe data does not pull the generator headers into this plain library.
    inline constexpr uint32_t kRecipeSizeSmall = 0;
    inline constexpr uint64_t kMaxRecipeSeed   = 1ull << 53;

    struct Recipe
    {
        Dia::Core::StringCRC            id;
        Dia::Core::Containers::String64 displayName;
        Dia::Core::Containers::String64 preset;      // World Generation preset id
        uint64_t                        seed = 0;    // 1..2^53
        uint32_t                        size = kRecipeSizeSmall;
        Dia::Core::Containers::DynamicArray<Dia::Core::StringCRC> prechecks;   // declared ids; zero is valid (passes trivially)
    };

    struct PrecheckReport
    {
        bool allPassed = false;
        Dia::Core::Containers::DynamicArray<PrecheckResult> results;   // declared order
        Dia::Core::Containers::String256 firstFailure;                 // "<name>: measured <v>, threshold <t>, margin <m>"; empty when allPassed
    };

    // DynamicArray does not grow on Add; this appends a declared precheck id, growing capacity as needed.
    void AddPrecheck(Recipe& recipe, Dia::Core::StringCRC id);

    // Rejects: empty id, empty preset, seed 0 or > 2^53, non-Small size, unknown precheck id, duplicate precheck id.
    // `error` names the offending thing; it is left empty on success.
    bool ValidateRecipe(const Recipe& recipe, Dia::Core::Containers::String256& error);

    // Runs exactly the declared prechecks in declared order (all of them, not stopping at the first failure).
    // allPassed is true iff every one passes (zero prechecks gives true). An invalid recipe returns allPassed=false,
    // no results, and firstFailure carrying the validation error.
    PrecheckReport RunPrechecks(const Recipe& recipe, const ::Draoi::HexWorld::WorldStructure& world, const Thresholds& thresholds, const WindInput& wind);
}
