// Pure label/band arithmetic for history samples. Spec: fullworldtestbed/stage-and-run-mode.md (HistoryDriverModule).
#pragma once

#include <Shared/CoWCalendar.h>
#include <cstddef>
#include <cstdint>

namespace CoW::History
{
    // "Y<year> W<week>" from a simulation day (day 0 is "Y1 W1"). NUL-terminated, truncated to cap.
    void FormatHistoryLabel(uint64_t day, char* out, size_t cap);

    // Coarsest TimeBand the day lands on (Century > Decade > Year > Season > Week > Day).
    TimeBand HistoryBandForDay(uint64_t day);
}
