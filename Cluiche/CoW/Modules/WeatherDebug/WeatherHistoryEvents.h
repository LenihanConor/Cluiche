// A4 weather debug (Feature 5, task 20): the four weather history events, emitted once per applied step from the stage's
// commit. Everything here runs on SimPU; nothing is saved (storm ids and drought episodes restart after a load).
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/weather-debug.md ("History events", "T-1 consumer amendment",
// AC 22, 23, 27-31).
//
// Event types (each has a `kind: "event"` entry in Global/Weather/weather_layers.schema.json):
//   weather.storm        {"id":1,"size":5,"minPressure":0.12,"anchor":18}                       cell = anchor
//   weather.storm_track  {"id":1,"anchor":18,"centroid":[2.5,1.2],"size":5,"minPressure":0.12}  cell = anchor
//   weather.drought      {"region":3,"cells":12,"weeks":8}                                      no cell
//   weather.drought_end  {"region":3,"weeks":12}                                                no cell
// `centroid` is [q, r] in hex axial coordinates (odd-q layout: q = col, r = row - (col - (col & 1)) / 2), averaged over
// the storm's cells in axial space. Events carry no group (T-1 maps tracks onto latitude rows itself).
#pragma once

#include <Shared/Weather/Debug/DroughtDetector.h>
#include <Shared/Weather/Debug/PrecipitationHistoryAdapter.h>
#include <Shared/Weather/Debug/StormDetector.h>

#include <DiaCellHistory/EventLog.h>
#include <DraoiHexWorld/CellVocabulary.h>

#include <cstdint>
#include <memory>

namespace Draoi { namespace HexWorld { namespace Weather { class WeatherSimulation; } } }
namespace Dia { namespace CellHistory { class CellHistoryRecorder; } }

namespace CoW {
namespace WeatherDebug {

namespace WeatherEventType
{
    constexpr const char* kStorm = "weather.storm";
    constexpr const char* kStormTrack = "weather.storm_track";
    constexpr const char* kDrought = "weather.drought";
    constexpr const char* kDroughtEnd = "weather.drought_end";
}

// The tunables of the four events. Defaults match the spec; the module may overwrite them before the first world.
struct WeatherEventConfig
{
    float    stormPressure = 0.3f;        // a cell is a storm cell below this pressure
    uint32_t minStormCells = 3;           // a region smaller than this is not a storm
    uint32_t maxStormsPerWeek = 4;        // weather.storm events per week (largest first)
    uint32_t maxTracksPerWeek = 8;        // weather.storm_track events per week (largest first)
    uint32_t droughtWeeks = 8;            // a cell is in drought after this many consecutive dry weeks
    uint32_t droughtCadenceWeeks = 4;     // drought is evaluated on every Nth applied week
    float    dryThreshold = 0.02f;        // precipitation below this is dry
};

// Where events go. Production wraps the host stage's CellHistoryRecorder (RecorderEventSink); tests record.
class IWeatherEventSink
{
public:
    virtual ~IWeatherEventSink() {}
    // `cell` is Dia::CellHistory::HistoryEvent::kNoCell for a world-level event. `payloadJson` is compact and under 1 KB.
    virtual Dia::CellHistory::EmitResult Emit(const char* type, uint32_t cell, const char* payloadJson, const char* text) = 0;
};

// CellHistoryRecorder::Emit(HistoryEvent{type, group, cell, payloadJson, text}) with a fixed group (none by default).
// The recorder is borrowed and must outlive the sink. SimPU only (the recorder's own contract).
class RecorderEventSink : public IWeatherEventSink
{
public:
    explicit RecorderEventSink(Dia::CellHistory::CellHistoryRecorder& recorder,
                               const Dia::CellHistory::GroupRef& group = Dia::CellHistory::GroupRef())
        : mRecorder(recorder), mGroup(group) {}
    Dia::CellHistory::EmitResult Emit(const char* type, uint32_t cell, const char* payloadJson, const char* text) override;

private:
    Dia::CellHistory::CellHistoryRecorder& mRecorder;
    Dia::CellHistory::GroupRef mGroup;
};

// What one applied commit shows the events. Arrays are the committed sim's; they are read during OnCommit only.
struct WeatherCommitView
{
    const void*     source = nullptr;          // identity of the sim; a change means a new world or a restore
    uint32_t        width = 0;
    uint32_t        height = 0;
    uint64_t        week = 0;
    uint32_t        stateReplaceCount = 0;     // WeatherStage::StateReplaceCount()
    const float*    pressure = nullptr;        // width * height
    const float*    precipitation = nullptr;   // width * height
    const uint32_t* neighbours = nullptr;      // width * height * 6

    static WeatherCommitView FromSim(const Draoi::HexWorld::Weather::WeatherSimulation& sim, uint64_t week,
                                     uint32_t stateReplaceCount);
};

class WeatherHistoryEvents
{
public:
    WeatherHistoryEvents() = default;
    WeatherHistoryEvents(const WeatherHistoryEvents&) = delete;
    WeatherHistoryEvents& operator=(const WeatherHistoryEvents&) = delete;

    void SetConfig(const WeatherEventConfig& config) { mConfig = config; }
    const WeatherEventConfig& Config() const { return mConfig; }

    // ---- seams (all borrowed; the host stage supplies them) ----
    // null = nothing is emitted, one Info per world.
    void SetEventSink(IWeatherEventSink* sink) { mSink = sink; }
    // The precipitation history; the just-committed week is appended as the newest week during each drought evaluation
    // (the driver samples after Commit). null = drought skipped, one Info per world.
    void SetHistoryProvider(Weather::PrecipitationHistoryAdapter* history) { mHistory = history; }
    // One S-1 region id per cell (null = drought skipped, one Info per world).
    void SetRegionIds(const Draoi::HexWorld::RegionId* regionIds) { mRegionIds = regionIds; }

    // A new world was announced: forgets storm ids, drought episodes and the once-per-world log flags.
    void ResetWorld();

    // Called once per APPLIED commit (never for a discarded step). Resets itself when `source`, the grid size or
    // `stateReplaceCount` changed since the last call.
    void OnCommit(const WeatherCommitView& view);

    // Tracks beyond maxTracksPerWeek in the last OnCommit (feeds cow.weather.storm_tracks_dropped).
    uint32_t LastTracksDropped() const { return mLastTracksDropped; }
    uint32_t AppliedWeeks() const { return mApplied; }
    // Regions currently reported in drought (reported, not yet ended), as of the latest drought evaluation (every Nth applied week).
    uint32_t ActiveDroughtRegions() const
    {
        uint32_t n = 0;
        for (uint32_t i = 0; i < kRegionSlots; ++i) { if (mReported[i] != 0) { ++n; } }
        return n;
    }

private:
    void ResetState();
    void EmitStorms(const WeatherCommitView& view);
    void EvaluateDroughts(const WeatherCommitView& view);
    void EmitEvent(const char* type, uint32_t cell, const char* payload, const char* text);

    static constexpr uint32_t kRegionSlots = 256;

    WeatherEventConfig mConfig;
    IWeatherEventSink* mSink = nullptr;
    Weather::PrecipitationHistoryAdapter* mHistory = nullptr;
    const Draoi::HexWorld::RegionId* mRegionIds = nullptr;

    // Built lazily for the grid size of the first commit of a world.
    std::unique_ptr<Weather::StormDetector> mStorms;
    std::unique_ptr<Weather::DroughtDetector> mDrought;
    uint32_t mWidth = 0;
    uint32_t mHeight = 0;
    const void* mSource = nullptr;
    uint32_t mReplaceCount = 0;
    bool mHaveCommit = false;

    uint32_t mApplied = 0;                          // applied commits since the last reset (the drought cadence counter)
    uint8_t  mReported[kRegionSlots] = {};          // per region: drought reported, not yet ended
    uint32_t mReportedAt[kRegionSlots] = {};        // per region: applied-week count of the report

    uint32_t mLastTracksDropped = 0;
    bool mNoSinkLogged = false;
    bool mNoHistoryLogged = false;
    bool mNotTrackedLogged = false;
    bool mEmitFailLogged = false;
    bool mBadInputLogged = false;
    bool mDroughtErrorLogged = false;
};

}  // namespace WeatherDebug
}  // namespace CoW
