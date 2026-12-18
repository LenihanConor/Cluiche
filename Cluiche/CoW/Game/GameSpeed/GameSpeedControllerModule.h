#pragma once
#include <DiaApplicationFlow/SimModule.h>
#include <DiaApplicationFlow/PUAffinity.h>
#include <DiaApplicationFlow/ModuleRefV2.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaMessageBus/BusSubscriptionHandle.h>
#include <DiaObservation/Health/HealthReporterBase.h>
#include <DiaObservation/Metric/MetricRegistry.h>
#include <Shared/CoWCalendar.h>
#include "Game/GameSpeed/GameSpeedMessages.h"
#include "World/WorldGen/WorldGenerationMessages.h"
#include "Modules/MessageBusHostModule.h"
#include "Game/Plumbing/SaveLoadModule.h"
#include "Modules/SimQueryHostModule.h"
#include "Shared/Debug/SimCommandSet.h"
#include <DiaSaveGame/ISaveable.h>
#include <cstdint>
#include <memory>

#ifdef DIA_DEBUG
#include "Modules/VisualDebuggerModule.h"
#include "Game/GameSpeed/GameSpeedDebugDomain.h"
#endif

namespace CoW {

// Reports Degraded when the module runs on fallback preset config or the one-tick-per-frame
// cap is lagging, and Failing when a SimulationTick could not be published.
class GameSpeedHealthReporter : public Dia::Observation::Health::HealthReporterBase
{
public:
    GameSpeedHealthReporter() { SetOK(); }
    Dia::Core::StringCRC GetReporterName() const override { return Dia::Core::StringCRC("GameSpeedControllerModule"); }
};

class GameSpeedControllerModule;

// E1 save participant: persists the day counter only; speed, pause source and modal depth reset
// on load and the restore always resumes paused (A2 EC-03).
class GameSpeedSaveParticipant : public Dia::SaveGame::ISaveable
{
public:
    explicit GameSpeedSaveParticipant(GameSpeedControllerModule& module) : mModule(module) {}
    void Serialize(Dia::SaveGame::SaveContext& ctx) const override;
    void Deserialize(Dia::SaveGame::LoadContext& ctx) override;
    uint32_t GetVersion() const override { return 2; }   // v2: + acc_us, pre_modal_tier (v1: day only)

private:
    GameSpeedControllerModule& mModule;
};

// Steers the SimPU world SimTimeDomain (scale / pause / step), turns passing game time into
// discrete day ticks, and publishes SimulationTick. DiaSimTime owns the clock; this only steers it.
// Spec: docs/specs/applications/cow/systems/gamespeedcontroller/gamespeedcontroller.md
class GameSpeedControllerModule : public Dia::ApplicationFlow::SimModule
{
public:
    static const Dia::Core::StringCRC kTypeId;
    static constexpr Dia::ApplicationFlow::PUAffinity kAllowedPUs = Dia::ApplicationFlow::PUAffinity::kSim;
    static constexpr const char* kDescription = "Game speed presets, pause rules and daily SimulationTick";

    // Sim-hosted commands (category "gamespeed"), available in every build. Both call the public Request* path.
    //   cow.gamespeed.set_speed {tier: 0..4}      SpeedTier Paused..Fastest
    //   cow.gamespeed.step {days: 1..100000}      manual advance (default 1); rejected unless the game is paused
    // Result: {success, accepted, [reason, error]}. A bad argument returns success:false with an error naming the field.
    static constexpr const char* kSetSpeedCommandName = "cow.gamespeed.set_speed";
    static constexpr const char* kStepCommandName = "cow.gamespeed.step";
    static constexpr uint32_t kMaxStepDays = 100000;

    explicit GameSpeedControllerModule(const Dia::Core::StringCRC& instanceId);
    ~GameSpeedControllerModule() override;

    // Read access for UI, debug and E1 only. Gameplay must subscribe to SimulationTick instead.
    const GameSpeedController& GetController() const { return mController; }
    const GameSpeedHealthReporter& GetHealthReporter() const { return mHealth; }
    // Sub-day progress (game microseconds toward the next day tick). Persisted by the save participant.
    int64_t GetAccumulatedUs() const { return mClockResetPending ? mPendingAccumulatedUs : mDayClock.GetAccumulatedUs(); }
    bool IsUsingFallbackConfig() const { return mUsingFallbackConfig; }
    // Posts SpeedChangeRequested on the bus (the same path every other requester uses).
    bool RequestSpeed(SpeedTier tier);
    // Posts ManualAdvanceRequested on the bus and queues days-1 further single-day steps (paused only; rejected
    // while running, which also drops the queue). One day boundary per sim frame pair. False if days == 0 or no bus.
    bool RequestManualAdvance(uint32_t days = 1);
    // Called by E1 on load. Always comes back paused.
    // `accumulatedUs` is the sub-day progress to resume from (0 = start of a day).
    void RestoreState(const GameSpeedState& saved, int64_t accumulatedUs = 0);
    // The ISaveable registered with SaveLoadModule when one exists (exposed for tests).
    Dia::SaveGame::ISaveable& GetSaveParticipant() { return mSaveParticipant; }

    // True once cow.gamespeed.set_speed / cow.gamespeed.step are registered (false without a SimQueryHostModule,
    // before DoStart and after DoStop).
    bool CommandsRegistered() const { return mCommandsRegistered; }
    // Registers both commands on 'host' all-or-nothing. 'host' must outlive the registration (UnregisterCommands or
    // destruction removes the names). SimPU thread only.
    bool RegisterCommandsOn(Debug::ISimCommandHost& host);
    void UnregisterCommands();

protected:
    void OnConfigure(const char* configJson) override;
    Dia::ApplicationFlow::StartResult DoStart() override;
    void DoUpdate(const Dia::SimTime::SimTimeContext& ctx) override;
    Dia::ApplicationFlow::StopResult DoStop() override;

private:
    void ApplyClockState();
    void PublishTick();
    void LogTransition(const char* cause, const GameSpeedState& before) const;
    void UpdateGauges();
    void UpdateHealth();
    void TryRegisterSaveParticipant();
    void UnregisterSaveParticipant();
    void TryRegisterCommands();
    Json::Value HandleSetSpeed(const Json::Value& args);
    Json::Value HandleStep(const Json::Value& args);

    Dia::ApplicationFlow::ModuleRef<Cluiche::AppFlow::MessageBusHostModule> mBus{this};
    Dia::ApplicationFlow::ModuleRef<SaveLoadModule> mSaveLoad{this};
    Dia::ApplicationFlow::ModuleRef<Cluiche::AppFlow::SimQueryHostModule> mSimQueryHost{this};
    bool mCommandsRegistered = false;
    bool mCommandsAttempted = false;                        // the SimQueryHostModule resolved and registration was tried
    std::unique_ptr<Debug::ISimCommandHost> mHostAdapter;   // declared before the set: outlives its destructor's unregister
    Debug::SimCommandSet mCommandSet;
    GameSpeedSaveParticipant mSaveParticipant{*this};
    bool mSaveParticipantRegistered = false;   // registration attempted (one try)
    bool mSaveParticipantOwned = false;        // our registration succeeded; only then unregister

    SpeedPresetConfig   mPendingConfig = DefaultSpeedPresetConfig();
    Calendar            mPendingCalendar = CoWCalendar();
    bool                mConfigParseFailed = false;
    GameSpeedController mController{ DefaultSpeedPresetConfig() };
    DayClock            mDayClock;
    bool                mUsingFallbackConfig = false;

    Dia::MessageBus::BusSubscriptionHandle mSubscriptions[5];

    // Applied-to-domain cache so SetScale only runs on change.
    float mAppliedScale  = 0.0f;
    bool  mAppliedValid  = false;
    bool  mSubscriptionsFailed = false;
    bool  mStepPending   = false;
    bool  mAwaitStepTick = false;   // a step ran; its tick publishes on the following frame
    uint32_t mQueuedStepDays = 0;   // extra single-day steps still to run after the current one
    bool  mClockResetPending = false;
    int64_t mPendingAccumulatedUs = 0;   // applied after the pending clock reset
    bool  mPublishFailed = false;
    uint32_t mBackwardsSeen = 0;

#ifdef DIA_DEBUG
    void TryRegisterDebugDomain();
    void UnregisterDebugDomain();

    Dia::ApplicationFlow::ModuleRef<Cluiche::AppFlow::VisualDebuggerModule> mVisualDebuggerRef{this};
    std::unique_ptr<GameSpeedDebugDomain> mDebugDomain;
    bool mDomainRegistered = false;
#endif

    GameSpeedHealthReporter mHealth;
    bool mHealthRegistered = false;

    Dia::Observation::Metric::Gauge*   mDayGauge = nullptr;
    Dia::Observation::Metric::Gauge*   mTierGauge = nullptr;
    Dia::Observation::Metric::Gauge*   mPausedGauge = nullptr;
    Dia::Observation::Metric::Gauge*   mModalDepthGauge = nullptr;
    Dia::Observation::Metric::Gauge*   mCarryGauge = nullptr;
    Dia::Observation::Metric::Counter* mTickCounter = nullptr;
    Dia::Observation::Metric::Counter* mStepCounter = nullptr;
    Dia::Observation::Metric::Counter* mStepRejectedCounter = nullptr;
    Dia::Observation::Metric::Counter* mSpeedChangeCounter = nullptr;
    Dia::Observation::Metric::Counter* mPublishDroppedCounter = nullptr;
    Dia::Observation::Metric::Counter* mClockBackwardsCounter = nullptr;
    Dia::Observation::Metric::Counter* mConfigFallbackCounter = nullptr;
};

} // namespace CoW
