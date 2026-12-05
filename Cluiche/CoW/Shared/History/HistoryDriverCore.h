// Pure sampling policy for the history driver: no module, bus or recorder includes.
// Spec: fullworldtestbed/stage-and-run-mode.md (HistoryDriverModule)
#pragma once

#include <Shared/CoWCalendar.h>
#include <Shared/History/HistoryLabel.h>
#include <cstdint>

namespace CoW::History
{
    class IHistorySampleSink
    {
    public:
        virtual ~IHistorySampleSink() = default;
        virtual void Sample(uint64_t tick, const char* label, TimeBand band) = 0;
        virtual void Reset() = 0;
    };

    class HistoryDriverCore
    {
    public:
        enum class Mode : uint8_t { Clock, WorldStep };

        HistoryDriverCore(IHistorySampleSink& sink, Mode mode);

        void SetMode(Mode mode);
        void SetMinimumBand(TimeBand band);   // history.band, default Week

        void OnTick(uint64_t day, TimeBand band);   // Clock mode: records a pending request
        void OnFrameStart();                        // Clock mode: flushes the pending request once
        void OnStepApplied(uint64_t stepDay);       // WorldStep mode: samples immediately
        void Reset();                               // bundle load / world reset

        uint64_t GetSampleCount() const { return mSampleCount; }

    private:
        void Emit(uint64_t day, TimeBand band);

        IHistorySampleSink& mSink;
        Mode      mMode;
        TimeBand  mMinimumBand = TimeBand::Week;
        bool      mHasPending = false;
        uint64_t  mPendingDay = 0;
        TimeBand  mPendingBand = TimeBand::Day;
        uint64_t  mSampleCount = 0;
    };
}
