#include "HistoryDriverCore.h"

namespace CoW::History
{
    HistoryDriverCore::HistoryDriverCore(IHistorySampleSink& sink, Mode mode)
        : mSink(sink), mMode(mode) {}

    void HistoryDriverCore::SetMode(Mode mode) { mMode = mode; }
    void HistoryDriverCore::SetMinimumBand(TimeBand band) { mMinimumBand = band; }

    void HistoryDriverCore::OnTick(uint64_t day, TimeBand band)
    {
        if (mMode != Mode::Clock || band < mMinimumBand)
            return;
        mHasPending = true;   // a later qualifying tick replaces the pending one
        mPendingDay = day;
        mPendingBand = band;
    }

    void HistoryDriverCore::OnFrameStart()
    {
        if (mMode != Mode::Clock || !mHasPending)
            return;
        mHasPending = false;
        Emit(mPendingDay, mPendingBand);
    }

    void HistoryDriverCore::OnStepApplied(uint64_t stepDay)
    {
        if (mMode != Mode::WorldStep)
            return;
        const TimeBand band = HistoryBandForDay(stepDay);
        if (band < mMinimumBand)
            return;
        Emit(stepDay, band);
    }

    void HistoryDriverCore::Reset()
    {
        mHasPending = false;
        mSink.Reset();
    }

    void HistoryDriverCore::Emit(uint64_t day, TimeBand band)
    {
        char label[32];
        FormatHistoryLabel(day, label, sizeof(label));
        mSink.Sample(day, label, band);
        ++mSampleCount;
    }
}
