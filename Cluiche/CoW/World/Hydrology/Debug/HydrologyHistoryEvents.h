// A5 Hydrology-Debug task 26: the five hydrology history events, emitted once per applied step from the stage's commit
// through an injected sink, plus the default tracked history layers. Everything here runs on SimPU; nothing is saved
// (flood and dry episode ids restart after a load). This never calls CellHistoryRecorder::Sample (the history driver does).
// Spec: hydrology-debug.md ("History events", AC 9 to 16). There is NO `hydro.totals` event: per-week water totals are
// in the `state` reply and the metrics, not the event log.
//
// Event types (each has a `kind: "event"` entry in Global/Hydrology/hydrology_layers.schema.json). Payloads are compact
// JSON, camelCase keys, unsigned ints as %u, floats as %.9g (the AC 17 worst-case format):
//   hydro.flood_start  {"id":1,"size":5,"anchor":18,"peakRatio":1.5}       cell = anchor
//   hydro.flood_end    {"id":1,"weeks":4,"peakSize":7}                     no cell
//   hydro.river_dry    {"id":1,"size":4,"anchor":9,"region":2}             cell = anchor
//   hydro.lake_record  {"basin":0,"level":0.7,"kind":"high","previous":0.5}  no cell
//   hydro.freeze_up    {"riverFraction":0.6,"week":12}                     no cell
// At most kMaxEventsPerTypePerWeek (4) events per type per week are emitted, largest first; the excess is added to
// EventsDropped() (feeds cow.hydro.events_dropped, task 27).
#pragma once

#include <World/Hydrology/Debug/HydroEventConfig.h>
#include <World/Hydrology/Debug/HydrologyDebugStats.h>

#include <DiaCellHistory/EventLog.h>
#include <DiaCore/CRC/StringCRC.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace Draoi { namespace HexWorld { namespace Hydrology {
class HydrologySimulation;
struct HydrologyParameters;
} } }
namespace Dia { namespace CellHistory { class CellHistoryRecorder; } }

namespace CoW {
namespace Hydrology {

class HydrologyStage;

namespace HydroEventType
{
    constexpr const char* kFloodStart = "hydro.flood_start";
    constexpr const char* kFloodEnd = "hydro.flood_end";
    constexpr const char* kRiverDry = "hydro.river_dry";
    constexpr const char* kLakeRecord = "hydro.lake_record";
    constexpr const char* kFreezeUp = "hydro.freeze_up";
}

// The layers the history recorder tracks per cell by default (World::LayerId("hydro", field)). The other four of the
// eight viewable layers stay aggregate-only. No scalar series and no extra layers exist for history.
constexpr uint32_t kDefaultTrackedHydroLayerCount = 4;
constexpr const char* kDefaultTrackedHydroLayers[kDefaultTrackedHydroLayerCount] = {
    "hydro.river_flow", "hydro.soil_moisture", "hydro.flooded", "hydro.glacier"};

// The same four as StringCRC ids, in the same order. Valid for the process lifetime.
const Dia::Core::StringCRC* TrackedHydroLayers();

// Where events go. Production wraps the host stage's CellHistoryRecorder (RecorderEventSink); tests record.
class IHydrologyEventSink
{
public:
    virtual ~IHydrologyEventSink() {}
    // `cell` is Dia::CellHistory::HistoryEvent::kNoCell for a world-level event. `payloadJson` is compact and under 1 KB.
    virtual Dia::CellHistory::EmitResult Emit(const char* type, uint32_t cell, const char* payloadJson, const char* text) = 0;
};

// CellHistoryRecorder::Emit(HistoryEvent{type, group, cell, payloadJson, text}) with a fixed group (none by default).
// The recorder is borrowed and must outlive the sink. SimPU only (the recorder's own contract).
class RecorderEventSink : public IHydrologyEventSink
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
struct HydrologyCommitView
{
    const void*    source = nullptr;          // identity of the sim; a change means a new world or a restore
    uint32_t       width = 0;
    uint32_t       height = 0;
    uint64_t       week = 0;
    uint32_t       stateReplaceCount = 0;     // HydrologyStage::StateReplaceCount()
    const uint8_t* flooded = nullptr;         // width * height flags
    const float*   riverFlow = nullptr;       // width * height
    const float*   meanFlow = nullptr;        // width * height
    const float*   ice = nullptr;             // width * height
    const uint32_t* regionOf = nullptr;       // optional, width * height (S-1 region id per cell); null = region 0
    uint32_t       basinCount = 0;
    const float*   basinLevel = nullptr;      // basinCount entries
    const float*   basinCapacity = nullptr;   // basinCount entries (<= 0 = not tracked)
    // Physics parameters the thresholds derive from (the step's latched values).
    float floodBankfullFactor = 0.0f;         // flood.bankfull_factor
    float floodMinFlow = 0.0f;                // flood.min_flow
    float lowFlowFraction = 0.0f;             // river.low_flow_fraction
    float iceCrossingMin = 0.0f;              // freeze.ice_crossing_min

    // `capacityScratch` receives the per-basin capacities `basinCapacity` points at (it must outlive the view's use).
    static HydrologyCommitView FromSim(const Draoi::HexWorld::Hydrology::HydrologySimulation& sim, uint64_t week,
                                       const Draoi::HexWorld::Hydrology::HydrologyParameters& params,
                                       uint32_t stateReplaceCount, const uint32_t* regionOf,
                                       std::vector<float>& capacityScratch);
};

class HydrologyHistoryEvents
{
public:
    HydrologyHistoryEvents();
    ~HydrologyHistoryEvents();
    HydrologyHistoryEvents(const HydrologyHistoryEvents&) = delete;
    HydrologyHistoryEvents& operator=(const HydrologyHistoryEvents&) = delete;

    void SetConfig(const HydroEventConfig& config) { mConfig = config; }
    const HydroEventConfig& Config() const { return mConfig; }

    // Borrowed. null = nothing is emitted, one Info per world.
    void SetEventSink(IHydrologyEventSink* sink) { mSink = sink; }
    // One S-1 region id per cell for river_dry (borrowed; null = region 0). Used by AttachToStage.
    void SetRegionIds(const uint32_t* regionIds) { mRegionIds = regionIds; }

    // A new world was announced: forgets episodes, records, freeze state and the once-per-world log flags.
    void ResetWorld();

    // Called once per APPLIED commit (never for a discarded step). Resets itself when `source`, the grid size or
    // `stateReplaceCount` changed since the last call.
    void OnCommit(const HydrologyCommitView& view);

    // Hooks OnCommit to `stage.SetCommitObserver` (builds the view from the committed sim, the stage's latched parameters
    // and StateReplaceCount()). `this` must outlive the stage's commits; call again or set an empty observer to detach.
    void AttachToStage(HydrologyStage& stage);
    // What the AttachToStage observer does for one applied commit. A host that fans one commit observer out to several
    // consumers (the module) calls this instead of AttachToStage.
    void OnStageCommit(const HydrologyStage& stage, const Draoi::HexWorld::Hydrology::HydrologySimulation& sim, uint64_t week);

    // The lake-record tracker `find kind=records` reads; null before the first commit. Valid until the grid size changes
    // (the next commit may replace it), so re-fetch after each commit.
    const LakeRecordTracker* RecordTracker() const;

    // Events beyond the per-type cap since construction (a running total; never reset by ResetWorld).
    uint64_t EventsDropped() const { return mEventsDropped; }
    uint32_t LastEventsDropped() const { return mLastDropped; }
    uint32_t AppliedWeeks() const { return mApplied; }
    // Events accepted by the sink since the world was announced (task 28: the card's "events this world" row).
    const HydrologyEventCounts& EventCounts() const { return mCounts; }
    uint64_t LastWeek() const { return mLastWeek; }

private:
    struct Detectors;
    void ResetState();
    void EmitEvent(const char* type, uint32_t cell, const char* payload, const char* text);
    void RunDetectors(const HydrologyCommitView& view);

    HydroEventConfig mConfig;
    IHydrologyEventSink* mSink = nullptr;
    const uint32_t* mRegionIds = nullptr;
    std::unique_ptr<Detectors> mDet;
    std::vector<float> mRatio;
    std::vector<float> mCapacityScratch;
    uint32_t mWidth = 0;
    uint32_t mHeight = 0;
    const void* mSource = nullptr;
    uint32_t mReplaceCount = 0;
    bool mHaveCommit = false;
    uint32_t mApplied = 0;
    HydrologyEventCounts mCounts;
    uint64_t mLastWeek = 0;
    uint64_t mEventsDropped = 0;
    uint32_t mLastDropped = 0;
    bool mNoSinkLogged = false;
    bool mEmitFailLogged = false;
    bool mBadInputLogged = false;
};

}  // namespace Hydrology
}  // namespace CoW
