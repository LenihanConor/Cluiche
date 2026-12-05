#include "Modules/History/HistoryDriverModule.h"

#include <DiaApplicationFlow/RegistrationMacrosV2.h>
#include <DiaCore/Json/external/json/json.h>
#include <DiaObservation/Health/HealthRegistry.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Trace/DiaTrace.h>
#include <DraoiHexWorldTerrain/WorldGenSession.h>
#include <Shared/History/HistoryLabel.h>

#include <chrono>
#include <cstdio>
#include <cstring>

namespace CoW::History {

namespace {

const char* const kLog = "CoW";

constexpr TimeBand kAllBands[] = { TimeBand::Day, TimeBand::Week, TimeBand::Season, TimeBand::Year, TimeBand::Decade, TimeBand::Century };

uint64_t WallClockSeed()
{
    return static_cast<uint64_t>(std::chrono::system_clock::now().time_since_epoch().count());
}

} // namespace

HistoryDriverCore::Mode DetectHistoryMode(bool worldStepPresent)
{
    return worldStepPresent ? HistoryDriverCore::Mode::WorldStep : HistoryDriverCore::Mode::Clock;
}

HistoryDriverConfig ParseHistoryDriverConfig(const char* configJson)
{
    HistoryDriverConfig out;
    if (configJson == nullptr || configJson[0] == '\0')
        return out;
    Json::Value root;
    Json::Reader reader;
    if (!reader.parse(configJson, root) || !root.isObject())
    {
        out.ok = false;
        out.errorKey = "config";
        return out;
    }
    for (const std::string& key : root.getMemberNames())
    {
        if (key != "band")
        {
            out.ok = false;
            out.errorKey = key;
            return out;
        }
    }
    if (root.isMember("band"))
    {
        bool found = false;
        if (root["band"].isString())
        {
            const std::string name = root["band"].asString();
            for (TimeBand b : kAllBands)
            {
                if (name == TimeBandName(b)) { out.band = b; found = true; break; }
            }
        }
        if (!found)
        {
            out.ok = false;
            out.errorKey = "band";
            out.band = TimeBand::Week;
        }
    }
    return out;
}

bool BuildHistoryWorldIdInput(const Draoi::HexWorld::WorldStructure* world, uint32_t editCount, HistoryWorldIdInput& out)
{
    if (world == nullptr)
        return false;
    HistoryWorldIdInput in;
    in.editCount = editCount;
    in.seed = world->provenance.seed;
    std::strncpy(in.presetId, world->provenance.presetId, sizeof(in.presetId) - 1);
    in.kind = in.presetId[0] != '\0' ? HistoryWorldIdInput::Kind::Preset : HistoryWorldIdInput::Kind::Edited;
    const char* size = "Custom";
    for (Draoi::HexWorld::WorldSize s : { Draoi::HexWorld::WorldSize::Small, Draoi::HexWorld::WorldSize::Standard, Draoi::HexWorld::WorldSize::Large })
    {
        const Draoi::HexWorld::GridDimensions d = Draoi::HexWorld::WorldSizeDimensions(s);
        if (d.width == world->dimensions.width && d.height == world->dimensions.height)
        {
            size = Draoi::HexWorld::WorldSizeName(s);
            break;
        }
    }
    std::strncpy(in.sizeName, size, sizeof(in.sizeName) - 1);
    out = in;
    return true;
}

int RecorderBandIndex(const Dia::CellHistory::CellHistoryRecorder& recorder, TimeBand band)
{
    // The coarsest configured recorder band whose CoW band is <= the sample's band. Recorder band names that are not CoW
    // band names are ignored.
    int best = -1;
    int bestRank = -1;
    for (uint32_t i = 0; i < recorder.BandCount(); ++i)
    {
        for (TimeBand b : kAllBands)
        {
            if (std::strcmp(recorder.BandName(i), TimeBandName(b)) != 0)
                continue;
            const int rank = static_cast<int>(b);
            if (rank <= static_cast<int>(band) && rank > bestRank)
            {
                best = static_cast<int>(i);
                bestRank = rank;
            }
            break;
        }
    }
    return best;
}

// ---- RecorderHistorySink -------------------------------------------------------------------------------------------

void RecorderHistorySink::SetRecorder(Dia::CellHistory::CellHistoryRecorder* recorder)
{
    mRecorder = recorder;
    mWarnedNoRecorder = false;   // a new gap warns again
}

void RecorderHistorySink::Sample(uint64_t tick, const char* label, TimeBand band)
{
    DIA_TRACE_ZONE("HistoryDriver::Sample", Dia::Observation::Trace::Category::kNone);
    if (mRecorder == nullptr)
    {
        ++mDropped;
        if (!mWarnedNoRecorder)
        {
            mWarnedNoRecorder = true;
            DIA_LOG_WARNING(kLog, "HistoryDriver: no cell history recorder yet, samples are dropped until it exists (first at tick %llu)",
                            static_cast<unsigned long long>(tick));
        }
        return;
    }
    const int index = RecorderBandIndex(*mRecorder, band);
    if (index < 0)
    {
        ++mSkipped;   // finer than every band the recorder keeps
        return;
    }
    Dia::CellHistory::SampleInfo info;
    info.tick = tick;
    info.label = label;
    info.band = static_cast<uint8_t>(index);
    mRecorder->Sample(info);
    ++mRecorded;
}

void RecorderHistorySink::Reset()
{
    if (mRecorder == nullptr)
    {
        DIA_LOG_INFO(kLog, "HistoryDriver: reset requested with no recorder; nothing to clear");
        return;
    }
    mRecorder->ResetHistory(mHasFixedSeed ? mFixedSeed : WallClockSeed());
    DIA_LOG_INFO(kLog, "HistoryDriver: history reset, new run");
}

// ---- HistoryDriverModule -------------------------------------------------------------------------------------------

const Dia::Core::StringCRC HistoryDriverModule::kTypeId("HistoryDriverModule");

HistoryDriverModule::HistoryDriverModule(const Dia::Core::StringCRC& instanceId)
    : SimModule(instanceId)
    , mCore(mSink, HistoryDriverCore::Mode::Clock)
{
}

HistoryDriverModule::~HistoryDriverModule()
{
    if (mHealthRegistered)
        Dia::Observation::Health::HealthRegistry::Instance().Unregister(&mHealth);
}

void HistoryDriverModule::OnConfigure(const char* configJson)
{
    mConfig = ParseHistoryDriverConfig(configJson);
    if (!mConfig.ok)
    {
        DIA_LOG_WARNING(kLog, "HistoryDriver: config invalid at '%s'; using band Week", mConfig.errorKey.c_str());
    }
    mCore.SetMinimumBand(mConfig.band);
}

const Draoi::HexWorld::WorldStructure* HistoryDriverModule::CurrentWorld()
{
    if (mUseTestHosts)
        return mTestHosts.world ? mTestHosts.world() : nullptr;
    WorldGenerationModule* gen = mWorldGenRef.Get();
    return gen != nullptr ? gen->GetCurrentWorld() : nullptr;
}

const char* HistoryDriverModule::CurrentWorldId()
{
    HistoryWorldIdInput in;
    if (BuildHistoryWorldIdInput(CurrentWorld(), mEditCount, in))
        FormatHistoryWorldId(in, mWorldIdBuf, sizeof(mWorldIdBuf));
    else
        mWorldIdBuf[0] = '\0';
    return mWorldIdBuf;
}

const char* HistoryDriverModule::WorldIdThunk(void* user)
{
    return static_cast<HistoryDriverModule*>(user)->CurrentWorldId();
}

void HistoryDriverModule::ResolveRecorder()
{
    Dia::CellHistory::CellHistoryRecorder* rec = nullptr;
    if (mUseTestHosts)
        rec = mTestHosts.recorder;
    else if (mRecorderReader.IsConnected())
        rec = Dia::CellHistory::FindCellHistoryRecorder(mRecorderReader);
    if (rec == mInstalledOn)
        return;
    // The previous recorder (if any) may already be gone; never touch it.
    mInstalledOn = rec;
    mSink.SetRecorder(rec);
    if (rec != nullptr)
    {
        rec->SetWorldIdProvider(&HistoryDriverModule::WorldIdThunk, this);
        DIA_LOG_INFO(kLog, "HistoryDriver: cell history recorder resolved, world id provider installed");
    }
}

void HistoryDriverModule::UpdateHealth()
{
    const uint32_t dropped = mSink.DroppedNoRecorder();
    const uint32_t recorded = mSink.Recorded();
    // A drop only counts once the startup frames (before CellHistoryModule creates its recorder) are over.
    if (dropped != mSeenDropped && mUpdateCount > kHealthGraceUpdates)
        mDropDegraded = true;
    else if (recorded != mSeenRecorded)
        mDropDegraded = false;
    mSeenDropped = dropped;
    mSeenRecorded = recorded;

    if (mListenerRefused)
        mHealth.SetDegraded(Dia::Core::StringCRC("listener_refused"));
    else if (mDropDegraded)
        mHealth.SetDegraded(Dia::Core::StringCRC("samples_dropped_no_recorder"));
    else
        mHealth.SetOK();
}

Dia::ApplicationFlow::StartResult HistoryDriverModule::DoStart()
{
    using Dia::ApplicationFlow::StartResult;
    DIA_TRACE_ZONE("HistoryDriverModule::DoStart", Dia::Observation::Trace::Category::kNone);

    Dia::MessageBus::Bus* bus = nullptr;
    WorldStepModule* worldStep = nullptr;
    if (mUseTestHosts)
    {
        bus = mTestHosts.bus;
        worldStep = mTestHosts.worldStep;
    }
    else
    {
        Cluiche::AppFlow::MessageBusHostModule* busHost = mBusRef.Get();
        if (busHost == nullptr)
            return StartResult::kLoading;
        bus = &busHost->GetBus();
        worldStep = mWorldStepRef.Get();
    }

    mMode = DetectHistoryMode(worldStep != nullptr);
    if (mMode == HistoryDriverCore::Mode::WorldStep)
    {
        if (worldStep->RegisterListener(*this))
        {
            mWorldStep = worldStep;
        }
        else
        {
            DIA_LOG_ERROR(kLog, "HistoryDriver: WorldStepModule refused the listener; falling back to clock mode");
            mMode = HistoryDriverCore::Mode::Clock;
            mListenerRefused = true;
        }
    }
    mCore.SetMode(mMode);
    DIA_LOG_INFO(kLog, "HistoryDriver: %s mode, minimum band %s",
                 mMode == HistoryDriverCore::Mode::WorldStep ? "world-step" : "clock", TimeBandName(mConfig.band));

    if (bus != nullptr)
    {
        bus->RegisterType<SimulationTick, 16>();
        bus->RegisterType<WorldGenerationComplete, 4>();
        if (mMode == HistoryDriverCore::Mode::Clock)
        {
            mSubscriptions[0] = bus->Subscribe<SimulationTick>(
                GetInstanceId(), [this](const SimulationTick& t) { mCore.OnTick(t.day, t.band); });
        }
        mSubscriptions[1] = bus->Subscribe<WorldGenerationComplete>(
            GetInstanceId(), [this](const WorldGenerationComplete&) { OnWorldReset(); });
        if ((mMode == HistoryDriverCore::Mode::Clock && !mSubscriptions[0].IsValid()) || !mSubscriptions[1].IsValid())
        {
            DIA_LOG_ERROR(kLog, "HistoryDriver: a bus subscription failed (handler pool full?)");
        }
    }
    ResolveRecorder();
    mUpdateCount = 0;
    mSeenDropped = mSink.DroppedNoRecorder();
    mSeenRecorded = mSink.Recorded();
    mDropDegraded = false;
    if (!mHealthRegistered)
    {
        Dia::Observation::Health::HealthRegistry::Instance().Register(&mHealth);
        mHealthRegistered = true;
    }
    UpdateHealth();
    return StartResult::kReady;
}

void HistoryDriverModule::DoUpdate(const Dia::SimTime::SimTimeContext&)
{
    DIA_TRACE_ZONE("HistoryDriverModule::DoUpdate", Dia::Observation::Trace::Category::kNone);
    ResolveRecorder();
    // Must run before the tick publisher (GameSpeedControllerModule): this flushes the previous frame's request.
    if (mMode == HistoryDriverCore::Mode::Clock)
        mCore.OnFrameStart();
    ++mUpdateCount;
    UpdateHealth();
}

void HistoryDriverModule::OnStepChainApplied(const Dia::DeferredStep::StepChainApplied& applied)
{
    DIA_TRACE_ZONE("HistoryDriver::OnStepChainApplied", Dia::Observation::Trace::Category::kNone);
    mCore.OnStepApplied(applied.stepKey);   // the step day, never the apply key
    UpdateHealth();
}

void HistoryDriverModule::OnWorldReset()
{
    mCore.Reset();
}

Dia::ApplicationFlow::StopResult HistoryDriverModule::DoStop()
{
    DIA_TRACE_ZONE("HistoryDriverModule::DoStop", Dia::Observation::Trace::Category::kNone);
    for (auto& handle : mSubscriptions)
        handle = Dia::MessageBus::BusSubscriptionHandle();
    if (mHealthRegistered)
    {
        Dia::Observation::Health::HealthRegistry::Instance().Unregister(&mHealth);
        mHealthRegistered = false;
    }
    if (mWorldStep != nullptr)
    {
        mWorldStep->UnregisterListener(*this);
        mWorldStep = nullptr;
    }
    if (mInstalledOn != nullptr)
    {
        // Only touch the recorder if it is still the one published (it may have been dropped by its module).
        Dia::CellHistory::CellHistoryRecorder* current = mUseTestHosts ? mTestHosts.recorder
            : (mRecorderReader.IsConnected() ? Dia::CellHistory::FindCellHistoryRecorder(mRecorderReader) : nullptr);
        if (current == mInstalledOn)
            current->SetWorldIdProvider(nullptr, nullptr);
        mInstalledOn = nullptr;
        mSink.SetRecorder(nullptr);
    }
    return Dia::ApplicationFlow::StopResult::kDone;
}

} // namespace CoW::History

namespace { using HistoryDriverModule_ = CoW::History::HistoryDriverModule; }
DIA_MODULE(HistoryDriverModule_);
DIA_DESCRIBE(HistoryDriverModule_::kTypeId, "Samples the cell history once per simulated week or applied world step.");
