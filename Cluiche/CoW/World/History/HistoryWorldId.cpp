#include "HistoryWorldId.h"

#include <cstdio>

namespace CoW::History
{
    void FormatHistoryWorldId(const HistoryWorldIdInput& in, char* out, size_t cap)
    {
        if (out == nullptr || cap == 0)
            return;
        switch (in.kind)
        {
        case HistoryWorldIdInput::Kind::Baked:
            std::snprintf(out, cap, "baked:%s@%08x", in.bakedId, static_cast<unsigned>(in.bakedHash));
            break;
        case HistoryWorldIdInput::Kind::Preset:
            std::snprintf(out, cap, "preset:%s:%llu:%s", in.presetId, static_cast<unsigned long long>(in.seed), in.sizeName);
            break;
        default:
            std::snprintf(out, cap, "edited:%u", static_cast<unsigned>(in.editCount));
            break;
        }
        out[cap - 1] = '\0';
    }
}
