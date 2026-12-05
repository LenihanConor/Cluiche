// Pure world-identity string for history runs. Spec: fullworldtestbed/stage-and-run-mode.md (HistoryDriverModule)
#pragma once

#include <cstddef>
#include <cstdint>

namespace CoW::History
{
    struct HistoryWorldIdInput
    {
        enum class Kind : uint8_t { Baked, Preset, Edited };

        Kind     kind = Kind::Edited;
        char     bakedId[65] = {};
        uint32_t bakedHash = 0;
        char     presetId[33] = {};
        uint64_t seed = 0;
        char     sizeName[16] = {};   // Small, Standard or Large (cow.worldgen.set_size names)
        uint32_t editCount = 0;
    };

    // baked:<id>@<8 hex of hash> | preset:<preset>:<seed>:<size> | edited:<n>. Truncates safely.
    void FormatHistoryWorldId(const HistoryWorldIdInput& input, char* out, size_t cap);
}
