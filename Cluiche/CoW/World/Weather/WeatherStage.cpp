#include <World/Weather/WeatherStage.h>
#include <DraoiHexWorldWeather/StormGenesis.h>
#include <DraoiHexWorldWeather/WeatherInfluenceCodec.h>
#include <World/Weather/WeatherSaveFields.h>

#include <DraoiHexWorld/BiomeRegistry.h>
#include <DraoiHexWorld/WorldCellFields.h>
#include <DraoiHexWorldWeather/WeatherPresetApply.h>
#include <DraoiHexWorldWeather/WeatherRunner.h>
#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DiaDeferredStep/IDeferredStep.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Metric/MetricRegistry.h>
#include <DiaObservation/Profile/DiaProfile.h>
#include <DiaObservation/Trace/DiaTrace.h>
#include <DiaParallelExecutor/SerialExecutor.h>
#include <Shared/CoWCalendar.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <string>

namespace CoW {
namespace Weather {

using Draoi::HexWorld::Weather::Season;
using Draoi::HexWorld::Weather::WeatherSimulation;

namespace {
constexpr uint64_t kWeeksPerYear = kWeeksPerSeason * kSeasonsPerYear;
constexpr size_t kInputHistory = 4;   // the announced revisions a late job may still look up

// The executor the running spin-up job should use (the capped one), set for the duration of SpinUpStep::Run on the
// worker thread. Null (the default, and the SimPU restore path) = a serial executor.
thread_local Dia::ParallelExecutor::IParallelExecutor* tSpinUpExecutor = nullptr;
}

void WeatherHooks::Publish(uint32_t revision, std::shared_ptr<const SpinUpInput> input)
{
    std::lock_guard<std::mutex> guard(mLock);
    for (size_t i = 0; i < mInputs.size(); ++i)
    {
        if (mInputs[i].first == revision) { mInputs.erase(mInputs.begin() + i); break; }
    }
    mInputs.emplace_back(revision, std::move(input));
    if (mInputs.size() > kInputHistory) { mInputs.erase(mInputs.begin()); }
    mLatestRevision.store(revision, std::memory_order_release);
}

WeatherHooks::~WeatherHooks()
{
    // Every job has been joined by now (the base's Teardown ran first): destroy any ticket still held.
    for (Coupling& c : mCouplings)
    {
        if (c.ticket != nullptr && c.host != nullptr) { c.host->Destroy(c.ticket); c.ticket = nullptr; }
    }
}

WeatherHooks::Coupling* WeatherHooks::FindCoupling(uint32_t revision)
{
    for (Coupling& c : mCouplings)
    {
        if (c.revision == revision) { return &c; }
    }
    return nullptr;
}

void WeatherHooks::RegisterCoupling(uint32_t revision, IHydrologySpinUpHost* host)
{
    IHydrologySpinUpHost* oldHost = nullptr;
    void* oldTicket = nullptr;
    {
        std::lock_guard<std::mutex> guard(mLock);
        for (size_t i = 0; i < mCouplings.size(); ++i)
        {
            if (mCouplings[i].revision == revision)
            {
                oldHost = mCouplings[i].host;
                oldTicket = mCouplings[i].ticket;
                mCouplings.erase(mCouplings.begin() + i);
                break;
            }
        }
        Coupling c;
        c.revision = revision;
        c.decision = host != nullptr ? CoupledDecision::kPending : CoupledDecision::kNull;
        mCouplings.push_back(c);
        // Trim the oldest records, but never one still holding a ticket.
        for (size_t i = 0; i < mCouplings.size() && mCouplings.size() > kCouplingHistory;)
        {
            if (mCouplings[i].ticket == nullptr) { mCouplings.erase(mCouplings.begin() + i); }
            else { ++i; }
        }
    }
    if (oldTicket != nullptr && oldHost != nullptr) { oldHost->Destroy(oldTicket); }   // the same revision announced again
}

void WeatherHooks::NoteUncoupled(uint32_t revision)
{
    std::lock_guard<std::mutex> guard(mLock);
    Coupling* c = FindCoupling(revision);
    if (c != nullptr)
    {
        if (c->ticket == nullptr && c->decision == CoupledDecision::kPending) { c->decision = CoupledDecision::kNull; }
        return;
    }
    Coupling record;
    record.revision = revision;
    record.decision = CoupledDecision::kNull;
    mCouplings.push_back(record);
    for (size_t i = 0; i < mCouplings.size() && mCouplings.size() > kCouplingHistory;)
    {
        if (mCouplings[i].ticket == nullptr) { mCouplings.erase(mCouplings.begin() + i); }
        else { ++i; }
    }
}

void* WeatherHooks::BeginCoupling(uint32_t revision, IHydrologySpinUpHost& host, const HydrologySpinUpStart& start)
{
    void* ticket = host.BeginSpinUp(revision, start);
    std::lock_guard<std::mutex> guard(mLock);
    Coupling* c = FindCoupling(revision);
    if (c == nullptr)
    {
        mCouplings.emplace_back();
        c = &mCouplings.back();
        c->revision = revision;
    }
    c->host = &host;
    c->ticket = ticket;
    c->decision = ticket != nullptr ? CoupledDecision::kTaken : CoupledDecision::kNull;
    return ticket;
}

void WeatherHooks::ResolveCoupling(uint32_t revision, bool accepted)
{
    IHydrologySpinUpHost* host = nullptr;
    void* ticket = nullptr;
    {
        std::lock_guard<std::mutex> guard(mLock);
        Coupling* c = FindCoupling(revision);
        if (c == nullptr || c->ticket == nullptr) { return; }   // nothing held, or already resolved
        host = c->host;
        ticket = c->ticket;
        c->ticket = nullptr;
        if (!accepted) { c->decision = CoupledDecision::kCancelled; }
    }
    if (accepted)
    {
        DIA_LOG_INFO(kLogChannel, "WTH: coupled spin-up for world %u accepted", static_cast<unsigned>(revision));
        host->CompleteSpinUp(ticket, revision);
    }
    else
    {
        DIA_LOG_INFO(kLogChannel, "WTH: coupled spin-up for world %u ended without a result", static_cast<unsigned>(revision));
        host->Destroy(ticket);
    }
}

CoupledDecision WeatherHooks::GetCoupledDecision(uint32_t revision) const
{
    std::lock_guard<std::mutex> guard(mLock);
    for (const Coupling& c : mCouplings)
    {
        if (c.revision == revision) { return c.decision; }
    }
    return CoupledDecision::kPending;
}

void WeatherHooks::Invalidate()
{
    std::lock_guard<std::mutex> guard(mLock);
    mInputs.clear();
    mLatestRevision.store(0, std::memory_order_release);
}

std::shared_ptr<const SpinUpInput> WeatherHooks::Find(uint32_t revision) const
{
    std::lock_guard<std::mutex> guard(mLock);
    for (const auto& entry : mInputs)
    {
        if (entry.first == revision) { return entry.second; }
    }
    return nullptr;
}

// Runs on the spin-up job thread: reads only the revision's immutable SpinUpInput. Calendar offset 0: week i of the
// spin-up is week-of-year i % 52 and season (i / 13) % 4, whatever day the live game is on.
bool WeatherHooks::InitialiseSim(WeatherSimulation& sim, const WorldStep::WorldView& world,
                                 WeatherStageBase::CauseCode& cause)
{
    return InitialiseImpl(sim, world, cause, true);
}

bool WeatherHooks::InitialiseImpl(WeatherSimulation& sim, const WorldStep::WorldView& world,
                                  WeatherStageBase::CauseCode& cause, bool spinUp)
{
    DIA_TRACE_ZONE("WeatherStage::SpinUp", Dia::Observation::Trace::Category::kNone);
    cause = static_cast<uint32_t>(CauseCode::kNone);
    const std::shared_ptr<const SpinUpInput> input = Find(world.revision);
    if (input == nullptr || input->registry == nullptr)
    {
        // Superseded (input dropped) or no biome registry: nothing to build. No ticket will ever be asked for, so the
        // revision's decision must not stay Pending (a waiting Hydrology launches alone).
        cause = static_cast<uint32_t>(input == nullptr ? CauseCode::kNone : CauseCode::kInitialiseFailed);
        NoteUncoupled(world.revision);
        return false;
    }
    if (mLatestRevision.load(std::memory_order_acquire) != world.revision) { NoteUncoupled(world.revision); return false; }

    using Draoi::HexWorld::Weather::WeatherRunner;
    Dia::ParallelExecutor::SerialExecutor serialExecutor;
    Dia::ParallelExecutor::IParallelExecutor& executor = tSpinUpExecutor != nullptr ? *tSpinUpExecutor : serialExecutor;
    // The cause of a false return from the runner: a superseded world is not a failure; otherwise the terrain decides.
    const auto failCause = [&]() {
        bool anyWater = false;
        for (uint32_t i = 0; i < input->terrain.waterSource.Size(); ++i)
        {
            if (input->terrain.waterSource[i] != Draoi::HexWorld::WaterSource::None) { anyWater = true; break; }
        }
        cause = static_cast<uint32_t>(anyWater || !input->terrain.IsConsistent() ? CauseCode::kInitialiseFailed
                                                                                  : CauseCode::kNoWaterSource);
    };

    if (!spinUp)
    {
        if (!sim.Initialise(input->terrain, input->params, *input->registry, nullptr)) { failCause(); return false; }
        return true;   // restore: the saved record replaces the sim state
    }

    DIA_LOG_INFO(kLogChannel, "WTH: spin-up start for world %u, %u weeks", static_cast<unsigned>(world.revision),
                 static_cast<unsigned>(input->spinupWeeks));
    const auto spinUpStart = std::chrono::steady_clock::now();

    struct Progress
    {
        WeatherHooks* hooks;
        uint32_t revision;
        bool cancelled;
        const WeatherSimulation* sim;
        Draoi::HexWorld::Weather::WeatherRunner* runner;
        IHydrologySpinUpHost* host;
        Dia::ParallelExecutor::IParallelExecutor* executor;
        void* ticket;
        bool coupled;
    } progress{this, world.revision, false, &sim, nullptr, input->hydrologyHost, &executor, nullptr, false};
    // Called with the weeks done: 0 before the first week, then after each week. A completed week i fires onSpinUpWeek(i).
    auto onProgress = [](void* context, uint32_t weeksDone) -> bool {
        Progress& p = *static_cast<Progress*>(context);
        if (weeksDone > 0 && p.hooks->onSpinUpWeek) { p.hooks->onSpinUpWeek(weeksDone - 1); }
        if (weeksDone > 0 && p.hooks->onSpinUpWeekSim) { p.hooks->onSpinUpWeekSim(weeksDone - 1, *p.sim); }
        if (weeksDone == 0 && p.host != nullptr && p.runner != nullptr)
        {
            // The start arrays are valid here (all 0 with no climate cycles); the host copies what it keeps.
            HydrologySpinUpStart start;
            start.coldness = p.runner->StartColdnessArray();
            start.snowSurvivesSummer = p.runner->StartSnowSurvivesSummerArray();
            start.cellCount = p.runner->GetStartCellCount();
            p.ticket = p.hooks->BeginCoupling(p.revision, *p.host, start);
            p.coupled = p.ticket != nullptr;
            if (p.coupled)
            {
                DIA_LOG_INFO(kLogChannel, "WTH: coupled spin-up started for world %u", static_cast<unsigned>(p.revision));
            }
        }
        else if (weeksDone > 0 && p.coupled)
        {
            // The week is committed: the host reads the committed fields. A false return abandons the coupling only.
            if (!p.host->Step(p.ticket, *p.sim, weeksDone - 1, *p.executor))
            {
                p.coupled = false;
                DIA_LOG_WARNING(kLogChannel, "WTH: coupled spin-up for world %u abandoned by the host after week %u, Weather continues alone",
                                static_cast<unsigned>(p.revision), static_cast<unsigned>(weeksDone));
                p.hooks->ResolveCoupling(p.revision, false);
            }
        }
        if (p.hooks->mLatestRevision.load(std::memory_order_acquire) != p.revision) { p.cancelled = true; return false; }
        return true;
    };

    // The climate is the input's own copy (initialised at announce, immutable here); frozen at the start day for all weeks
    // (F8 AC 37-38). The live climate is bound later, at the first Capture (BindClimate). Calendar offset 0.
    WeatherRunner runner(*input->registry, sim);
    progress.runner = &runner;
    const bool started = runner.Start(input->terrain, input->params, nullptr, input->spinupWeeks, executor, 0,
                                      input->hasClimate ? &input->climate : nullptr, input->climateFreezeDay, onProgress, &progress);
    sim.SetClimate(nullptr);   // the input may be dropped once the job ends: the sim must not keep a pointer into it
    if (!started)
    {
        if (!progress.cancelled) { failCause(); }
        ResolveCoupling(world.revision, false);   // no result: a ticket still held is destroyed here
        NoteUncoupled(world.revision);            // the job ended before BeginCoupling (runner refused the world): not Pending
        return false;
    }
    if (mLatestRevision.load(std::memory_order_acquire) != world.revision)
    {
        ResolveCoupling(world.revision, false);
        return false;
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - spinUpStart).count();
    DIA_LOG_INFO(kLogChannel, "WTH: spin-up finished for world %u in %.1f ms", static_cast<unsigned>(world.revision), ms);
    return true;
}

// Runs inside the base's Capture on SimPU after the queue has been applied. Everything Run will read is latched here
// (or in CaptureSim) so the worker never touches a provider, the parameters or the queue.
bool WeatherHooks::LatchInputs(WeatherLatch& latch, Dia::DeferredStep::StepKey key)
{
    const uint64_t day = static_cast<uint32_t>(key);
    latch.season = static_cast<Season>(SeasonOf(day) % kSeasonsPerYear);
    latch.weekOfYear = static_cast<uint32_t>(WeekOf(day) % kWeeksPerYear);
    if (registry == nullptr)
    {
        DIA_LOG_ERROR(kLogChannel, "WTH: step for day %u has no biome registry, step invalid", static_cast<unsigned>(day));
        return false;
    }
    ApplyInfluenceModifiers();   // a kind's parameter effects take effect at the first Capture that includes the influence
    SnapshotParameters(latch.params);
    latch.hydro.present = false;
    if (hydrologyProvider != nullptr && !hydrologyProvider->GetInputs(latch.hydro)) { latch.hydro.present = false; }
    lastCaptureDay = static_cast<uint32_t>(day);
    {
        DIA_TRACE_ZONE("WeatherStage::LatchInfluences", Dia::Observation::Trace::Category::kNone);
        book.LatchInto(latch.influences);   // marks every live influence in flight; Run reads only this copy
    }
    return true;
}

// One season's per-cell baseline from the provider, one lookup per biome, each clamped to [0, 1]. True when any value was clamped.
bool WeatherHooks::FillSeasonBaseline(const WeatherSimulation& sim, Season season, Dia::Core::Containers::DynamicArray<float>& out)
{
    const uint32_t biomeCount = registry->Count();
    const uint32_t seasonIndex = static_cast<uint32_t>(season);
    if (mClampLogged.size() != static_cast<size_t>(biomeCount) * kSeasonsPerYear)
    {
        mClampLogged.assign(static_cast<size_t>(biomeCount) * kSeasonsPerYear, false);
    }
    std::vector<float> perBiome(biomeCount);
    bool clamped = false;
    for (uint32_t b = 0; b < biomeCount; ++b)
    {
        float v = baselineProvider->GetBaseline(b, season);
        const bool bad = !(v >= 0.0f && v <= 1.0f);   // also catches NaN
        if (bad)
        {
            clamped = true;
            const size_t slot = static_cast<size_t>(b) * kSeasonsPerYear + seasonIndex;
            if (!mClampLogged[slot])
            {
                mClampLogged[slot] = true;
                DIA_LOG_ERROR(kLogChannel, "WTH: baseline for biome %u season %u is %f, clamped to [0, 1]",
                              static_cast<unsigned>(b), static_cast<unsigned>(seasonIndex), static_cast<double>(v));
            }
            v = (v != v) ? 0.5f : (v < 0.0f ? 0.0f : 1.0f);
        }
        perBiome[b] = v;
    }
    const auto& biome = sim.Terrain().biome;
    const uint32_t n = biome.Size();
    out.RemoveAll();
    if (out.Capacity() < n) { out.Reserve(n); }
    for (uint32_t i = 0; i < n; ++i)
    {
        const uint32_t b = static_cast<uint32_t>(biome[i]);
        out.Add(b < biomeCount ? perBiome[b] : 0.5f);
    }
    return clamped;
}

// Per-cell baseline for the latched step from the provider. season.curve = smooth supplies both neighbouring seasons
// (SeasonBlendFor, the same helper Capture blends with); step supplies the one season, as before.
void WeatherHooks::BuildBaseline(const WeatherSimulation& sim, WeatherLatch& latch)
{
    const Draoi::HexWorld::Weather::SeasonBlend blend =
        Draoi::HexWorld::Weather::SeasonBlendFor(latch.params, latch.season, latch.weekOfYear);
    bool clamped = FillSeasonBaseline(sim, blend.a, latch.baseline.temperature);
    latch.baseline.temperatureNext.RemoveAll();
    if (blend.t != 0.0f) { clamped = FillSeasonBaseline(sim, blend.b, latch.baseline.temperatureNext) || clamped; }
    latch.hasBaseline = true;
    if (clamped)
    {
        mBaselineDegraded = true;
        if (reportDegraded) { reportDegraded(kCauseBaselineClamped); }
    }
    else if (mBaselineDegraded)
    {
        mBaselineDegraded = false;
        if (clearDegraded) { clearDegraded(); }
    }
}

void WeatherHooks::AddGenesisStorms(const WeatherSimulation& working, WeatherLatch& latch)
{
    if (!latch.params.stormGenesisEnabled) { return; }
    DIA_TRACE_ZONE("WeatherStage::StormGenesis", Dia::Observation::Trace::Category::kNone);
    const Draoi::HexWorld::Weather::StormGenesis::StepResult r = Draoi::HexWorld::Weather::StormGenesis::AddForStep(
        book, catalogue, working.Fields(), working.Terrain(), latch.params, lastCaptureDay, lastCaptureDay, true);
    if (r.rejected > 0)
    {
        for (uint32_t i = 0; i < r.rejected; ++i) { CountReject(Dia::Core::StringCRC("weather")); }
        influencesRejected += r.rejected;
        if (!mGenesisRejectLogged)
        {
            mGenesisRejectLogged = true;
            DIA_LOG_WARNING(kLogChannel, "WTH: %u genesis storms refused on day %u (%s); logged once", static_cast<unsigned>(r.rejected),
                            static_cast<unsigned>(lastCaptureDay), Draoi::HexWorld::Weather::InfluenceRejectReasonName(r.firstReject));
        }
    }
    if (r.added == 0) { return; }
    DIA_LOG_INFO(kLogChannel, "WTH: %u storms started on day %u", static_cast<unsigned>(r.added), static_cast<unsigned>(lastCaptureDay));
    ApplyInfluenceModifiers();                // a storm kind's parameter effects (none in the shipped kinds)
    SnapshotParameters(latch.params);
    book.LatchInto(latch.influences);         // LatchInputs latched the book before these existed
}

void WeatherHooks::CaptureSim(WeatherSimulation& working, WeatherLatch& latch)
{
    DIA_TRACE_ZONE("WeatherStage::Capture", Dia::Observation::Trace::Category::kNone);
    AddGenesisStorms(working, latch);
    BindClimate(working);   // before the week's Capture: SetClimate is legal only with no step in flight
    const Draoi::HexWorld::Weather::SeasonalBaselineInput* baseline = nullptr;
    if (baselineProvider != nullptr)
    {
        if (mFallbackLogged || !mProviderLogged)
        {
            DIA_LOG_INFO(kLogChannel, "WTH: using the biome baseline provider");
            mProviderLogged = true;
        }
        mFallbackLogged = false;
        BuildBaseline(working, latch);
        baseline = &latch.baseline;
    }
    else
    {
        latch.hasBaseline = false;
        if (!mFallbackLogged)
        {
            mFallbackLogged = true;
            DIA_LOG_INFO(kLogChannel, "WTH: no biome baseline provider set, using the sidecar baseline table");
        }
        mBaselineDegraded = true;
        if (reportDegraded) { reportDegraded(kCauseFallbackBaseline); }
    }
    working.Capture(latch.params, latch.season, latch.weekOfYear, *registry, baseline, latch.hydro, latch.influences);
    // The week's climate offsets are latched here, on SimPU, with the rest of the capture, at the day of this Capture
    // (lastCaptureDay, set by LatchInputs). Run reads only the latched arrays, never `climate`. No climate = a no-op.
    {
        DIA_TRACE_ZONE("WeatherStage::LatchClimate", Dia::Observation::Trace::Category::kNone);
        working.LatchClimate(lastCaptureDay);
    }
    NoteClimateClamps(working.Captured().climate);
    WriteCycleGauges(lastCaptureDay);
}

namespace { constexpr size_t kMaxClimateCyclesText = 16 * 32 + 8; }

void WeatherHooks::NoteClimateClamps(const Draoi::HexWorld::Weather::ClimateOffsets& offsets)
{
    const bool now[3] = { offsets.tempClamped, offsets.evapClamped, offsets.windClamped };
    static const char* const kNames[3] = { "temperature", "evaporation", "wind shift" };
    for (uint32_t f = 0; f < 3; ++f)
    {
        const bool rising = now[f] && !mClimateClamped[f];
        mClimateClamped[f] = now[f];
        if (!rising) { continue; }
        char ids[kMaxClimateCyclesText] = { 0 };
        size_t used = 0;
        const bool live = climate.GetCycleCount() == climateSet.cycles.Size();
        for (uint32_t i = 0; i < climateSet.cycles.Size(); ++i)
        {
            const bool enabled = live ? climate.GetPhaseState(i).enabled : climateSet.cycles[i].enabled;
            if (!enabled) { continue; }
            const int n = std::snprintf(ids + used, sizeof(ids) - used, used == 0 ? "%s" : ", %s", climateSet.cycles[i].idText);
            if (n < 0 || static_cast<size_t>(n) >= sizeof(ids) - used) { break; }
            used += static_cast<size_t>(n);
        }
        DIA_LOG_WARNING(kLogChannel, "WTH: climate cycle offsets clamped in %s (summed amplitude exceeds the bound); enabled cycles: %s",
                        kNames[f], ids);
    }
}

void WeatherHooks::UnregisterCycleGauges()
{
    auto& metrics = Dia::Observation::Metric::MetricRegistry::Instance();
    for (const Dia::Core::StringCRC& name : cycleGaugeNames) { metrics.Unregister(name); }
    cycleGaugeNames.clear();
    cycleGauges.clear();
}

void WeatherHooks::RegisterCycleGauges()
{
    static const Dia::Observation::Metric::MetricInfo kWaveInfo{ "Climate cycle wave", "Wave of one climate cycle at the last Capture, -1 to 1", "ratio" };
    UnregisterCycleGauges();   // a removed cycle leaves no stale gauge
    auto& metrics = Dia::Observation::Metric::MetricRegistry::Instance();
    for (uint32_t i = 0; i < climateSet.cycles.Size(); ++i)
    {
        char name[96];
        std::snprintf(name, sizeof(name), "cow.weather.cycle.%s.wave", climateSet.cycles[i].idText);
        const Dia::Core::StringCRC crc(name);
        Dia::Observation::Metric::Gauge* gauge = metrics.RegisterGauge(crc, kWaveInfo);
        if (gauge == nullptr)
        {
            DIA_LOG_WARNING(kLogChannel, "WTH: wave gauge for climate cycle '%s' could not be registered", climateSet.cycles[i].idText);
            continue;
        }
        cycleGaugeNames.push_back(crc);
        cycleGauges.push_back(gauge);
    }
}

// SimPU, at Capture right after the latch. Index i of the gauges is index i of the loaded set, which is index i of the runtime object
// once it is bound; an unbound or failed-to-initialise runtime (different cycle count) writes nothing.
void WeatherHooks::WriteCycleGauges(uint32_t day)
{
    if (cycleGauges.empty() || climate.GetCycleCount() != climateSet.cycles.Size()) { return; }
    for (uint32_t i = 0; i < cycleGauges.size() && i < climate.GetCycleCount(); ++i)
    {
        cycleGauges[i]->Set(climate.WaveAt(i, day));
    }
}

void WeatherHooks::ApplyCycleChange(WeatherSimulation& working, const WeatherEntry& entry)
{
    BindClimate(working);
    const Dia::Core::StringCRC id(entry.key);
    bool ok = false;
    const char* what = "changed";
    switch (entry.cycleKind)
    {
    case CycleChangeKind::Enable:  ok = climate.SetEnabled(id, true);  what = "enabled"; break;
    case CycleChangeKind::Disable: ok = climate.SetEnabled(id, false); what = "disabled"; break;
    case CycleChangeKind::Pin:     ok = climate.Pin(id, entry.cycleValue); what = "pinned"; break;
    case CycleChangeKind::Unpin:   ok = climate.Unpin(id); what = "unpinned"; break;
    case CycleChangeKind::Start:
        what = "start set";
        for (uint32_t i = 0; i < climate.GetCycleCount(); ++i)
        {
            if (Dia::Core::StringCRC(climate.GetIdText(i)) != id) { continue; }
            Draoi::HexWorld::Weather::ClimatePhaseState state = climate.GetPhaseState(i);
            const uint32_t period = climate.GetPeriodDays(i);
            state.phaseDays = period > 0 ? entry.cycleValue % period : entry.cycleValue;
            climate.RestorePhaseState(state);
            ok = true;
            break;
        }
        break;
    }
    if (!ok)
    {
        DIA_LOG_WARNING(kLogChannel, "WTH: queued cycle change for '%s' not applied: no such active cycle", entry.key);
        return;
    }
    DIA_LOG_INFO(kLogChannel, "WTH: climate cycle '%s' %s (value %u)", entry.key, what, static_cast<unsigned>(entry.cycleValue));
}

void WeatherHooks::ApplyClimateRestore()
{
    if (!climateRestorePending) { return; }
    climateRestorePending = false;
    Draoi::HexWorld::Weather::ClimateRestoreReport report;
    Draoi::HexWorld::Weather::ClimateCodecError err;
    const uint64_t hash = Draoi::HexWorld::Weather::HashClimateCycles(climateSet);
    if (!Draoi::HexWorld::Weather::DecodeClimateState(climateRestore, hash, climateSet, climate, report, err))
    {
        // Validated at load, so this is a defensive path: the cycles keep their start-spec phases.
        DIA_LOG_ERROR(kLogChannel, "WTH: saved climate state rejected at '%s': %s; cycles keep their start phases", err.key.AsCStr(),
                      err.reason.AsCStr());
        return;
    }
    if (report.hashMismatch)
    {
        DIA_LOG_WARNING(kLogChannel, "WTH: saved climate state was made with a different climate cycles file (cycles_hash mismatch); "
                                     "the saved phases are kept for cycles that still exist");
    }
    if (report.droppedIds > 0)
    {
        DIA_LOG_WARNING(kLogChannel, "WTH: saved climate state dropped %u cycle id(s) that are not in the current climate cycles file",
                        static_cast<unsigned>(report.droppedIds));
    }
    if (report.reducedPhases > 0)
    {
        DIA_LOG_WARNING(kLogChannel, "WTH: saved climate state had %u cycle phase(s) at or past the period; reduced modulo the period",
                        static_cast<unsigned>(report.reducedPhases));
    }
    DIA_LOG_INFO(kLogChannel, "WTH: climate cycle state restored from the save (%u cycles)", static_cast<unsigned>(climate.GetCycleCount()));
}

bool WeatherHooks::InitialiseClimateFor(Draoi::HexWorld::Weather::ClimateCycles& out, const Draoi::HexWorld::Weather::WeatherTerrain& terrain,
                                        uint64_t seed, const std::vector<uint16_t>& regionOfCell)
{
    if (climateSet.cycles.Size() == 0) { return false; }
    // AC 21: the preset/bundle spec, then the module config spec, else the default (warm).
    const Draoi::HexWorld::Weather::ClimateStartSpec* chosen =
        Draoi::HexWorld::Weather::ChooseStartSpec(presetClimateStart, climateConfig.hasStart ? &climateConfig.start : nullptr);
    const Draoi::HexWorld::Weather::ClimateStartSpec warm;
    // The world's region map (empty = none known, so a REGIONS cycle fails init). Initialise does not keep the pointer.
    Dia::Core::Containers::DynamicArray<uint16_t> regions;
    const bool haveRegions = !regionOfCell.empty();
    if (haveRegions)
    {
        regions.Reserve(static_cast<unsigned int>(regionOfCell.size()));
        for (const uint16_t r : regionOfCell) { regions.Add(r); }
    }
    return out.Initialise(climateSet, terrain, chosen != nullptr ? *chosen : warm, seed, haveRegions ? &regions : nullptr);
}

void WeatherHooks::BindClimate(WeatherSimulation& working)
{
    const uint32_t revision = worldView != nullptr ? worldView->revision : 0;
    if (mClimateBound && mClimateBoundSim == &working && mClimateBoundRevision == revision && mClimateBoundEpoch == climateEpoch)
    {
        return;
    }
    mClimateBound = true;
    mClimateBoundSim = &working;
    mClimateBoundRevision = revision;
    mClimateBoundEpoch = climateEpoch;
    if (climateSet.cycles.Size() == 0)
    {
        working.SetClimate(nullptr);
        climateRestorePending = false;   // a saved block has no cycles to land on
        return;
    }
    const uint64_t seed = worldView != nullptr ? worldView->seed : 0;
    static const std::vector<uint16_t> kNoRegions;
    if (!InitialiseClimateFor(climate, working.Terrain(), seed, worldView != nullptr ? worldView->regionOfCell : kNoRegions))
    {
        working.SetClimate(nullptr);
        DIA_LOG_WARNING(kLogChannel, "WTH: climate cycles not initialised for world %u: %s; no cycles are active",
                        static_cast<unsigned>(revision), climate.GetLastError());
        if (failClimate) { failClimate("init"); }
        climateRestorePending = false;
        return;
    }
    working.SetClimate(&climate);
    ApplyClimateRestore();
    DIA_LOG_INFO(kLogChannel, "WTH: climate cycles initialised for world %u (%u cycles, seed %llu)", static_cast<unsigned>(revision),
                 static_cast<unsigned>(climate.GetCycleCount()), static_cast<unsigned long long>(seed));
}

// Runs inside the base's Capture on SimPU, before LatchInputs: a queued set is visible to this step's snapshot.
void WeatherHooks::ApplyEntry(WeatherSimulation& working, WeatherLatch&, const WeatherEntry& entry)
{
    ParamError err;
    switch (entry.kind)
    {
    case EntryKind::kSetParam:
        if (store.Set(entry.key, Json::Value(static_cast<double>(entry.value)), err))
        {
            if (paramsChanged) { paramsChanged(false); }
        }
        else { DIA_LOG_ERROR(kLogChannel, "WTH: queued set of '%s' refused at apply: %s", err.key, err.reason); }
        break;
    case EntryKind::kParamOverrides:
        if (store.ApplyPack(side.Get(entry.slot).pack, err))
        {
            if (paramsChanged) { paramsChanged(true); }
        }
        else { DIA_LOG_ERROR(kLogChannel, "WTH: queued parameter pack rejected at '%s': %s", err.key, err.reason); }
        break;
    case EntryKind::kReload:
        if (store.Reload(err))
        {
            DIA_LOG_INFO(kLogChannel, "WTH: parameter sidecar reloaded");
            if (paramsChanged) { paramsChanged(true); }
        }
        else { DIA_LOG_ERROR(kLogChannel, "WTH: parameter reload failed at '%s': %s; previous values kept", err.key, err.reason); }
        break;
    case EntryKind::kForcing:
        if (!working.AddForcing(entry.forcing)) { DIA_LOG_WARNING(kLogChannel, "WTH: forcing refused by the simulation"); }
        break;
    case EntryKind::kRegionForcing:
    {
        const std::vector<uint32_t>& cells = side.Get(entry.slot).cells;
        Dia::Core::Containers::DynamicArray<uint32_t> set;
        set.Reserve(static_cast<uint32_t>(cells.size()));
        for (uint32_t c : cells) { set.Add(c); }
        const Draoi::HexWorld::Weather::CellSetHandle handle = working.RegisterCellSet(set);
        if (handle == Draoi::HexWorld::Weather::kNoCellSet)
        {
            DIA_LOG_WARNING(kLogChannel, "WTH: region forcing refused: cell set rejected (out of range or store full)");
            break;
        }
        Draoi::HexWorld::Weather::WeatherForcing forcing = entry.forcing;
        forcing.cellSet = handle;
        if (!working.AddForcing(forcing)) { DIA_LOG_WARNING(kLogChannel, "WTH: region forcing refused by the simulation"); }
        break;
    }
    case EntryKind::kBiomeChange:
        if (!working.SetCellBiome(entry.cell, entry.biome))
        {
            DIA_LOG_WARNING(kLogChannel, "WTH: biome change for cell %u refused by the simulation", static_cast<unsigned>(entry.cell));
        }
        break;
    case EntryKind::kPreset:
        ApplyPresetEntry(working, side.Get(entry.slot).preset);
        break;
    case EntryKind::kStateReplace:
        ApplyStateReplace(working, side.Get(entry.slot).record);
        break;
    case EntryKind::kClearWindOverrides:
        working.ClearWindOverrides();
        break;
    case EntryKind::kCycleChange:
        ApplyCycleChange(working, entry);
        break;
    default:
        break;
    }
}

namespace
{
    // Readers over the sim's owned terrain; preset selectors resolve against these (SimPU, between steps).
    float TerrainElevation(const void* ctx, uint32_t c)
    {
        return static_cast<const Draoi::HexWorld::Weather::WeatherTerrain*>(ctx)->elevation[c];
    }
    float TerrainLatitude(const void* ctx, uint32_t c)
    {
        return static_cast<const Draoi::HexWorld::Weather::WeatherTerrain*>(ctx)->latitude[c];
    }
    float TerrainWaterSource(const void* ctx, uint32_t c)
    {
        return static_cast<float>(static_cast<uint8_t>(
            static_cast<const Draoi::HexWorld::Weather::WeatherTerrain*>(ctx)->waterSource[c]));
    }
    float TerrainBiomeIndex(const void* ctx, uint32_t c)
    {
        return static_cast<float>(static_cast<const Draoi::HexWorld::Weather::WeatherTerrain*>(ctx)->biome[c]);
    }

    // biome.tag.<name>: one context per registry tag (stack array in ApplyPresetEntry; readers only live during Resolve).
    struct BiomeTagCtx
    {
        const Draoi::HexWorld::Weather::WeatherTerrain* terrain = nullptr;
        const Draoi::HexWorld::BiomeRegistry* registry = nullptr;
        Draoi::HexWorld::TagId tag = Draoi::HexWorld::kNoTag;
    };
    bool BiomeHasTag(const void* ctx, uint32_t c)
    {
        const BiomeTagCtx* t = static_cast<const BiomeTagCtx*>(ctx);
        return t->registry->HasTag(t->terrain->biome[c], t->tag);
    }
}

void WeatherHooks::ApplyPresetEntry(WeatherSimulation& working, WeatherPreset& preset)
{
    using namespace Draoi::HexWorld;
    if (registry == nullptr)
    {
        DIA_LOG_ERROR(kLogChannel, "WTH: preset '%s' not applied: no biome registry", preset.name.AsCStr());
        return;
    }
    const Draoi::HexWorld::Weather::WeatherTerrain& terrain = working.Terrain();
    WorldCellFields fields;
    const Dia::Core::StringCRC slot("terrain");
    FieldReader reader;
    reader.ctx = &terrain;
    reader.getFloat = &TerrainElevation;
    fields.Register(slot, Dia::Core::StringCRC("elevation"), reader);
    reader.getFloat = &TerrainLatitude;
    fields.Register(slot, Dia::Core::StringCRC("latitude"), reader);
    reader.getFloat = &TerrainWaterSource;
    fields.Register(slot, Dia::Core::StringCRC("water_source"), reader);
    const Dia::Core::StringCRC biomeSlot("biome");
    reader.getFloat = &TerrainBiomeIndex;
    fields.Register(biomeSlot, Dia::Core::StringCRC("index"), reader);
    const uint32_t tagCount = BiomeRegistry::TagCount();
    std::vector<BiomeTagCtx> tagCtx(tagCount);
    for (uint32_t t = 0; t < tagCount; ++t)
    {
        tagCtx[t].terrain = &terrain;
        tagCtx[t].registry = registry;
        tagCtx[t].tag = static_cast<TagId>(t);
        FieldReader tagReader{};
        tagReader.ctx = &tagCtx[t];
        tagReader.getBool = &BiomeHasTag;
        char name[96];
        snprintf(name, sizeof(name), "tag.%s", BiomeRegistry::TagName(static_cast<TagId>(t)));
        fields.Register(biomeSlot, Dia::Core::StringCRC(name), tagReader);
    }

    SelectorError se;
    const Dia::Geometry2D::HexTopology topo(static_cast<int>(terrain.width), static_cast<int>(terrain.height));
    if (!preset.selectors.Resolve(fields, topo, se))
    {
        DIA_LOG_ERROR(kLogChannel, "WTH: preset '%s' not applied: selectors failed to resolve (%s: %s)",
                      preset.name.AsCStr(), se.item.AsCStr(), se.reason.AsCStr());
        return;
    }
    // Cycles bind first (as for a queued cycle change), so the preset's reset and climate block land on an initialised set. With no
    // cycles loaded there is nothing to reset; a block that lists cycles is then ignored with a warning.
    BindClimate(working);
    Draoi::HexWorld::Weather::ClimateCycles* presetCycles = climateSet.cycles.Size() > 0 ? &climate : nullptr;
    if (presetCycles == nullptr && preset.cycles.Size() > 0)
    {
        DIA_LOG_WARNING(kLogChannel, "WTH: preset '%s' lists %u climate cycle(s) but no cycles are loaded; the block is ignored",
                        preset.name.AsCStr(), static_cast<unsigned>(preset.cycles.Size()));
    }
    Draoi::HexWorld::Weather::WeatherParameters snapshot;
    SnapshotParameters(snapshot);
    // Atomic: validate the scenario first (no mutation), so a preset the simulation would refuse never applies its pack.
    const Draoi::HexWorld::Weather::PresetResult check = Draoi::HexWorld::Weather::ApplyPreset(
        working, preset, snapshot, *registry, preset.selectors, nullptr, nullptr, presetCycles, nullptr, true);
    if (!check.ok)
    {
        DIA_LOG_ERROR(kLogChannel, "WTH: preset '%s' not applied at %s: %s", preset.name.AsCStr(),
                      check.error.key.AsCStr(), check.error.reason.AsCStr());
        return;
    }
    // The pack goes through the store's single preset slot (replaces the previous preset's pack; a preset without one clears
    // it; atomic, keeps the probe in sync). A rejected pack rejects the preset.
    if (store.IsLoaded() && (!preset.parameters.isNull() || store.HasPresetPack()))
    {
        ParamError perr;
        if (!store.SetPresetPack(preset.parameters, perr))
        {
            DIA_LOG_ERROR(kLogChannel, "WTH: preset '%s' not applied: parameter pack rejected at '%s': %s",
                          preset.name.AsCStr(), perr.key, perr.reason);
            return;
        }
        if (paramsChanged) { paramsChanged(true); }
        SnapshotParameters(snapshot);   // the pack's values drive the reseed
    }
    const Draoi::HexWorld::Weather::PresetResult result = Draoi::HexWorld::Weather::ApplyPreset(
        working, preset, snapshot, *registry, preset.selectors, nullptr, nullptr, presetCycles);
    if (!result.ok)
    {
        DIA_LOG_ERROR(kLogChannel, "WTH: preset '%s' not applied at %s: %s", preset.name.AsCStr(),
                      result.error.key.AsCStr(), result.error.reason.AsCStr());
        return;
    }
    ++commitCount;   // the preset rewrote the committed fields
    ClearBook("preset load");   // the book described the old state (AC 32)
    DIA_LOG_INFO(kLogChannel, "WTH: preset '%s' applied", preset.name.AsCStr());
}

// Mirrors the preset path: reseed (clears the working set, totals and handoff; forcings stay), then the saved record
// overwrites the committed fields, week and biomes. The record is validated up front so a refusal changes nothing.
void WeatherHooks::ApplyStateReplace(WeatherSimulation& working, const WeatherStateRecord& record)
{
    const Draoi::HexWorld::Weather::WeatherTerrain& terrain = working.Terrain();
    const uint32_t cells = terrain.biome.Size();
    if (registry == nullptr)
    {
        DIA_LOG_WARNING(kLogChannel, "WTH: state replace refused: no biome registry");
        return;
    }
    if (record.fields.CellCount() != cells || record.biomes.Size() != cells || record.width != terrain.width
        || record.height != terrain.height)
    {
        DIA_LOG_WARNING(kLogChannel, "WTH: state replace refused: record has %u cells (%ux%u), the world has %u (%ux%u)",
                        static_cast<unsigned>(record.fields.CellCount()), static_cast<unsigned>(record.width),
                        static_cast<unsigned>(record.height), static_cast<unsigned>(cells),
                        static_cast<unsigned>(terrain.width), static_cast<unsigned>(terrain.height));
        return;
    }
    Draoi::HexWorld::Weather::WeatherParameters snapshot;
    SnapshotParameters(snapshot);
    const Season season = static_cast<Season>((record.week / kWeeksPerSeason) % kSeasonsPerYear);
    if (!working.Reseed(season, snapshot, *registry, nullptr))
    {
        DIA_LOG_WARNING(kLogChannel, "WTH: state replace refused: reseed failed");
        return;
    }
    if (!working.RestoreCommitted(record.week, record.fields, record.biomes))
    {
        DIA_LOG_ERROR(kLogChannel, "WTH: state replace: restore failed after reseed, the committed state is the reseeded one");
        ++commitCount;
        return;
    }
    ++commitCount;
    ++stateReplaceCount;
    DIA_LOG_INFO(kLogChannel, "WTH: state replace applied (week %u)", static_cast<unsigned>(record.week));
}

void WeatherHooks::RunStep(WeatherSimulation& working, const WeatherLatch&, Dia::ParallelExecutor::IParallelExecutor& executor)
{
    stepRunning = true;
    working.Run(executor);
    stepRunning = false;
}

void WeatherHooks::CommitSim(WeatherSimulation& sim, uint32_t stepDay)
{
    DIA_TRACE_ZONE("WeatherStage::Commit", Dia::Observation::Trace::Category::kNone);
    sim.Commit(stepDay);
    sim.SetCommittedWeek(WeekOf(stepDay));
    ++commitCount;
    Dia::Core::Containers::DynamicArray<Draoi::HexWorld::Weather::InfluenceInfo> expired;
    book.Age(stepDay, &expired);   // once per applied step; a discarded step never reaches here
    if (expired.Size() > 0) { ReapInfluenceModifiers(); }
    for (uint32_t i = 0; i < expired.Size(); ++i)
    {
        DIA_LOG_INFO(kLogChannel, "WTH: influence %u expired (kind %s, source %s/%u)", static_cast<unsigned>(expired[i].id),
                     static_cast<const char*>(expired[i].desc.kind), static_cast<const char*>(expired[i].desc.source.system),
                     static_cast<unsigned>(expired[i].desc.source.entity));
    }
}

void WeatherHooks::ClearBook(const char* why)
{
    ClearInfluenceModifiers();
    if (book.Count() == 0) { return; }
    DIA_LOG_INFO(kLogChannel, "WTH: influence book cleared (%u influences) for %s", static_cast<unsigned>(book.Count()), why);
    book.Clear();
}

bool WeatherHooks::RestoreCommitted(WeatherSimulation& sim, const Json::Value& record)
{
    DIA_PROFILE_SCOPE("Weather.RestoreCommitted", Dia::Observation::Profile::Category::kNone);
    if (saveSpec == nullptr || registry == nullptr)
    {
        DIA_LOG_ERROR(kLogChannel, "WTH: restore has no record spec or biome registry, discarding the saved weather");
        return false;
    }
    WeatherRecord rec;
    Draoi::HexWorld::SaveError err;
    if (!DecodeRecord(record, *saveSpec, *registry, rec, err) || !rec.ready)
    {
        DIA_LOG_ERROR(kLogChannel, "WTH: saved weather could not be decoded at '%s': %s", err.field.AsCStr(), err.reason.AsCStr());
        return false;
    }
    // The influence block (absent in an older save: an empty book). Decoded before the sim is touched.
    Draoi::HexWorld::Weather::InfluenceBookState influences;
    if (record.isMember("influences"))
    {
        Draoi::HexWorld::Weather::WeatherParameters snapshot;
        SnapshotParameters(snapshot);
        Draoi::HexWorld::Weather::InfluenceCodecError ierr;
        if (!Draoi::HexWorld::Weather::DecodeInfluences(record["influences"], rec.fields.CellCount(),
                                                        Draoi::HexWorld::Weather::RulesFrom(snapshot), catalogue, influences, ierr))
        {
            DIA_LOG_ERROR(kLogChannel, "WTH: saved influences could not be decoded at '%s': %s, discarding the saved weather",
                          ierr.key.AsCStr(), ierr.reason.AsCStr());
            return false;
        }
    }
    if (!sim.RestoreCommitted(rec.week, rec.fields, rec.biomes))
    {
        DIA_LOG_ERROR(kLogChannel, "WTH: saved weather does not fit the simulation, discarding it");
        return false;
    }
    if (!book.Restore(influences))
    {
        DIA_LOG_ERROR(kLogChannel, "WTH: saved influences do not fit the book, discarding the saved weather");
        return false;
    }
    // Live restored entries get their kind's parameter effects back, so the run matches one that was never saved.
    ClearInfluenceModifiers();
    ApplyInfluenceModifiers();
    // The restored book belongs to the current world: the announce that follows must not clear it. New influences are
    // stamped with the day of the restored step.
    if (worldView != nullptr) { bookRevision = worldView->revision; }
    if (record["step_day"].isIntegral()) { lastCaptureDay = static_cast<uint32_t>(record["step_day"].asUInt64()); }
    ++commitCount;
    climateRestore = record.isMember("climate") ? record["climate"] : Json::Value();   // absent = no active cycles
    climateRestorePending = true;
    ++climateEpoch;   // a restored sim is a new sim: BindClimate runs again at its first Capture
    return true;
}

void WeatherHooks::WritePendingFields(Json::Value& blob, const WeatherSimulation& sim)
{
    WriteWeatherFieldArrays(blob, sim.GetWorkingFields());
}

bool WeatherHooks::RestorePending(WeatherSimulation& sim, const Json::Value& blob, const Json::Value&)
{
    DIA_PROFILE_SCOPE("Weather.RestorePending", Dia::Observation::Profile::Category::kNone);
    if (blob["step_day"].isIntegral()) { lastCaptureDay = static_cast<uint32_t>(blob["step_day"].asUInt64()); }
    if (!blob["cell_count"].isUInt())
    {
        DIA_LOG_ERROR(kLogChannel, "WTH: pending blob has no cell_count, discarding the in-flight step");
        return false;
    }
    Draoi::HexWorld::Weather::WeatherFields fields;
    if (!ReadWeatherFieldArrays(blob, blob["cell_count"].asUInt(), fields) || !sim.RestoreCompleted(fields))
    {
        DIA_LOG_ERROR(kLogChannel, "WTH: pending blob does not fit the simulation, discarding the in-flight step");
        return false;
    }
    return true;
}

void WeatherHooks::PublishCommit(const WeatherSimulation& committed, uint32_t stepDay)
{
    if (publishWeather)
    {
        publishWeather(WeekOf(stepDay), static_cast<Season>(SeasonOf(stepDay) % kSeasonsPerYear));
    }
    if (onCommitted) { onCommitted(committed, WeekOf(stepDay)); }
}

WeatherStage::WeatherStage()
    : Detail::HooksHolder()
    , WeatherStageBase(hooks, World::kWeather, kLogChannel, &CauseTextRaw)
{
    hooks.worldView = &GetWorld();
    hooks.reportDegraded = [this](const char* cause) { ReportDegradedCause(cause); };
    hooks.clearDegraded = [this]() { ClearDegradedCause(); };
    hooks.reloadKinds = [this]() { mRecords.ApplyReload(); };
    hooks.reloadClimate = [this]() { ReloadClimate(); };
    hooks.failClimate = [this](const char* reason) {
        FailStage(reason, static_cast<uint32_t>(::CoW::Weather::CauseCode::kClimateCyclesFault));
    };
    mRecords.SetListFn([this]() {
        std::vector<std::string> ids;
        for (uint32_t i = 0; i < hooks.catalogue.Count(); ++i) { ids.push_back(hooks.catalogue.At(i).idText.AsCStr()); }
        return ids;
    });
    mRecords.SetReloadEnqueue([this]() { return QueueReloadInfluenceKinds(); });
    mRecords.SetReloadFn([this]() { return ReloadInfluenceKinds(); });
    mRecords.SetHealthFn([this](bool failing, const std::string& text) {
        if (failing)
        {
            mKindsError = text;
            FailStage(mKindsReason.c_str(), static_cast<uint32_t>(::CoW::Weather::CauseCode::kInfluenceKindsFault));
        }
        else
        {
            mKindsError.clear();
            RecoverStage(static_cast<uint32_t>(::CoW::Weather::CauseCode::kInfluenceKindsFault));
        }
    });
    hooks.paramsChanged = [this](bool reloadOrPack) {
        SetCurrentParamsHash(hooks.store.Hash());
        if (reloadOrPack) { NotifyParamsReloaded(); }
    };
}

bool WeatherStage::LoadParameters(IWeatherSidecarSource& source, const std::vector<Json::Value>& packs, ParamError& err)
{
    if (hooks.registry == nullptr)
    {
        err.Set("registry", "no biome registry to load the parameter sidecar against");
    }
    else
    {
        hooks.store.SetActivePacks(packs);
        if (hooks.store.Load(source, *hooks.registry, err))
        {
            SetCurrentParamsHash(hooks.store.Hash());
            DIA_LOG_INFO(kLogChannel, "WTH: parameter sidecar loaded");
            return true;
        }
    }
    FailStage(err.key, static_cast<uint32_t>(::CoW::Weather::CauseCode::kParameterFault));
    DIA_LOG_ERROR(kLogChannel, "WTH: parameter fault at '%s': %s (%s); stage is Failing, no fallback", err.key, err.reason,
                  ::CoW::Weather::CauseText(::CoW::Weather::CauseCode::kParameterFault));
    return false;
}

namespace
{
// The kind loader's view of the weather parameter file: a key must exist and the op must be legal for its kind.
class ParamFileLegality : public Draoi::HexWorld::Weather::IParamLegality
{
public:
    explicit ParamFileLegality(const Dia::Attribute::ParameterFile* file) : mFile(file) {}
    bool IsLegal(const char* key, Draoi::HexWorld::Weather::KindParameterOp op, float value,
                 Dia::Core::Containers::String256& why) const override
    {
        using Draoi::HexWorld::Weather::KindParameterOp;
        using Dia::Attribute::AttributeKind;
        if (mFile == nullptr || !mFile->IsLoaded())
        {
            why.SetText("no weather parameter file is loaded to check this key against");
            return false;
        }
        const Dia::Attribute::AttributeDefinition* def = mFile->Schema().FindAttribute(Dia::Core::StringCRC(key));
        if (def == nullptr) { why.SetText("unknown weather parameter key"); return false; }
        if (op != KindParameterOp::Override)
        {
            if (def->kind != AttributeKind::Float && def->kind != AttributeKind::Int)
            {
                why.SetText("add and multiply are legal only on float and int parameters");
                return false;
            }
            return true;
        }
        const bool whole = value == std::floor(value);
        switch (def->kind)
        {
        case AttributeKind::Bool:
            if (value != 0.0f && value != 1.0f) { why.SetText("override value for a bool parameter must be 0 or 1"); return false; }
            break;
        case AttributeKind::Enum:
            if (!whole || value < 0.0f || value >= static_cast<float>(def->enumIdCount))
            {
                why.SetText("override value for an enum parameter must be an in-range ordinal");
                return false;
            }
            break;
        case AttributeKind::Int:
            if (!whole) { why.SetText("override value for an int parameter must be a whole number"); return false; }
            break;
        default: break;
        }
        return true;
    }
private:
    const Dia::Attribute::ParameterFile* mFile;
};
}

bool WeatherStage::ReadKinds(IWeatherSidecarSource& data, IWeatherSidecarSource& sidecar, const char* fileName,
                             Draoi::HexWorld::Weather::InfluenceKindCatalogue& into, Draoi::HexWorld::Weather::InfluenceKindError& kerr)
{
    auto fail = [&](const char* record, const char* field, const char* reason) {
        kerr.file = Dia::Core::Containers::String256(fileName != nullptr ? fileName : "influence_kinds");
        kerr.record = Dia::Core::Containers::String64(record);
        kerr.field = Dia::Core::Containers::String64(field);
        kerr.reason = Dia::Core::Containers::String256(reason);
    };
    auto parse = [](const std::string& text, Json::Value& out) {
        Json::CharReaderBuilder builder;
        std::string errs;
        std::istringstream in(text);
        return Json::parseFromStream(builder, in, &out, &errs);
    };
    std::string dataText, sidecarText, readError;
    Json::Value dataJson, sidecarJson;
    if (!data.Read(dataText, readError)) { fail("", "", readError.c_str()); return false; }
    if (!sidecar.Read(sidecarText, readError)) { fail("", "sidecar", readError.c_str()); return false; }
    if (!parse(dataText, dataJson)) { fail("", "", "not valid JSON"); return false; }
    if (!parse(sidecarText, sidecarJson)) { fail("", "sidecar", "sidecar is not valid JSON"); return false; }
    const ParamFileLegality legality(hooks.store.File());
    return into.Load(dataJson, sidecarJson, fileName, kerr, &legality);
}

void WeatherHooks::ApplyInfluenceModifiers()
{
    Dia::Attribute::ParameterFile* file = store.IsLoaded() ? store.File() : nullptr;
    if (file != modifierFile)
    {
        appliedModifiers.clear();   // a re-Load replaced the file: the old handles died with it
        modifierFile = file;
    }
    if (file == nullptr) { return; }
    Dia::Core::Containers::DynamicArray<Draoi::HexWorld::Weather::InfluenceInfo> live;
    book.List(live);
    for (uint32_t i = 0; i < live.Size(); ++i)
    {
        const Draoi::HexWorld::Weather::InfluenceInfo& info = live[i];
        const Draoi::HexWorld::Weather::InfluenceKindRow* row = catalogue.Find(info.desc.kind);
        if (row == nullptr || row->parameterCount == 0) { continue; }
        bool has = false;
        for (const AppliedModifiers& a : appliedModifiers) { if (a.id == info.id) { has = true; break; } }
        if (has) { continue; }
        AppliedModifiers applied;
        applied.id = info.id;
        for (uint32_t p = 0; p < row->parameterCount; ++p)
        {
            const Draoi::HexWorld::Weather::KindParameter& kp = row->parameters[p];
            Dia::Attribute::AttributeModifier mod;
            mod.modifier_name = Dia::Core::StringCRC("weather.influence");
            mod.attribute_name = kp.keyId;
            mod.operation = kp.op == Draoi::HexWorld::Weather::KindParameterOp::Add ? Dia::Attribute::ModifierOperation::Add
                          : kp.op == Draoi::HexWorld::Weather::KindParameterOp::Multiply ? Dia::Attribute::ModifierOperation::Multiply
                          : Dia::Attribute::ModifierOperation::Override;
            mod.value = kp.value;
            mod.when_condition[0] = '\0';
            const Dia::Attribute::ModifierHandle handle = file->Values().AddModifier(mod);
            if (handle.IsValid()) { applied.handles.push_back(handle); }
            else
            {
                DIA_LOG_WARNING(kLogChannel, "WTH: influence %u kind %s: parameter effect on '%s' was refused by the parameter file",
                                static_cast<unsigned>(info.id), row->idText.AsCStr(), kp.key.AsCStr());
            }
        }
        appliedModifiers.push_back(applied);
    }
}

void WeatherHooks::ReapInfluenceModifiers()
{
    if (appliedModifiers.empty()) { return; }
    Dia::Attribute::ParameterFile* file = store.IsLoaded() ? store.File() : nullptr;
    Dia::Core::Containers::DynamicArray<Draoi::HexWorld::Weather::InfluenceInfo> live;
    book.List(live);
    for (size_t a = 0; a < appliedModifiers.size();)
    {
        bool stillLive = false;
        for (uint32_t i = 0; i < live.Size(); ++i) { if (live[i].id == appliedModifiers[a].id) { stillLive = true; break; } }
        if (stillLive) { ++a; continue; }
        if (file != nullptr && file == modifierFile)
        {
            for (const Dia::Attribute::ModifierHandle& h : appliedModifiers[a].handles) { file->Values().RemoveModifier(h); }
        }
        appliedModifiers.erase(appliedModifiers.begin() + static_cast<std::ptrdiff_t>(a));
    }
}

void WeatherHooks::ClearInfluenceModifiers()
{
    Dia::Attribute::ParameterFile* file = store.IsLoaded() ? store.File() : nullptr;
    if (file != nullptr && file == modifierFile)
    {
        for (const AppliedModifiers& a : appliedModifiers)
        {
            for (const Dia::Attribute::ModifierHandle& h : a.handles) { file->Values().RemoveModifier(h); }
        }
    }
    appliedModifiers.clear();
}

uint32_t WeatherHooks::InfluenceModifierCount() const
{
    uint32_t n = 0;
    for (const AppliedModifiers& a : appliedModifiers) { n += static_cast<uint32_t>(a.handles.size()); }
    return n;
}

bool WeatherStage::LoadInfluenceKinds(IWeatherSidecarSource& data, IWeatherSidecarSource& sidecar, const char* fileName)
{
    mKindsData = &data;
    mKindsSidecar = &sidecar;
    mKindsFile = fileName != nullptr ? fileName : "influence_kinds";
    Draoi::HexWorld::Weather::InfluenceKindError kerr;
    if (ReadKinds(data, sidecar, fileName, hooks.catalogue, kerr))
    {
        mKindsError.clear();
        DIA_LOG_INFO(kLogChannel, "WTH: influence kinds loaded (%u kinds)", static_cast<unsigned>(hooks.catalogue.Count()));
        return true;
    }
    char reason[96];
    std::snprintf(reason, sizeof(reason), "%s.%s", kerr.record.AsCStr(), kerr.field.AsCStr());
    mKindsError = kerr.Message().AsCStr();
    FailStage(reason, static_cast<uint32_t>(::CoW::Weather::CauseCode::kInfluenceKindsFault));
    DIA_LOG_ERROR(kLogChannel, "WTH: influence kinds fault: %s (file '%s', record '%s', field '%s'); stage is Failing, no fallback",
                  kerr.reason.AsCStr(), kerr.file.AsCStr(), kerr.record.AsCStr(), kerr.field.AsCStr());
    return false;
}

bool WeatherStage::QueueReloadInfluenceKinds()
{
    WeatherEntry entry;
    entry.kind = EntryKind::kReloadKinds;
    return Push(entry, false);
}

// Applied inside Capture on SimPU. Strict: the live catalogue changes only when the file loads and no kind a live influence
// uses is removed. Live entries never read the catalogue (they carry latched numbers), so a successful reload only changes
// later adds.
Debug::RecordReloadResult WeatherStage::ReloadInfluenceKinds()
{
    Debug::RecordReloadResult result;
    result.error.file = mKindsFile;
    if (mKindsData == nullptr || mKindsSidecar == nullptr)
    {
        result.ok = false;
        result.error.text = "the influence kinds were never loaded, so there is no file to reload";
        mKindsReason = "sources.none";
        return result;
    }
    Draoi::HexWorld::Weather::InfluenceKindCatalogue next = hooks.catalogue;
    Draoi::HexWorld::Weather::InfluenceKindError kerr;
    if (!ReadKinds(*mKindsData, *mKindsSidecar, mKindsFile.c_str(), next, kerr))
    {
        result.ok = false;
        result.error.record = kerr.record.AsCStr();
        result.error.field = kerr.field.AsCStr();
        result.error.text = kerr.reason.AsCStr();
        mKindsReason = result.error.record + "." + result.error.field;
        return result;
    }
    Draoi::HexWorld::Weather::InfluenceKindInUse use;
    if (Draoi::HexWorld::Weather::FindRemovedKindInUse(hooks.catalogue, next, hooks.book, use))
    {
        std::string ids;
        for (uint32_t i = 0; i < use.ids.Size(); ++i) { ids += (i == 0 ? "" : ", ") + std::to_string(use.ids[i]); }
        result.ok = false;
        result.error.record = use.kindText.AsCStr();
        result.error.field = "kind";
        result.error.text = "kind '" + result.error.record + "' is still used by influences " + ids + "; remove them before removing the kind";
        mKindsReason = result.error.record + ".kind";
        return result;
    }
    hooks.catalogue = next;
    for (uint32_t i = 0; i < next.Count(); ++i) { result.ids.push_back(next.At(i).idText.AsCStr()); }
    DIA_LOG_INFO(kLogChannel, "WTH: influence kinds reloaded (%u kinds)", static_cast<unsigned>(next.Count()));
    return result;
}

// Reads both climate files and parses them. false + `error` for an unreadable sidecar or text that is not JSON; a data file
// that cannot be read at all sets `dataMissing` (the file is optional: no cycles, not an error) and returns false.
bool WeatherStage::ReadClimateSources(IWeatherSidecarSource& data, IWeatherSidecarSource& sidecar, Json::Value& dataJson,
                                      Json::Value& sidecarJson, bool& dataMissing, std::string& error)
{
    auto parse = [](const std::string& text, Json::Value& out) {
        Json::CharReaderBuilder builder;
        std::string errs;
        std::istringstream in(text);
        return Json::parseFromStream(builder, in, &out, &errs);
    };
    dataMissing = false;
    std::string dataText, sidecarText;
    if (!data.Read(dataText, error)) { dataMissing = true; return false; }
    if (!sidecar.Read(sidecarText, error)) { error = "sidecar: " + error; return false; }
    if (!parse(dataText, dataJson)) { error = "not valid JSON"; return false; }
    if (!parse(sidecarText, sidecarJson)) { error = "sidecar is not valid JSON"; return false; }
    return true;
}

Draoi::HexWorld::Weather::ClimateCycleLoadStatus WeatherStage::LoadClimateCycles(IWeatherSidecarSource& data, IWeatherSidecarSource& sidecar,
                                                                                const char* fileName)
{
    using namespace Draoi::HexWorld::Weather;
    mClimateData = &data;
    mClimateSidecar = &sidecar;
    mClimateFile = fileName != nullptr ? fileName : "climate_cycles";
    hooks.climateSet.cycles.RemoveAll();   // strict: a fault leaves no active cycles
    ++hooks.climateEpoch;
    Json::Value dataJson, sidecarJson;
    bool missing = false;
    std::string readError;
    ClimateCycleError cerr;
    if (!ReadClimateSources(data, sidecar, dataJson, sidecarJson, missing, readError))
    {
        if (missing)
        {
            mClimateError.clear();
            DIA_LOG_INFO(kLogChannel, "WTH: climate cycles file '%s' not found (%s); no climate cycles", mClimateFile.c_str(), readError.c_str());
            hooks.RegisterCycleGauges();   // the set is empty: unregisters any earlier gauges
            return ClimateCycleLoadStatus::Missing;
        }
        cerr.file = Dia::Core::Containers::String256(mClimateFile.c_str());
        cerr.reason = Dia::Core::Containers::String256(readError.c_str());
    }
    else if (Draoi::HexWorld::Weather::LoadClimateCycles(dataJson, sidecarJson, mClimateFile.c_str(), hooks.climateSet, cerr))
    {
        mClimateError.clear();
        DIA_LOG_INFO(kLogChannel, "WTH: climate cycles loaded (%u cycles from '%s')", static_cast<unsigned>(hooks.climateSet.cycles.Size()),
                     mClimateFile.c_str());
        hooks.RegisterCycleGauges();
        return ClimateCycleLoadStatus::Loaded;
    }
    hooks.climateSet.cycles.RemoveAll();
    hooks.RegisterCycleGauges();
    mClimateError = cerr.Message().AsCStr();
    FailStage(cerr.path.AsCStr()[0] != '\0' ? cerr.path.AsCStr() : "file", static_cast<uint32_t>(::CoW::Weather::CauseCode::kClimateCyclesFault));
    DIA_LOG_ERROR(kLogChannel, "WTH: climate cycles fault: %s (file '%s', path '%s'); stage is Failing, no active cycles",
                  cerr.reason.AsCStr(), cerr.file.AsCStr(), cerr.path.AsCStr());
    return ClimateCycleLoadStatus::Invalid;
}

bool WeatherStage::QueueReloadClimateCycles()
{
    WeatherEntry entry;
    entry.kind = EntryKind::kReloadClimate;
    return Push(entry, false);
}

bool WeatherStage::QueueCycleChange(const CycleChange& change)
{
    const Draoi::HexWorld::Weather::ClimateCycleSet& set = hooks.climateSet;
    const char* idText = change.id.AsChar();
    const Draoi::HexWorld::Weather::ClimateCycleDef* def = nullptr;
    for (uint32_t i = 0; i < set.cycles.Size(); ++i)
    {
        if (set.cycles[i].id == change.id) { def = &set.cycles[i]; break; }
    }
    if (def == nullptr || std::strlen(idText) >= kEntryKeyCapacity)
    {
        DIA_LOG_WARNING(kLogChannel, "WTH: cycle change refused: unknown cycle id '%s' (%u cycles loaded)", idText,
                        static_cast<unsigned>(set.cycles.Size()));
        return false;
    }
    uint32_t value = change.value;
    const bool usesValue = change.kind == CycleChangeKind::Pin || change.kind == CycleChangeKind::Start;
    if (usesValue && def->periodDays > 0 && value >= def->periodDays)
    {
        const uint32_t reduced = value % def->periodDays;
        DIA_LOG_WARNING(kLogChannel, "WTH: cycle change for '%s': value %u reduced to %u (period %u days)", idText,
                        static_cast<unsigned>(value), static_cast<unsigned>(reduced), static_cast<unsigned>(def->periodDays));
        value = reduced;
    }
    WeatherEntry entry;
    entry.kind = EntryKind::kCycleChange;
    std::snprintf(entry.key, sizeof(entry.key), "%s", idText);
    entry.cycleKind = change.kind;
    entry.cycleValue = value;
    return Push(entry, false);
}

// Applied inside Capture on SimPU (ApplyEntryAlways), before the step latches. Strict (R1): the live set changes only when the
// file loads whole; any fault keeps the previous set, fails the stage and a later good reload recovers it.
void WeatherStage::ReloadClimate()
{
    using namespace Draoi::HexWorld::Weather;
    ClimateCycleError cerr;
    cerr.file = Dia::Core::Containers::String256(mClimateFile.c_str());
    bool ok = false;
    if (mClimateData == nullptr || mClimateSidecar == nullptr)
    {
        cerr.reason = Dia::Core::Containers::String256("the climate cycles were never loaded, so there is no file to reload");
    }
    else
    {
        Json::Value dataJson, sidecarJson;
        bool missing = false;
        std::string readError;
        if (!ReadClimateSources(*mClimateData, *mClimateSidecar, dataJson, sidecarJson, missing, readError))
        {
            cerr.reason = Dia::Core::Containers::String256(readError.c_str());
        }
        else
        {
            ok = ReloadClimateCycles(dataJson, sidecarJson, mClimateFile.c_str(), hooks.climateSet, cerr);
        }
    }
    if (ok)
    {
        mClimateError.clear();
        RecoverStage(static_cast<uint32_t>(::CoW::Weather::CauseCode::kClimateCyclesFault));
        ++hooks.climateEpoch;   // the weights and start phases are rebuilt at this Capture, before the week latches
        hooks.RegisterCycleGauges();   // a cycle the new file removed loses its gauge; an added one gains one
        DIA_LOG_INFO(kLogChannel, "WTH: climate cycles reloaded (%u cycles)", static_cast<unsigned>(hooks.climateSet.cycles.Size()));
        return;
    }
    mClimateError = cerr.Message().AsCStr();
    FailStage(cerr.path.AsCStr()[0] != '\0' ? cerr.path.AsCStr() : "file", static_cast<uint32_t>(::CoW::Weather::CauseCode::kClimateCyclesFault));
    DIA_LOG_ERROR(kLogChannel, "WTH: climate cycles reload failed: %s (file '%s', path '%s'); previous %u cycles kept, stage is Failing",
                  cerr.reason.AsCStr(), cerr.file.AsCStr(), cerr.path.AsCStr(), static_cast<unsigned>(hooks.climateSet.cycles.Size()));
}

bool WeatherStage::RemoveInfluence(Draoi::HexWorld::Weather::InfluenceId id)
{
    Dia::Core::Containers::DynamicArray<Draoi::HexWorld::Weather::InfluenceInfo> live;
    hooks.book.List(live);
    const Draoi::HexWorld::Weather::InfluenceInfo* found = nullptr;
    for (uint32_t i = 0; i < live.Size(); ++i) { if (live[i].id == id) { found = &live[i]; break; } }
    if (found == nullptr || !hooks.book.Remove(id)) { return false; }
    hooks.ReapInfluenceModifiers();
    DIA_LOG_INFO(kLogChannel, "WTH: influence %u removed (kind %s, source %s/%u)", static_cast<unsigned>(id),
                 static_cast<const char*>(found->desc.kind), static_cast<const char*>(found->desc.source.system),
                 static_cast<unsigned>(found->desc.source.entity));
    return true;
}

uint32_t WeatherStage::RemoveInfluencesBySource(Dia::Core::StringCRC system)
{
    const uint32_t removed = hooks.book.RemoveBySource(system);
    if (removed > 0)
    {
        hooks.ReapInfluenceModifiers();
        DIA_LOG_INFO(kLogChannel, "WTH: %u influences removed for source %s", static_cast<unsigned>(removed),
                     static_cast<const char*>(system));
    }
    return removed;
}

Draoi::HexWorld::Weather::InfluenceResult WeatherStage::AddInfluence(const Draoi::HexWorld::Weather::InfluenceDesc& desc)
{
    DIA_TRACE_ZONE("WeatherStage::AddInfluence", Dia::Observation::Trace::Category::kNone);
    const bool ready = IsReady();
    const WorldStep::WorldView& world = GetWorld();
    const uint32_t cellCount = world.present ? world.width * world.height : 0;
    Draoi::HexWorld::Weather::WeatherParameters params;
    hooks.SnapshotParameters(params);
    const Draoi::HexWorld::Weather::InfluenceResult result =
        hooks.book.Add(desc, hooks.lastCaptureDay, Draoi::HexWorld::Weather::RulesFrom(params), hooks.catalogue, cellCount, ready);
    if (!result.Ok())
    {
        hooks.CountReject(desc.source.system);
        ++hooks.influencesRejected;   // published once per applied step by the module (SD-PERF-7)
        DIA_LOG_WARNING(kLogChannel, "WTH: influence refused (%s) from source %s/%u, kind %s",
                        Draoi::HexWorld::Weather::InfluenceRejectReasonName(result.reason),
                        static_cast<const char*>(desc.source.system), static_cast<unsigned>(desc.source.entity),
                        static_cast<const char*>(desc.kind));
    }
    else
    {
        DIA_LOG_INFO(kLogChannel, "WTH: influence %u added (kind %s, source %s/%u, %u weeks)", static_cast<unsigned>(result.id),
                     static_cast<const char*>(desc.kind), static_cast<const char*>(desc.source.system),
                     static_cast<unsigned>(desc.source.entity), static_cast<unsigned>(desc.lifetimeWeeks));
    }
    return result;
}

Draoi::HexWorld::Weather::InfluenceRules WeatherStage::GetInfluenceRules() const
{
    Draoi::HexWorld::Weather::WeatherParameters params;
    hooks.SnapshotParameters(params);
    return Draoi::HexWorld::Weather::RulesFrom(params);
}

bool WeatherStage::ValidateInfluenceBlock(const Json::Value& record, Draoi::HexWorld::Weather::InfluenceCodecError& err) const
{
    if (!record.isObject() || !record.isMember("influences")) { return true; }
    Draoi::HexWorld::Weather::WeatherParameters params;
    hooks.SnapshotParameters(params);
    const uint32_t cellCount = record["cell_count"].isUInt() ? record["cell_count"].asUInt() : 0;
    return Draoi::HexWorld::Weather::ValidateInfluences(record["influences"], cellCount,
                                                        Draoi::HexWorld::Weather::RulesFrom(params), hooks.catalogue, err);
}

bool WeatherStage::ValidateClimateBlock(const Json::Value& record, Draoi::HexWorld::Weather::ClimateCodecError& err) const
{
    if (!record.isObject() || !record.isMember("climate")) { return true; }
    return Draoi::HexWorld::Weather::ValidateClimateState(record["climate"], err);
}

bool WeatherStage::EncodeClimateBlock(Json::Value& out) const
{
    if (hooks.climateRestorePending)
    {
        // Loaded but not yet bound (no Capture since): the saved block is still the truth.
        if (hooks.climateRestore.isNull()) { return false; }
        out = hooks.climateRestore;
        return true;
    }
    const uint32_t n = hooks.climateSet.cycles.Size();
    if (n == 0 || hooks.climate.GetCycleCount() != n) { return false; }
    Draoi::HexWorld::Weather::EncodeClimateState(hooks.climate, hooks.climateSet,
                                                 Draoi::HexWorld::Weather::HashClimateCycles(hooks.climateSet), out);
    return true;
}

bool WeatherStage::EncodeInfluenceBlock(Json::Value& out) const
{
    return Draoi::HexWorld::Weather::EncodeInfluences(hooks.book, out);
}

bool WeatherStage::Push(const WeatherEntry& entry, bool usedSlot)
{
    if (Enqueue(entry)) { return true; }
    if (usedSlot) { hooks.side.Rollback(); }
    return false;
}

bool WeatherStage::QueueParameterSet(const char* dottedKey, float value, ParamError& err)
{
    err.Clear();
    if (dottedKey == nullptr || std::strlen(dottedKey) >= kEntryKeyCapacity)
    {
        err.Set(dottedKey != nullptr ? dottedKey : "", "parameter key is missing or too long");
        return false;
    }
    if (!hooks.store.CheckSet(dottedKey, Json::Value(static_cast<double>(value)), err)) { return false; }
    WeatherEntry entry;
    entry.kind = EntryKind::kSetParam;
    std::snprintf(entry.key, sizeof(entry.key), "%s", dottedKey);
    entry.value = value;
    if (!Push(entry, false))
    {
        err.Set(dottedKey, "mutation queue is full");
        return false;
    }
    return true;
}

bool WeatherStage::QueueParameterOverrides(const Json::Value& pack, ParamError& err)
{
    err.Clear();
    if (!pack.isObject())
    {
        err.Set("pack", "a parameter pack must be a JSON object");
        return false;
    }
    WeatherEntry entry;
    entry.kind = EntryKind::kParamOverrides;
    entry.slot = hooks.side.Acquire();
    hooks.side.Get(entry.slot).pack = pack;
    if (!Push(entry, true))
    {
        err.Set("pack", "mutation queue is full");
        return false;
    }
    return true;
}

bool WeatherStage::ApplyParameterPackNow(const Json::Value& pack, std::vector<std::string>* warnings, ParamError& err)
{
    err.Clear();
    if (warnings != nullptr) { warnings->clear(); }
    if (!pack.isObject())
    {
        err.Set("pack", "a parameter pack must be a JSON object");
        return false;
    }
    if (!hooks.store.ApplyPack(pack, warnings, err))
    {
        DIA_LOG_WARNING(kLogChannel, "WTH: parameter pack refused at '%s': %s", err.key, err.reason);
        return false;
    }
    if (hooks.paramsChanged) { hooks.paramsChanged(true); }
    return true;
}

bool WeatherStage::QueueReload()
{
    WeatherEntry entry;
    entry.kind = EntryKind::kReload;
    return Push(entry, false);
}

bool WeatherStage::QueueForcing(const Draoi::HexWorld::Weather::WeatherForcing& forcing)
{
    WeatherEntry entry;
    entry.kind = EntryKind::kForcing;
    entry.forcing = forcing;
    return Push(entry, false);
}

bool WeatherStage::QueueRegionForcing(const Draoi::HexWorld::Weather::WeatherForcing& forcing,
                                      const Dia::Core::Containers::DynamicArray<uint32_t>& cells)
{
    if (cells.Size() == 0 || cells.Size() > kMaxRegionCells) { return false; }
    WeatherEntry entry;
    entry.kind = EntryKind::kRegionForcing;
    entry.forcing = forcing;
    entry.slot = hooks.side.Acquire();
    std::vector<uint32_t>& list = hooks.side.Get(entry.slot).cells;
    list.clear();
    for (uint32_t i = 0; i < cells.Size(); ++i) { list.push_back(cells[i]); }
    std::sort(list.begin(), list.end());
    list.erase(std::unique(list.begin(), list.end()), list.end());
    return Push(entry, true);
}

bool WeatherStage::QueueBiomeChange(uint32_t cell, Draoi::HexWorld::BiomeIndex biome)
{
    WeatherEntry entry;
    entry.kind = EntryKind::kBiomeChange;
    entry.cell = cell;
    entry.biome = biome;
    return Push(entry, false);
}

bool WeatherStage::QueuePreset(WeatherPreset&& preset)
{
    WeatherEntry entry;
    entry.kind = EntryKind::kPreset;
    entry.slot = hooks.side.Acquire();
    hooks.side.Get(entry.slot).preset = std::move(preset);
    return Push(entry, true);
}

bool WeatherStage::QueueStateReplace(const WeatherStateRecord& record)
{
    WeatherEntry entry;
    entry.kind = EntryKind::kStateReplace;
    entry.slot = hooks.side.Acquire();
    // Element-wise: DynamicArray assignment truncates to the target's capacity (empty in a fresh slot).
    WeatherStateRecord& slot = hooks.side.Get(entry.slot).record;
    slot.cellCount = record.cellCount;
    slot.week = record.week;
    slot.paramsHash = record.paramsHash;
    slot.width = record.width;
    slot.height = record.height;
    const uint32_t n = record.fields.CellCount();
    slot.fields.Resize(n);
    const float* src[kWeatherSaveFieldCount];
    float* dst[kWeatherSaveFieldCount];
    WeatherFieldPointers(record.fields, src);
    WeatherFieldPointers(slot.fields, dst);
    for (uint32_t f = 0; f < kWeatherSaveFieldCount; ++f)
    {
        for (uint32_t c = 0; c < n; ++c) { dst[f][c] = src[f][c]; }
    }
    slot.biomes.RemoveAll();
    if (slot.biomes.Capacity() < record.biomes.Size()) { slot.biomes.Reserve(record.biomes.Size()); }
    for (uint32_t i = 0; i < record.biomes.Size(); ++i) { slot.biomes.Add(record.biomes[i]); }
    return Push(entry, true);
}

bool WeatherStage::QueueClearWindOverrides()
{
    WeatherEntry entry;
    entry.kind = EntryKind::kClearWindOverrides;
    return Push(entry, false);
}

void WeatherStage::OnWorldComplete(uint32_t revision)
{
    if (IsFaulted())
    {
        DIA_LOG_ERROR(kLogChannel, "WTH: world %u announced but the stage has a parameter fault, not spinning up",
                      static_cast<unsigned>(revision));
        NoteNotCoupled(revision);
        return;
    }
    if (mSource == nullptr)
    {
        DIA_LOG_ERROR(kLogChannel, "WTH: world %u announced but no world source is set", static_cast<unsigned>(revision));
        NoteNotCoupled(revision);
        return;
    }
    WorldStep::WorldView view;
    view.revision = revision;
    std::shared_ptr<SpinUpInput> input = std::make_shared<SpinUpInput>();
    if (!mSource->GetWorld(view, input->terrain) || !view.present)
    {
        DIA_LOG_WARNING(kLogChannel, "WTH: world %u announced but the world source has no world for it, ignored",
                        static_cast<unsigned>(revision));
        NoteNotCoupled(revision);
        return;
    }
    view.revision = revision;
    DIA_LOG_INFO(kLogChannel, "WTH: world %u announced (%ux%u)", static_cast<unsigned>(revision),
                 static_cast<unsigned>(view.width), static_cast<unsigned>(view.height));
    if (revision != hooks.bookRevision)
    {
        // A new world: the book's cell indices mean nothing on it. A step in flight is discarded by the base anyway.
        if (hooks.book.Count() > 0)
        {
            DIA_LOG_INFO(kLogChannel, "WTH: influence book cleared (%u influences) for new world revision %u",
                         static_cast<unsigned>(hooks.book.Count()), static_cast<unsigned>(revision));
            hooks.book.Clear();
        }
        hooks.ClearInfluenceModifiers();
        hooks.bookRevision = revision;
    }
    hooks.SnapshotParameters(input->params);
    input->registry = hooks.registry;
    input->spinupWeeks = hooks.spinupWeeks;
    input->hydrologyHost = hooks.hydrologySpinUpHost;   // snapshot: the job reads only this copy
    // The spin-up's own climate (AC 37-38): built here on SimPU from this world, so the worker reads it const. Frozen at day 0:
    // the stage has no calendar start at announce time. A failed init leaves the spin-up climate-less; BindClimate reports it.
    if (hooks.climateSet.cycles.Size() > 0)
    {
        input->hasClimate = hooks.InitialiseClimateFor(input->climate, input->terrain, view.seed, view.regionOfCell);
        if (!input->hasClimate)
        {
            DIA_LOG_INFO(kLogChannel, "WTH: world %u spin-up runs without climate cycles (not initialised)", static_cast<unsigned>(revision));
        }
    }
    hooks.RegisterCoupling(revision, input->hydrologyHost);
    hooks.Publish(revision, input);
    OnWorldGenerationComplete(view);
    // A host is attached but no job was deferred for this revision: the base ignored the announce (the revision was restored,
    // or the stage is not started), so no spin-up will ever resolve the decision just registered Pending. A waiting Hydrology
    // must launch alone, not wait forever.
    if (hooks.hydrologySpinUpHost != nullptr && !(mDeferred.active && mDeferred.revision == revision)) { hooks.NoteUncoupled(revision); }
}

// A world this stage will not spin up while a host is attached: a waiting Hydrology must launch alone, not wait forever.
void WeatherStage::NoteNotCoupled(uint32_t revision)
{
    if (hooks.hydrologySpinUpHost != nullptr) { hooks.NoteUncoupled(revision); }
}

void WeatherStage::OnWorldFailed()
{
    ClearDeferredLaunch();
    ++hooks.climateEpoch;   // the sims are about to be dropped; a later sim at a reused address must re-bind
    hooks.Invalidate();
    OnWorldGenerationFailed();
}

WeatherSnapshot WeatherStage::GetSnapshot() const
{
    WeatherSnapshot snap;
    const WeatherSimulation* sim = ReadableSim();
    if (sim == nullptr || !sim->IsInitialised()) { return snap; }
    snap.fields = &sim->Fields();
    snap.cellCount = snap.fields->CellCount();
    snap.week = sim->GetCommittedWeek();
    return snap;
}

void WeatherStage::WaitForPoolJobs()
{
    std::unique_lock<std::mutex> lock(mPoolLock);
    mPoolCv.wait(lock, [this]() { return mPoolActive == 0; });
}

bool WeatherStage::RunNextJob()
{
    if (mQueued.empty()) { return false; }
    std::function<void()> job = std::move(mQueued.front());
    mQueued.erase(mQueued.begin());
    job();
    return true;
}

// Hands the job to the submitter; runs it inline when the submitter is missing or refuses. One Warning either way when the
// capped launcher was wanted but missing; otherwise one only for the inline run.
void WeatherStage::LaunchViaPool(uint32_t revision, uint32_t generation, const WorldStep::WorldView& world, bool launcherMissing)
{
    {
        std::lock_guard<std::mutex> guard(mPoolLock);
        ++mPoolActive;
    }
    std::function<void()> body = [this, revision, generation, world]() {
        RunJob(revision, generation, world);
        std::lock_guard<std::mutex> guard(mPoolLock);   // last touch of the stage; the waiter needs this lock
        --mPoolActive;
        mPoolCv.notify_all();
    };
    if (mSubmitter && mSubmitter(std::move(body)))
    {
        if (launcherMissing)
        {
            DIA_LOG_WARNING(kLogChannel, "WTH: spin-up job for world %u: step launcher unavailable, using the job system uncapped",
                            static_cast<unsigned>(revision));
        }
        return;
    }
    {
        std::lock_guard<std::mutex> guard(mPoolLock);
        --mPoolActive;
    }
    DIA_LOG_WARNING(kLogChannel, "WTH: spin-up job for world %u could not be submitted to the job system (%s); running inline",
                    static_cast<unsigned>(revision),
                    launcherMissing ? "step launcher unavailable" : (mSubmitter ? "submit refused" : "no job system available"));
    RunJob(revision, generation, world);
}

// The spin-up as a deferred step: Capture/Apply/pending are no-ops (the world was copied into the SpinUpInput on SimPU
// when it was announced, and the result travels through the base's SpinUpSlot); Run executes the base's RunJob with the
// launcher's capped executor in place of the serial one.
class WeatherStage::SpinUpStep final : public Dia::DeferredStep::IDeferredStep
{
public:
    SpinUpStep(WeatherStage& stage, uint32_t revision, uint32_t generation, const WorldStep::WorldView& world)
        : mStage(stage), mRevision(revision), mGeneration(generation), mWorld(world) {}

    void Capture() override {}
    void Apply() override {}
    uint32_t GetPendingVersion() const override { return 0; }
    void SerializePending(Dia::SaveGame::SaveContext&) const override {}
    void DeserializePending(Dia::SaveGame::LoadContext&) override {}

    void Run(Dia::ParallelExecutor::IParallelExecutor& executor) override
    {
        Dia::ParallelExecutor::IParallelExecutor* previous = tSpinUpExecutor;
        tSpinUpExecutor = &executor;
        mStage.RunJob(mRevision, mGeneration, mWorld);
        tSpinUpExecutor = previous;
    }

private:
    WeatherStage& mStage;
    uint32_t mRevision;
    uint32_t mGeneration;
    WorldStep::WorldView mWorld;
};

void WeatherStage::FreeLauncherSlot(uint32_t index)
{
    delete mLive[index].step;
    mLive[index] = LiveToken();
}

uint32_t WeatherStage::LiveLauncherTokens() const
{
    uint32_t n = 0;
    for (const LiveToken& live : mLive) { if (live.step != nullptr) { ++n; } }
    return n;
}

void WeatherStage::LaunchViaLauncher(Dia::DeferredStep::IStepLauncher& launcher, uint32_t revision, uint32_t generation,
                                     const WorldStep::WorldView& world)
{
    ReapLauncherTokens();
    uint32_t slot = kMaxLauncherTokens;
    for (uint32_t i = 0; i < kMaxLauncherTokens; ++i)
    {
        if (mLive[i].step == nullptr) { slot = i; break; }
    }
    if (slot == kMaxLauncherTokens)
    {
        // All four are still running (stale jobs of superseded worlds): wait for the oldest, which is cancelled anyway.
        slot = 0;
        for (uint32_t i = 1; i < kMaxLauncherTokens; ++i)
        {
            if (mLive[i].sequence < mLive[slot].sequence) { slot = i; }
        }
        if (mLive[slot].launcher == &launcher)
        {
            launcher.Wait(mLive[slot].token);
            launcher.Release(mLive[slot].token);
        }
        FreeLauncherSlot(slot);
    }
    SpinUpStep* step = new SpinUpStep(*this, revision, generation, world);
    Dia::DeferredStep::LaunchInfo info;
    info.channelId = Dia::Core::StringCRC("weather.spinup");
    info.kickKey = revision;
    mLive[slot].step = step;
    mLive[slot].launcher = &launcher;
    mLive[slot].sequence = ++mLiveSequence;
    mLive[slot].token = launcher.Launch(*step, info);   // may run the step inline (no job system); never fails
    ReapLauncherTokens();
}

// A token is only valid on the launcher that issued it. If the module swapped launchers (inline -> job, only while idle,
// so every inline step had finished) the old token is simply dropped.
void WeatherStage::ReapLauncherTokens()
{
    if (LiveLauncherTokens() == 0) { return; }   // nothing to touch: the source may already be gone
    Dia::DeferredStep::IStepLauncher* current = mLauncherSource != nullptr ? mLauncherSource->Get() : nullptr;
    for (uint32_t i = 0; i < kMaxLauncherTokens; ++i)
    {
        LiveToken& live = mLive[i];
        if (live.step == nullptr) { continue; }
        if (current != live.launcher)
        {
            FreeLauncherSlot(i);
            continue;
        }
        if (current->IsComplete(live.token))
        {
            current->Release(live.token);
            FreeLauncherSlot(i);
        }
    }
}

// Stop / destruction: the jobs were cancelled by Invalidate (they check between weeks); wait until each Run has returned
// so no worker touches the stage afterwards.
void WeatherStage::DrainLauncherTokens()
{
    if (LiveLauncherTokens() == 0) { return; }   // nothing to touch: the source may already be gone
    Dia::DeferredStep::IStepLauncher* current = mLauncherSource != nullptr ? mLauncherSource->Get() : nullptr;
    for (uint32_t i = 0; i < kMaxLauncherTokens; ++i)
    {
        LiveToken& live = mLive[i];
        if (live.step == nullptr) { continue; }
        if (current != nullptr && current == live.launcher)
        {
            current->Wait(live.token);
            current->Release(live.token);
        }
        FreeLauncherSlot(i);
    }
}

void WeatherStage::Update()
{
    PollDeferredLaunch();   // before the base poll, so a synchronous job's result is taken in this same Update
    WeatherStageBase::Update();
    ReapLauncherTokens();
}

// With a coupled spin-up host attached the job waits for the next Update (SimPU): by then every subscriber of the announce
// (Hydrology) has handled it and published its input, whatever the bus order. No timer, no wait; without a host the job
// launches at the announce exactly as before.
void WeatherStage::LaunchJob(uint32_t revision, uint32_t generation, const WorldStep::WorldView& world)
{
    if (mDeferred.active && mDeferred.revision != revision) { ClearDeferredLaunch(); }
    mDeferred = DeferredLaunch();
    if (hooks.hydrologySpinUpHost != nullptr)
    {
        mDeferred.active = true;
        mDeferred.revision = revision;
        mDeferred.generation = generation;
        mDeferred.world = world;
        return;
    }
    LaunchNow(revision, generation, world);
}

void WeatherStage::PollDeferredLaunch()
{
    if (!mDeferred.active) { return; }
    if (mDeferred.revision != TargetRevision() || !SpinUpRunning())
    {
        ClearDeferredLaunch();   // superseded, cancelled or failed since the announce: its job never runs
        return;
    }
    const DeferredLaunch launch = mDeferred;
    mDeferred = DeferredLaunch();
    LaunchNow(launch.revision, launch.generation, launch.world);
}

void WeatherStage::ClearDeferredLaunch()
{
    if (!mDeferred.active) { return; }
    const uint32_t revision = mDeferred.revision;
    mDeferred = DeferredLaunch();
    hooks.NoteUncoupled(revision);   // a Hydrology waiting on this revision launches alone
}

void WeatherStage::LaunchNow(uint32_t revision, uint32_t generation, const WorldStep::WorldView& world)
{
    switch (mMode)
    {
    case LaunchMode::kSynchronous:
        RunJob(revision, generation, world);
        break;
    case LaunchMode::kManual:
        mQueued.push_back([this, revision, generation, world]() { RunJob(revision, generation, world); });
        break;
    case LaunchMode::kJobSystem:
        LaunchViaPool(revision, generation, world, false);
        break;
    case LaunchMode::kCappedLauncher:
    {
        Dia::DeferredStep::IStepLauncher* launcher = mLauncherSource != nullptr ? mLauncherSource->Get() : nullptr;
        if (launcher == nullptr) { LaunchViaPool(revision, generation, world, true); }
        else { LaunchViaLauncher(*launcher, revision, generation, world); }
        break;
    }
    default:
        WeatherStageBase::LaunchJob(revision, generation, world);
        break;
    }
}

} // namespace Weather
} // namespace CoW
