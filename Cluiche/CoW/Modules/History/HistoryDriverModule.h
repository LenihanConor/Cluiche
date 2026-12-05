#pragma once
// HistoryDriverModule (CoW-Shared): drives a CellHistoryRecorder sample per simulated week (clock mode) or per applied
// world step (world-step mode). A thin SimModule adapter over the pure HistoryDriverCore.
// Spec: docs/specs/applications/cow/systems/fullworldtestbed/stage-and-run-mode.md (HistoryDriverModule, ACs 8-11).
//
// Mode (auto-detected in DoStart, mutually exclusive, no config key): WorldStepModule resolvable -> world-step mode (this
// module registers as an IStepChainListener and ignores SimulationTick entirely); otherwise clock mode.
//
// ORDERING (clock mode): the sample for a tick is flushed at the START of the next DoUpdate, so this module MUST be listed
// before GameSpeedControllerModule in the .diaapp (it must run before the tick publisher). The manifest is not edited here.
//
// Recorder: arrives through ServiceStreamReader<CellHistoryRecorder> (CellHistoryModule::kServiceStreamId). It does not
// exist until CellHistoryModule's first DoUpdate, so it is resolved lazily on every DoUpdate. Samples requested while it
// is unavailable are dropped (one Warning until it appears).
//
// World id: once the recorder exists the module installs a world-id provider. Preset worlds: preset:<id>:<seed>:<size>;
// edited or unnamed worlds: edited:<n> where n is this module's edit counter (NotifyWorldEdited). Baked ids are unused
// until F-3 (World Assets) supplies a bake id and hash.
//
// Reset: a regenerated or imported world (WorldGenerationComplete on the bus) calls OnWorldReset, which starts a new
// history run. The F-3 bundle-load hook will call OnWorldReset() directly later.
//
// Config (OnConfigure, <= 255 chars): {"band":"Week"} - finest band to record (Day, Week, Season, Year, Decade, Century);
// default Week. Invalid -> one Warning and the default. Budgets stay the recorder's.
#include <Modules/WorldGen/WorldGenerationModule.h>   // first: RandomStream.h must precede windows.h (min/max macros)
#include <DiaApplicationFlow/SimModule.h>
#include <DiaApplicationFlow/PUAffinity.h>
#include <DiaApplicationFlow/ModuleRefV2.h>
#include <DiaApplicationFlow/Application.h>
#include <DiaStreams/ServiceStreamReader.h>
#include <DiaCellHistory/CellHistoryRecorder.h>
#include <DiaDeferredStep/IStepChainListener.h>
#include <DiaMessageBus/Bus.h>
#include <DiaMessageBus/BusSubscriptionHandle.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaObservation/Health/HealthReporterBase.h>
#include <Modules/CellHistoryModule.h>
#include <Modules/GameSpeed/GameSpeedMessages.h>
#include <Modules/MessageBusHostModule.h>
#include <Modules/WorldStep/WorldStepModule.h>
#include <Shared/History/HistoryDriverCore.h>
#include <Shared/History/HistoryWorldId.h>

#include <cstdint>
#include <functional>
#include <string>

namespace CoW::History
{
    // World step present -> WorldStep mode, else Clock mode.
    HistoryDriverCore::Mode DetectHistoryMode(bool worldStepPresent);

    struct HistoryDriverConfig
    {
        TimeBand    band = TimeBand::Week;
        bool        ok = true;
        std::string errorKey;   // the rejected key when !ok (band stays the default)
    };
    // Empty or null config -> defaults. Not an object, an unknown key, or an invalid band name -> ok false, defaults.
    HistoryDriverConfig ParseHistoryDriverConfig(const char* configJson);

    // Maps a world to the id input. False (input untouched) when world is null. Non-empty presetId -> Preset, else Edited.
    bool BuildHistoryWorldIdInput(const Draoi::HexWorld::WorldStructure* world, uint32_t editCount, HistoryWorldIdInput& out);

    // Recorder band index of the COARSEST configured band whose CoW band (matched by TimeBandName) is <= band, so a Season-boundary
    // sample on a Week-only recorder is recorded as Week. -1 only when every configured band is coarser than band.
    int RecorderBandIndex(const Dia::CellHistory::CellHistoryRecorder& recorder, TimeBand band);

    // The sink over a recorder: maps the CoW band to the recorder's coarsest band <= it (RecorderBandIndex), skips samples finer than every configured band,
    // drops samples (one Warning until a recorder is set) while there is no recorder.
    class RecorderHistorySink : public IHistorySampleSink
    {
    public:
        void SetRecorder(Dia::CellHistory::CellHistoryRecorder* recorder);
        Dia::CellHistory::CellHistoryRecorder* GetRecorder() const { return mRecorder; }
        void SetResetSeed(uint64_t seed) { mFixedSeed = seed; mHasFixedSeed = true; }   // tests: deterministic run ids
        void Sample(uint64_t tick, const char* label, TimeBand band) override;
        void Reset() override;
        uint32_t DroppedNoRecorder() const { return mDropped; }
        uint32_t SkippedBand() const { return mSkipped; }
        uint32_t Recorded() const { return mRecorded; }   // samples handed to the recorder
    private:
        uint32_t mRecorded = 0;
        Dia::CellHistory::CellHistoryRecorder* mRecorder = nullptr;
        uint32_t mDropped = 0;
        uint32_t mSkipped = 0;
        bool     mWarnedNoRecorder = false;
        uint64_t mFixedSeed = 0;
        bool     mHasFixedSeed = false;
    };

    // OK normally. Degraded("samples_dropped_no_recorder") while samples are dropped for lack of a recorder after the startup
    // grace updates (clears when a sample reaches the recorder again); Degraded("listener_refused") for the session when
    // WorldStepModule refused the listener and the driver fell back to clock mode.
    class HistoryDriverHealthReporter : public Dia::Observation::Health::HealthReporterBase
    {
    public:
        HistoryDriverHealthReporter() { SetOK(); }
        Dia::Core::StringCRC GetReporterName() const override { return Dia::Core::StringCRC("HistoryDriverModule"); }
    };

    class HistoryDriverModule : public Dia::ApplicationFlow::SimModule, public Dia::DeferredStep::IStepChainListener
    {
    public:
        static const Dia::Core::StringCRC kTypeId;
        static constexpr Dia::ApplicationFlow::PUAffinity kAllowedPUs = Dia::ApplicationFlow::PUAffinity::kSim;
        static constexpr const char* kDescription = "Samples the cell history once per simulated week or applied world step";

        explicit HistoryDriverModule(const Dia::Core::StringCRC& instanceId);
        ~HistoryDriverModule() override;

        HistoryDriverCore::Mode GetMode() const { return mMode; }
        const HistoryDriverConfig& GetConfig() const { return mConfig; }
        HistoryDriverCore& GetCore() { return mCore; }
        RecorderHistorySink& GetSink() { return mSink; }
        const HistoryDriverHealthReporter& GetHealthReporter() const { return mHealth; }
        // Drops during the first this-many updates (before CellHistoryModule creates its recorder) do not degrade health.
        static constexpr uint32_t kHealthGraceUpdates = 5;

        // A new world or bundle: starts a new history run (clears any pending request). SimPU.
        void OnWorldReset();
        // The world was edited: bumps the edit counter used in the world id of unnamed worlds.
        void NotifyWorldEdited() { ++mEditCount; }
        uint32_t EditCount() const { return mEditCount; }
        // The id the recorder's world-id provider returns now ("" with no world). Valid until the next call.
        const char* CurrentWorldId();

        void OnStepChainApplied(const Dia::DeferredStep::StepChainApplied& applied) override;

        // Test seam: injects collaborators so the module runs without a ProcessingUnit.
        struct TestHosts
        {
            WorldStepModule* worldStep = nullptr;
            Dia::MessageBus::Bus* bus = nullptr;
            Dia::CellHistory::CellHistoryRecorder* recorder = nullptr;
            std::function<const Draoi::HexWorld::WorldStructure*()> world;
        };
        void UseTestHosts(const TestHosts& hosts) { mTestHosts = hosts; mUseTestHosts = true; }

    protected:
        void OnConfigure(const char* configJson) override;
        void OnConnectStreams(Dia::ApplicationFlow::Application& app) override { mRecorderReader.Connect(app); }
        Dia::ApplicationFlow::StartResult DoStart() override;
        void DoUpdate(const Dia::SimTime::SimTimeContext& ctx) override;
        Dia::ApplicationFlow::StopResult DoStop() override;

    private:
        static const char* WorldIdThunk(void* user);
        void ResolveRecorder();
        void UpdateHealth();
        const Draoi::HexWorld::WorldStructure* CurrentWorld();

        RecorderHistorySink mSink;
        HistoryDriverCore   mCore;
        HistoryDriverConfig mConfig;
        HistoryDriverCore::Mode mMode = HistoryDriverCore::Mode::Clock;
        WorldStepModule*    mWorldStep = nullptr;   // borrowed; set while registered as a listener
        Dia::MessageBus::BusSubscriptionHandle mSubscriptions[2];
        Dia::CellHistory::CellHistoryRecorder* mInstalledOn = nullptr;   // the recorder our world-id provider is installed on
        uint32_t mEditCount = 0;
        char     mWorldIdBuf[128] = {};
        TestHosts mTestHosts;
        bool      mUseTestHosts = false;
        HistoryDriverHealthReporter mHealth;
        bool      mHealthRegistered = false;
        bool      mListenerRefused = false;
        bool      mDropDegraded = false;
        uint32_t  mUpdateCount = 0;
        uint32_t  mSeenDropped = 0;
        uint32_t  mSeenRecorded = 0;

        Dia::ApplicationFlow::ServiceStreamReader<Dia::CellHistory::CellHistoryRecorder> mRecorderReader{
            this, Dia::Core::StringCRC(Dia::CellHistory::CellHistoryModule::kServiceStreamId) };
        Dia::ApplicationFlow::ModuleRef<WorldStepModule> mWorldStepRef{this};   // soft: absent means clock mode
        Dia::ApplicationFlow::ModuleRef<Cluiche::AppFlow::MessageBusHostModule> mBusRef{this};
        Dia::ApplicationFlow::ModuleRef<WorldGenerationModule> mWorldGenRef{this};   // soft: absent means no world id
    };
}
