#include "WeatherHistoryEvents.h"

#include <DiaCellHistory/CellHistoryRecorder.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Profile/DiaProfile.h>
#include <DiaObservation/Trace/DiaTrace.h>
#include <DraoiHexWorldWeather/WeatherSimulation.h>

#include <algorithm>
#include <cstdio>
#include <vector>

namespace CoW {
namespace WeatherDebug {

namespace
{
    constexpr const char* kChannel = "WTH";
}

Dia::CellHistory::EmitResult RecorderEventSink::Emit(const char* type, uint32_t cell, const char* payloadJson, const char* text)
{
    Dia::CellHistory::HistoryEvent e;
    e.type = Dia::Core::StringCRC(type);
    e.group = mGroup;
    e.cell = cell;
    e.payloadJson = payloadJson;
    e.text = text;
    return mRecorder.Emit(e);
}

WeatherCommitView WeatherCommitView::FromSim(const Draoi::HexWorld::Weather::WeatherSimulation& sim, uint64_t week,
                                             uint32_t stateReplaceCount)
{
    WeatherCommitView v;
    v.source = &sim;
    v.width = sim.Terrain().width;
    v.height = sim.Terrain().height;
    v.week = week;
    v.stateReplaceCount = stateReplaceCount;
    const Draoi::HexWorld::Weather::WeatherFields& f = sim.Fields();
    const uint32_t n = v.width * v.height;
    if (f.pressure.Size() == n && f.precipitation.Size() == n && sim.Neighbours().Size() == n * 6 && n > 0)
    {
        v.pressure = &f.pressure[0];
        v.precipitation = &f.precipitation[0];
        v.neighbours = &sim.Neighbours()[0];
    }
    return v;
}

void WeatherHistoryEvents::ResetState()
{
    if (mStorms) { mStorms->Reset(); }
    for (uint32_t r = 0; r < kRegionSlots; ++r) { mReported[r] = 0; mReportedAt[r] = 0; }
    mApplied = 0;
    mLastTracksDropped = 0;
}

void WeatherHistoryEvents::ResetWorld()
{
    ResetState();
    mHaveCommit = false;
    mNoSinkLogged = false;
    mNoHistoryLogged = false;
    mNotTrackedLogged = false;
    mEmitFailLogged = false;
    mBadInputLogged = false;
    mDroughtErrorLogged = false;
}

void WeatherHistoryEvents::EmitEvent(const char* type, uint32_t cell, const char* payload, const char* text)
{
    const Dia::CellHistory::EmitResult r = mSink->Emit(type, cell, payload, text);
    if (r != Dia::CellHistory::EmitResult::Ok && !mEmitFailLogged)
    {
        mEmitFailLogged = true;
        DIA_LOG_WARNING(kChannel, "WTH: history refused a %s event (result %d); logged once per world", type, static_cast<int>(r));
    }
}

void WeatherHistoryEvents::OnCommit(const WeatherCommitView& view)
{
    DIA_TRACE_ZONE("WeatherHistoryEvents::OnCommit", Dia::Observation::Trace::Category::kNone);
    // Storm flood fill every applied week and a history read every 4th week, both on SimPU at Commit (spec Open Design Question 1).
    DIA_PROFILE_SCOPE("WeatherHistoryEvents::OnCommit", Dia::Observation::Profile::Category::kNone);
    mLastTracksDropped = 0;
    if (view.pressure == nullptr || view.precipitation == nullptr || view.neighbours == nullptr || view.width == 0 || view.height == 0)
    {
        if (!mBadInputLogged)
        {
            mBadInputLogged = true;
            DIA_LOG_WARNING(kChannel, "WTH: weather history events skipped: the commit view has a missing array or a 0x0 grid (logged once per world)");
        }
        return;
    }
    const bool changed = !mHaveCommit || view.source != mSource || view.width != mWidth || view.height != mHeight
                      || view.stateReplaceCount != mReplaceCount;
    if (changed)
    {
        const bool resized = !mStorms || view.width != mWidth || view.height != mHeight;
        if (resized)
        {
            const uint32_t n = view.width * view.height;
            mStorms.reset(new Weather::StormDetector(n, view.width, view.height));
            mDrought.reset(new Weather::DroughtDetector(n));
        }
        ResetState();
        mWidth = view.width;
        mHeight = view.height;
        mSource = view.source;
        mReplaceCount = view.stateReplaceCount;
        mHaveCommit = true;
    }
    if (mSink == nullptr)
    {
        if (!mNoSinkLogged)
        {
            mNoSinkLogged = true;
            DIA_LOG_INFO(kChannel, "WTH: no history event sink, weather history events are not emitted (logged once per world)");
        }
        return;
    }
    ++mApplied;
    EmitStorms(view);
    if (mConfig.droughtCadenceWeeks > 0 && mApplied % mConfig.droughtCadenceWeeks == 0) { EvaluateDroughts(view); }
}

void WeatherHistoryEvents::EmitStorms(const WeatherCommitView& view)
{
    Dia::Core::Containers::DynamicArray<Weather::StormInfo> storms;
    mStorms->Detect(storms, view.pressure, view.neighbours, mConfig.stormPressure, mConfig.minStormCells);
    if (storms.Size() == 0) { return; }

    // Largest first, ties by id, so the caps keep the biggest storms and the order is deterministic.
    std::vector<uint32_t> order;
    order.reserve(storms.Size());
    for (uint32_t i = 0; i < storms.Size(); ++i) { order.push_back(i); }
    std::sort(order.begin(), order.end(), [&storms](uint32_t a, uint32_t b) {
        return storms[a].size != storms[b].size ? storms[a].size > storms[b].size : storms[a].id < storms[b].id;
    });

    char payload[160];
    char text[64];
    uint32_t started = 0;
    for (size_t k = 0; k < order.size() && started < mConfig.maxStormsPerWeek; ++k)
    {
        const Weather::StormInfo& s = storms[order[k]];
        if (!s.isNew) { continue; }
        std::snprintf(payload, sizeof(payload), "{\"id\":%u,\"size\":%u,\"minPressure\":%.5g,\"anchor\":%u}",
                      static_cast<unsigned>(s.id), static_cast<unsigned>(s.size), static_cast<double>(s.minPressure),
                      static_cast<unsigned>(s.anchor));
        std::snprintf(text, sizeof(text), "Storm %u, %u cells", static_cast<unsigned>(s.id), static_cast<unsigned>(s.size));
        EmitEvent(WeatherEventType::kStorm, s.anchor, payload, text);
        ++started;
    }

    const uint32_t tracks = std::min<uint32_t>(static_cast<uint32_t>(order.size()), mConfig.maxTracksPerWeek);
    for (uint32_t k = 0; k < tracks; ++k)
    {
        const Weather::StormInfo& s = storms[order[k]];
        std::snprintf(payload, sizeof(payload),
                      "{\"id\":%u,\"anchor\":%u,\"centroid\":[%.4g,%.4g],\"size\":%u,\"minPressure\":%.5g}",
                      static_cast<unsigned>(s.id), static_cast<unsigned>(s.anchor), static_cast<double>(s.centroidQ),
                      static_cast<double>(s.centroidR), static_cast<unsigned>(s.size), static_cast<double>(s.minPressure));
        std::snprintf(text, sizeof(text), "Storm %u track", static_cast<unsigned>(s.id));
        EmitEvent(WeatherEventType::kStormTrack, s.anchor, payload, text);
    }
    mLastTracksDropped = static_cast<uint32_t>(order.size()) - tracks;
}

void WeatherHistoryEvents::EvaluateDroughts(const WeatherCommitView& view)
{
    if (mHistory == nullptr || mRegionIds == nullptr)
    {
        if (!mNoHistoryLogged)
        {
            mNoHistoryLogged = true;
            DIA_LOG_INFO(kChannel, "WTH: %s unavailable, weather.drought events are skipped (logged once per world)",
                         mHistory == nullptr ? "the precipitation history" : "the region ids");
        }
        return;
    }
    if (!mHistory->IsTracked())
    {
        if (!mNotTrackedLogged)
        {
            mNotTrackedLogged = true;
            DIA_LOG_INFO(kChannel, "WTH: weather.precipitation is not tracked by the history recorder, weather.drought events are skipped (logged once per world)");
        }
        return;
    }
    // The driver samples after Commit, so the just-committed week is not in the history yet: append it as the newest.
    mHistory->SetPendingWeek(view.precipitation, view.width * view.height);
    const Weather::DroughtError err = mDrought->Detect(*mHistory, mRegionIds, mConfig.droughtWeeks, mConfig.dryThreshold);
    mHistory->ClearPendingWeek();
    if (err != Weather::DroughtError::None)
    {
        // A window not yet filled is not an event; once it should be full, a failure is worth one Warning per world.
        if (mApplied >= mConfig.droughtWeeks && !mDroughtErrorLogged)
        {
            mDroughtErrorLogged = true;
            DIA_LOG_WARNING(kChannel, "WTH: drought evaluation failed after %u applied weeks: %s (logged once per world)",
                            static_cast<unsigned>(mApplied), Weather::DroughtDetector::ErrorText(err));
        }
        return;
    }

    bool present[kRegionSlots] = {};
    char payload[96];
    char text[64];
    for (uint32_t i = 0; i < mDrought->RegionCount(); ++i)
    {
        const Weather::DroughtRegion& region = mDrought->Region(i);
        const uint32_t r = region.region;
        present[r] = true;
        if (mReported[r]) { continue; }
        mReported[r] = 1;
        mReportedAt[r] = mApplied;
        std::snprintf(payload, sizeof(payload), "{\"region\":%u,\"cells\":%u,\"weeks\":%u}", static_cast<unsigned>(r),
                      static_cast<unsigned>(region.count), static_cast<unsigned>(mConfig.droughtWeeks));
        std::snprintf(text, sizeof(text), "Drought in region %u", static_cast<unsigned>(r));
        EmitEvent(WeatherEventType::kDrought, Dia::CellHistory::HistoryEvent::kNoCell, payload, text);
    }
    for (uint32_t r = 0; r < kRegionSlots; ++r)
    {
        if (!mReported[r] || present[r]) { continue; }
        mReported[r] = 0;
        // Episode length: from the first dry week of the reported window to this evaluation.
        const uint32_t weeks = (mApplied - mReportedAt[r]) + mConfig.droughtWeeks;
        std::snprintf(payload, sizeof(payload), "{\"region\":%u,\"weeks\":%u}", static_cast<unsigned>(r), static_cast<unsigned>(weeks));
        std::snprintf(text, sizeof(text), "Drought over in region %u", static_cast<unsigned>(r));
        EmitEvent(WeatherEventType::kDroughtEnd, Dia::CellHistory::HistoryEvent::kNoCell, payload, text);
    }
}

}  // namespace WeatherDebug
}  // namespace CoW
