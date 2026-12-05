#include "HistoryLabel.h"

#include <cstdio>

namespace CoW::History
{
    void FormatHistoryLabel(uint64_t day, char* out, size_t cap)
    {
        if (out == nullptr || cap == 0)
            return;
        const unsigned long long year = day / kDaysPerYear + 1;
        const unsigned long long week = (day % kDaysPerYear) / kDaysPerWeek + 1;
        std::snprintf(out, cap, "Y%llu W%llu", year, week);
        out[cap - 1] = '\0';
    }

    TimeBand HistoryBandForDay(uint64_t day)
    {
        if (day % kDaysPerCentury == 0) return TimeBand::Century;
        if (day % kDaysPerDecade == 0)  return TimeBand::Decade;
        if (day % kDaysPerYear == 0)    return TimeBand::Year;
        if (day % kDaysPerSeason == 0)  return TimeBand::Season;
        if (day % kDaysPerWeek == 0)    return TimeBand::Week;
        return TimeBand::Day;
    }
}
