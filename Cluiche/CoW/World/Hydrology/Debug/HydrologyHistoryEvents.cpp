#include <World/Hydrology/Debug/HydrologyHistoryEvents.h>

#include <cstring>

#include <Shared/WorldSimNames.h>
#include <World/Hydrology/HydrologyStage.h>

#include <DiaCellHistory/CellHistoryRecorder.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Profile/DiaProfile.h>
#include <DiaObservation/Trace/DiaTrace.h>
#include <DraoiHexWorldHydrology/BasinCurve.h>
#include <DraoiHexWorldHydrology/HydrologyParameters.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace CoW {
namespace Hydrology {

namespace
{
    constexpr const char* kChannel = "HYD";

    // Wide enough for the worst-case payloads (AC 17) and the 64-character text cap.
    constexpr size_t kPayloadChars = 192;
    constexpr size_t kTextChars = 64;
}

const Dia::Core::StringCRC* TrackedHydroLayers()
{
    static const Dia::Core::StringCRC ids[kDefaultTrackedHydroLayerCount] = {
        Dia::Core::StringCRC(kDefaultTrackedHydroLayers[0]), Dia::Core::StringCRC(kDefaultTrackedHydroLayers[1]),
        Dia::Core::StringCRC(kDefaultTrackedHydroLayers[2]), Dia::Core::StringCRC(kDefaultTrackedHydroLayers[3])};
    return ids;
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

HydrologyCommitView HydrologyCommitView::FromSim(const Draoi::HexWorld::Hydrology::HydrologySimulation& sim, uint64_t week,
                                                 const Draoi::HexWorld::Hydrology::HydrologyParameters& params,
                                                 uint32_t stateReplaceCount, const uint32_t* regionOf,
                                                 std::vector<float>& capacityScratch)
{
    namespace HH = Draoi::HexWorld::Hydrology;
    HydrologyCommitView v;
    v.source = &sim;
    v.width = sim.Terrain().width;
    v.height = sim.Terrain().height;
    v.week = week;
    v.stateReplaceCount = stateReplaceCount;
    v.regionOf = regionOf;
    v.floodBankfullFactor = params.floodBankfullFactor;
    v.floodMinFlow = params.floodMinFlow;
    v.lowFlowFraction = params.riverLowFlowFraction;
    v.iceCrossingMin = params.freezeIceCrossingMin;
    const uint32_t n = v.width * v.height;
    const HH::HydrologyFields& f = sim.Fields();
    if (n > 0 && f.flooded.Size() == n && f.riverFlow.Size() == n && f.meanFlow.Size() == n && f.ice.Size() == n)
    {
        v.flooded = &f.flooded[0];
        v.riverFlow = &f.riverFlow[0];
        v.meanFlow = &f.meanFlow[0];
        v.ice = &f.ice[0];
    }
    const uint32_t basins = sim.WorkingBasins().Size();
    if (basins > 0 && sim.Basins().level.Size() == basins)
    {
        capacityScratch.assign(basins, 0.0f);
        for (uint32_t i = 0; i < basins; ++i)
        {
            HH::BasinCurve curve;
            curve.Build(sim.Terrain(), sim.Terrain().basins[sim.WorkingBasins()[i]], params.basinDepthScale);
            capacityScratch[i] = curve.Capacity();
        }
        v.basinCount = basins;
        v.basinLevel = &sim.Basins().level[0];
        v.basinCapacity = capacityScratch.data();
    }
    return v;
}

struct HydrologyHistoryEvents::Detectors
{
    Detectors(uint32_t w, uint32_t h) : flood(w, h), dry(w, h) {}
    FloodEpisodeDetector flood;
    DryRiverDetector dry;
    LakeRecordTracker lakes;
    FreezeUpDetector freeze;
    Dia::Core::Containers::DynamicArray<FloodStart> starts;
    Dia::Core::Containers::DynamicArray<FloodEnd> ends;
    Dia::Core::Containers::DynamicArray<RiverDry> dries;
    Dia::Core::Containers::DynamicArray<LakeRecord> records;
    Dia::Core::Containers::DynamicArray<FreezeUp> freezes;
};

HydrologyHistoryEvents::HydrologyHistoryEvents() {}
HydrologyHistoryEvents::~HydrologyHistoryEvents() {}

void HydrologyHistoryEvents::ResetState()
{
    if (mDet)
    {
        mDet->flood.Reset();
        mDet->dry.Reset();
        mDet->lakes.Reset();
        mDet->freeze.Reset();
    }
    mApplied = 0;
    mLastDropped = 0;
    mCounts = HydrologyEventCounts();
}

void HydrologyHistoryEvents::ResetWorld()
{
    ResetState();
    mHaveCommit = false;
    mNoSinkLogged = false;
    mEmitFailLogged = false;
    mBadInputLogged = false;
}

void HydrologyHistoryEvents::EmitEvent(const char* type, uint32_t cell, const char* payload, const char* text)
{
    const Dia::CellHistory::EmitResult r = mSink->Emit(type, cell, payload, text);
    if (r != Dia::CellHistory::EmitResult::Ok && !mEmitFailLogged)
    {
        mEmitFailLogged = true;
        DIA_LOG_WARNING(kChannel, "HYD: history refused a %s event (result %d); logged once per world", type, static_cast<int>(r));
    }
    if (r == Dia::CellHistory::EmitResult::Ok)
    {
        if (std::strcmp(type, HydroEventType::kFloodStart) == 0) { ++mCounts.floodStart; }
        else if (std::strcmp(type, HydroEventType::kFloodEnd) == 0) { ++mCounts.floodEnd; }
        else if (std::strcmp(type, HydroEventType::kRiverDry) == 0) { ++mCounts.riverDry; }
        else if (std::strcmp(type, HydroEventType::kLakeRecord) == 0) { ++mCounts.lakeRecord; }
        else if (std::strcmp(type, HydroEventType::kFreezeUp) == 0) { ++mCounts.freezeUp; }
    }
}

void HydrologyHistoryEvents::OnCommit(const HydrologyCommitView& view)
{
    DIA_TRACE_ZONE("HydrologyHistoryEvents::OnCommit", Dia::Observation::Trace::Category::kNone);
    // Two hex flood fills, one lake pass and one freeze pass per applied week, on SimPU at Commit.
    DIA_PROFILE_SCOPE("HydrologyHistoryEvents::OnCommit", Dia::Observation::Profile::Category::kNone);
    mLastDropped = 0;
    if (view.flooded == nullptr || view.riverFlow == nullptr || view.meanFlow == nullptr || view.ice == nullptr
        || view.width == 0 || view.height == 0)
    {
        if (!mBadInputLogged)
        {
            mBadInputLogged = true;
            DIA_LOG_WARNING(kChannel, "HYD: hydrology history events skipped: the commit view has a missing array or a 0x0 grid (logged once per world)");
        }
        return;
    }
    const bool changed = !mHaveCommit || view.source != mSource || view.width != mWidth || view.height != mHeight
                      || view.stateReplaceCount != mReplaceCount;
    if (changed)
    {
        if (!mDet || view.width != mWidth || view.height != mHeight)
        {
            mDet.reset(new Detectors(view.width, view.height));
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
            DIA_LOG_INFO(kChannel, "HYD: no history event sink, hydrology history events are not emitted (logged once per world)");
        }
        return;
    }
    ++mApplied;
    mLastWeek = view.week;
    RunDetectors(view);
}

void HydrologyHistoryEvents::RunDetectors(const HydrologyCommitView& view)
{
    Detectors& d = *mDet;
    const uint32_t n = view.width * view.height;
    char payload[kPayloadChars];
    char text[kTextChars];
    std::vector<float> keys;

    // Flood episodes. The ratio is riverFlow over the flood threshold (bankfull * max(meanFlow, min_flow)).
    mRatio.assign(n, 0.0f);
    for (uint32_t c = 0; c < n; ++c)
    {
        const float threshold = view.floodBankfullFactor * std::max(view.meanFlow[c], view.floodMinFlow);
        mRatio[c] = threshold > 0.0f ? view.riverFlow[c] / threshold : 0.0f;
    }
    d.flood.Detect(d.starts, d.ends, view.flooded, mRatio.data(), mConfig.FloodConfig());

    keys.assign(d.starts.Size(), 0.0f);
    for (uint32_t i = 0; i < d.starts.Size(); ++i) { keys[i] = static_cast<float>(d.starts[i].size); }
    EventCapResult cap = ApplyEventCaps(keys.data(), d.starts.Size());
    mLastDropped += cap.dropped;
    for (uint32_t k = 0; k < cap.keptCount; ++k)
    {
        const FloodStart& s = d.starts[cap.kept[k]];
        std::snprintf(payload, sizeof(payload), "{\"id\":%u,\"size\":%u,\"anchor\":%u,\"peakRatio\":%.9g}",
                      static_cast<unsigned>(s.id), static_cast<unsigned>(s.size), static_cast<unsigned>(s.anchor),
                      static_cast<double>(s.peakRatio));
        std::snprintf(text, sizeof(text), "Flood %u, %u cells", static_cast<unsigned>(s.id), static_cast<unsigned>(s.size));
        EmitEvent(HydroEventType::kFloodStart, s.anchor, payload, text);
    }

    keys.assign(d.ends.Size(), 0.0f);
    for (uint32_t i = 0; i < d.ends.Size(); ++i) { keys[i] = static_cast<float>(d.ends[i].peakSize); }
    cap = ApplyEventCaps(keys.data(), d.ends.Size());
    mLastDropped += cap.dropped;
    for (uint32_t k = 0; k < cap.keptCount; ++k)
    {
        const FloodEnd& e = d.ends[cap.kept[k]];
        std::snprintf(payload, sizeof(payload), "{\"id\":%u,\"weeks\":%u,\"peakSize\":%u}", static_cast<unsigned>(e.id),
                      static_cast<unsigned>(e.weeks), static_cast<unsigned>(e.peakSize));
        std::snprintf(text, sizeof(text), "Flood %u over after %u weeks", static_cast<unsigned>(e.id), static_cast<unsigned>(e.weeks));
        EmitEvent(HydroEventType::kFloodEnd, Dia::CellHistory::HistoryEvent::kNoCell, payload, text);
    }

    // Dry river reaches.
    d.dry.Detect(d.dries, view.riverFlow, view.meanFlow, view.regionOf != nullptr ? view.regionOf : mRegionIds,
                 mConfig.DryConfig(view.lowFlowFraction, view.floodMinFlow));
    keys.assign(d.dries.Size(), 0.0f);
    for (uint32_t i = 0; i < d.dries.Size(); ++i) { keys[i] = static_cast<float>(d.dries[i].size); }
    cap = ApplyEventCaps(keys.data(), d.dries.Size());
    mLastDropped += cap.dropped;
    for (uint32_t k = 0; k < cap.keptCount; ++k)
    {
        const RiverDry& r = d.dries[cap.kept[k]];
        std::snprintf(payload, sizeof(payload), "{\"id\":%u,\"size\":%u,\"anchor\":%u,\"region\":%u}", static_cast<unsigned>(r.id),
                      static_cast<unsigned>(r.size), static_cast<unsigned>(r.anchor), static_cast<unsigned>(r.region));
        std::snprintf(text, sizeof(text), "River dry, %u cells", static_cast<unsigned>(r.size));
        EmitEvent(HydroEventType::kRiverDry, r.anchor, payload, text);
    }

    // Lake records, ranked by how far the record moved.
    static const float kZero = 0.0f;
    d.lakes.Detect(d.records, view.basinLevel != nullptr ? view.basinLevel : &kZero,
                   view.basinCapacity != nullptr ? view.basinCapacity : &kZero, view.basinLevel != nullptr && view.basinCapacity != nullptr ? view.basinCount : 0u,
                   mConfig.LakeConfig());
    keys.assign(d.records.Size(), 0.0f);
    for (uint32_t i = 0; i < d.records.Size(); ++i) { keys[i] = std::fabs(d.records[i].level - d.records[i].previous); }
    cap = ApplyEventCaps(keys.data(), d.records.Size());
    mLastDropped += cap.dropped;
    for (uint32_t k = 0; k < cap.keptCount; ++k)
    {
        const LakeRecord& r = d.records[cap.kept[k]];
        const bool high = r.kind == LakeRecordKind::High;
        std::snprintf(payload, sizeof(payload), "{\"basin\":%u,\"level\":%.9g,\"kind\":\"%s\",\"previous\":%.9g}",
                      static_cast<unsigned>(r.basin), static_cast<double>(r.level), high ? "high" : "low", static_cast<double>(r.previous));
        std::snprintf(text, sizeof(text), "Lake %u record %s", static_cast<unsigned>(r.basin), high ? "high" : "low");
        EmitEvent(HydroEventType::kLakeRecord, Dia::CellHistory::HistoryEvent::kNoCell, payload, text);
    }

    // Freeze-up (at most one per week by construction; no cap needed).
    d.freeze.Detect(d.freezes, view.ice, view.meanFlow, n, mConfig.FreezeConfig(view.iceCrossingMin, view.floodMinFlow));
    for (uint32_t i = 0; i < d.freezes.Size(); ++i)
    {
        const FreezeUp& f = d.freezes[i];
        std::snprintf(payload, sizeof(payload), "{\"riverFraction\":%.9g,\"week\":%u}", static_cast<double>(f.riverFraction),
                      static_cast<unsigned>(f.week));
        std::snprintf(text, sizeof(text), "Rivers freezing, %.0f%% frozen", static_cast<double>(f.riverFraction * 100.0f));
        EmitEvent(HydroEventType::kFreezeUp, Dia::CellHistory::HistoryEvent::kNoCell, payload, text);
    }

    mEventsDropped += mLastDropped;
}

void HydrologyHistoryEvents::OnStageCommit(const HydrologyStage& stage, const Draoi::HexWorld::Hydrology::HydrologySimulation& sim,
                                           uint64_t week)
{
    const HydrologyCommitView view = HydrologyCommitView::FromSim(sim, week, stage.LastLatchedParameters(), stage.StateReplaceCount(),
                                                                  mRegionIds, mCapacityScratch);
    OnCommit(view);
}

const LakeRecordTracker* HydrologyHistoryEvents::RecordTracker() const
{
    return mDet ? &mDet->lakes : nullptr;
}

void HydrologyHistoryEvents::AttachToStage(HydrologyStage& stage)
{
    HydrologyStage* s = &stage;
    stage.SetCommitObserver([this, s](const Draoi::HexWorld::Hydrology::HydrologySimulation& sim, uint64_t week) {
        OnStageCommit(*s, sim, week);
    });
}

}  // namespace Hydrology
}  // namespace CoW
