#include "Game/GameSpeed/GameSpeedControllerModule.h"

#include <DiaApplicationFlow/RegistrationMacrosV2.h>
#include <DiaApplicationFlow/ProcessingUnit.h>
#include <DiaCore/SimTime/SimTimeDomain.h>
#include <DiaCore/Json/external/json/json.h>
#include <DiaAPI/CommandRegistry/ValueParam.h>
#include <DiaDebugServer/SimHelpInfo.h>
#include <cmath>
#include <DiaObservation/Health/HealthRegistry.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Profile/DiaProfile.h>
#include <DiaObservation/Trace/DiaTrace.h>
#include <DiaSaveGame/SaveContext.h>
#include <DiaSaveGame/LoadContext.h>

namespace CoW {

const Dia::Core::StringCRC GameSpeedControllerModule::kTypeId("GameSpeedControllerModule");

namespace {
    using Dia::Observation::Metric::MetricRegistry;

    // Reads "wall_seconds_per_day": { "slow", "normal", "fast", "fastest" }. Missing keys keep defaults.
    // Returns false if the block is present but malformed.
    // Reads "calendar": { "periods": [ { "name", "multiple" } ... ], "bands": [ "name" ... ] }.
    // An absent block keeps the default (CoWCalendar()); a present block replaces it entirely, so an empty
    // "periods" array configures no calendar. Returns false if the block is malformed or invalid.
    bool ParseCalendar(const Json::Value& root, Calendar& out)
    {
        if (!root.isMember("calendar"))
            return true;
        const Json::Value& block = root["calendar"];
        if (!block.isObject())
            return false;

        Calendar parsed;
        if (block.isMember("periods"))
        {
            const Json::Value& periods = block["periods"];
            if (!periods.isArray())
                return false;
            for (const Json::Value& p : periods)
            {
                if (!p.isObject() || !p["name"].isString() || !p["multiple"].isUInt64())
                    return false;
                parsed.periods.push_back({ p["name"].asString(), p["multiple"].asUInt64() });
            }
        }
        if (block.isMember("bands"))
        {
            const Json::Value& bands = block["bands"];
            if (!bands.isArray())
                return false;
            for (const Json::Value& b : bands)
            {
                if (!b.isString())
                    return false;
                parsed.bandNames.push_back(b.asString());
            }
        }
        if (!parsed.IsValid())
            return false;
        out = std::move(parsed);
        return true;
    }

    bool ParseConfig(const Json::Value& root, SpeedPresetConfig& out)
    {
        if (!root.isMember("wall_seconds_per_day"))
            return true;
        const Json::Value& block = root["wall_seconds_per_day"];
        if (!block.isObject())
            return false;

        static const char* const kKeys[4] = { "slow", "normal", "fast", "fastest" };
        for (int i = 0; i < 4; ++i)
        {
            if (!block.isMember(kKeys[i]))
                continue;
            if (!block[kKeys[i]].isNumeric())
                return false;
            out.wallSecondsPerDay[i] = block[kKeys[i]].asFloat();
        }
        return true;
    }
}

namespace {
    // Registration surface over the SimQueryHostModule, so every name is also announced to the Main-side DebugServer.
    class ModuleHostAdapter : public Debug::ISimCommandHost
    {
    public:
        explicit ModuleHostAdapter(Cluiche::AppFlow::SimQueryHostModule& host) : mHost(host) {}
        bool RegisterQuery(const Dia::Core::StringCRC& name, const Dia::DebugServer::SimHelpInfo& help, Handler handler) override
        {
            return mHost.RegisterQuery(name.AsChar(), help, handler);
        }
        bool RegisterCommand(const Dia::Core::StringCRC& name, const Dia::DebugServer::SimHelpInfo& help, Handler handler) override
        {
            return mHost.RegisterCommand(name.AsChar(), help, handler);
        }
        bool Unregister(const Dia::Core::StringCRC& name, Debug::EntryKind) override
        {
            mHost.UnregisterQuery(name.AsChar());
            return true;
        }
    private:
        Cluiche::AppFlow::SimQueryHostModule& mHost;
    };

    Json::Value CommandError(const char* error)
    {
        Json::Value r(Json::objectValue);
        r["success"] = false;
        r["accepted"] = false;
        r["error"] = error;
        return r;
    }
}

GameSpeedControllerModule::GameSpeedControllerModule(const Dia::Core::StringCRC& instanceId)
    : SimModule(instanceId)
{}

// Out of line so the debug domain type is complete where it is destroyed.
GameSpeedControllerModule::~GameSpeedControllerModule()
{
    // Destroyed without a Stop: never leave a dangling reporter in the process-wide registry.
    if (mHealthRegistered)
    {
        Dia::Observation::Health::HealthRegistry::Instance().Unregister(&mHealth);
        mHealthRegistered = false;
    }
}

bool GameSpeedControllerModule::RequestSpeed(SpeedTier tier)
{
    Cluiche::AppFlow::MessageBusHostModule* host = mBus.Get();
    if (!host)
        return false;
    SpeedChangeRequested request;
    request.tier = tier;
    return host->GetBus().Broadcast(request);
}

bool GameSpeedControllerModule::RequestManualAdvance(uint32_t days)
{
    Cluiche::AppFlow::MessageBusHostModule* host = mBus.Get();
    if (!host || days == 0)
    {
        DIA_LOG_WARNING("CoW", "GameSpeedControllerModule: manual advance refused (%s)", host ? "zero days" : "message bus unavailable");
        return false;
    }
    const uint32_t previousQueue = mQueuedStepDays;
    mQueuedStepDays = days - 1;
    if (!host->GetBus().Broadcast(ManualAdvanceRequested{}))
    {
        mQueuedStepDays = previousQueue;
        DIA_LOG_WARNING("CoW", "GameSpeedControllerModule: manual advance broadcast failed");
        return false;
    }
    return true;
}

Json::Value GameSpeedControllerModule::HandleSetSpeed(const Json::Value& args)
{
    if (!args.isObject() || !args.isMember("tier") || !args["tier"].isNumeric())
        return CommandError("tier is required: a number 0..4 (Paused, Slow, Normal, Fast, Fastest)");
    const double raw = args["tier"].asDouble();
    const long tier = std::lround(raw);
    if (raw != static_cast<double>(tier) || tier < 0 || tier > static_cast<long>(SpeedTier::Fastest))
        return CommandError("tier out of range: expected an integer 0..4 (Paused, Slow, Normal, Fast, Fastest)");

    Json::Value r(Json::objectValue);
    if (!RequestSpeed(static_cast<SpeedTier>(tier)))
    {
        r["success"] = false;
        r["accepted"] = false;
        r["reason"] = "message bus unavailable";
        r["error"] = "message bus unavailable";
        return r;
    }
    r["success"] = true;
    r["accepted"] = true;
    r["tier"] = static_cast<int>(tier);
    return r;
}

Json::Value GameSpeedControllerModule::HandleStep(const Json::Value& args)
{
    double days = 1.0;
    if (args.isObject() && args.isMember("days"))
    {
        if (!args["days"].isNumeric())
            return CommandError("days must be a number 1..100000");
        days = args["days"].asDouble();
    }
    if (days < 1.0 || days > static_cast<double>(kMaxStepDays) || days != std::floor(days))
        return CommandError("days out of range: expected an integer 1..100000");

    Json::Value r(Json::objectValue);
    const char* reason = nullptr;
    if (!mController.IsPaused())
        reason = "not paused: manual step is only accepted while the game is paused";
    else if (!RequestManualAdvance(static_cast<uint32_t>(days)))
        reason = "message bus unavailable";
    if (reason != nullptr)
    {
        r["success"] = false;
        r["accepted"] = false;
        r["reason"] = reason;
        r["error"] = reason;
        if (mStepRejectedCounter)
            mStepRejectedCounter->Inc();
        DIA_LOG_WARNING("CoW", "GameSpeedControllerModule: %s rejected (%s)", kStepCommandName, reason);
        return r;
    }
    r["success"] = true;
    r["accepted"] = true;
    r["days"] = static_cast<Json::UInt>(days);
    return r;
}

bool GameSpeedControllerModule::RegisterCommandsOn(Debug::ISimCommandHost& host)
{
    using Dia::API::ValueParam;
    using Debug::EntryKind;
    using Debug::SimCommandEntry;

    static const ValueParam kSetSpeedParams[] = {
        { "tier", "int", true, "Speed tier: 0 Paused, 1 Slow, 2 Normal, 3 Fast, 4 Fastest" } };
    static const ValueParam kStepParams[] = {
        { "days", "int", false, "Days to advance, 1..100000 (default 1); rejected unless the game is paused" } };

    SimCommandEntry entries[2];
    entries[0].name = kSetSpeedCommandName;
    entries[0].kind = EntryKind::kCommand;
    entries[0].help.meta.description = "Set the game speed tier (0 Paused .. 4 Fastest)";
    entries[0].help.meta.category = "gamespeed";
    entries[0].help.meta.owner = "GameSpeedControllerModule";
    entries[0].help.meta.effect = Dia::API::CommandEffect::kControl;
    entries[0].help.meta.params = kSetSpeedParams;
    entries[0].help.meta.paramCount = 1;
    entries[0].handler = [this](const Json::Value& args) { return HandleSetSpeed(args); };

    entries[1].name = kStepCommandName;
    entries[1].kind = EntryKind::kCommand;
    entries[1].help.meta.description = "Advance the paused game by whole days (rejected unless paused)";
    entries[1].help.meta.category = "gamespeed";
    entries[1].help.meta.owner = "GameSpeedControllerModule";
    entries[1].help.meta.effect = Dia::API::CommandEffect::kControl;
    entries[1].help.meta.params = kStepParams;
    entries[1].help.meta.paramCount = 1;
    entries[1].handler = [this](const Json::Value& args) { return HandleStep(args); };

    mCommandsRegistered = mCommandSet.RegisterAll(host, entries, 2, "GameSpeedControllerModule");
    if (mCommandsRegistered)
        DIA_LOG_INFO("CoW", "GameSpeedControllerModule: cow.gamespeed.* commands registered");
    else
        DIA_LOG_ERROR("CoW", "GameSpeedControllerModule: cow.gamespeed.* registration failed and was rolled back");
    return mCommandsRegistered;
}

void GameSpeedControllerModule::TryRegisterCommands()
{
    if (mCommandsAttempted)
        return;
    Cluiche::AppFlow::SimQueryHostModule* host = mSimQueryHost.Get();
    if (!host)
        return;   // not resolvable yet (or not wired in this app): retried on the next update
    mCommandsAttempted = true;
    mHostAdapter.reset(new ModuleHostAdapter(*host));
    RegisterCommandsOn(*mHostAdapter);
}

void GameSpeedControllerModule::UnregisterCommands()
{
    mCommandSet.UnregisterAll();
    mCommandsRegistered = false;
}

void GameSpeedControllerModule::OnConfigure(const char* configJson)
{
    mPendingConfig = DefaultSpeedPresetConfig();
    mPendingCalendar = CoWCalendar();
    mConfigParseFailed = false;
    if (configJson == nullptr || configJson[0] == '\0')
        return;

    Json::Value root;
    Json::Reader reader;
    if (!reader.parse(configJson, root) || !root.isObject() || !ParseConfig(root, mPendingConfig) || !ParseCalendar(root, mPendingCalendar))
    {
        mConfigParseFailed = true;
        mPendingConfig = DefaultSpeedPresetConfig();
        mPendingCalendar = CoWCalendar();
    }
}

Dia::ApplicationFlow::StartResult GameSpeedControllerModule::DoStart()
{
    using Dia::ApplicationFlow::StartResult;
    DIA_TRACE_ZONE("GameSpeedControllerModule::DoStart", Dia::Observation::Trace::Category::kNone);

    Cluiche::AppFlow::MessageBusHostModule* host = mBus.Get();
    if (!host)
        return StartResult::kLoading;

    auto& metrics = MetricRegistry::Instance();
    mDayGauge              = metrics.RegisterGauge(Dia::Core::StringCRC("cow.gamespeed.day"));
    mTierGauge             = metrics.RegisterGauge(Dia::Core::StringCRC("cow.gamespeed.tier"));
    mPausedGauge           = metrics.RegisterGauge(Dia::Core::StringCRC("cow.gamespeed.paused"));
    mModalDepthGauge       = metrics.RegisterGauge(Dia::Core::StringCRC("cow.gamespeed.modal_depth"));
    mCarryGauge            = metrics.RegisterGauge(Dia::Core::StringCRC("cow.gamespeed.carry_days"));
    mTickCounter           = metrics.RegisterCounter(Dia::Core::StringCRC("cow.gamespeed.ticks"));
    mStepCounter           = metrics.RegisterCounter(Dia::Core::StringCRC("cow.gamespeed.steps"));
    mStepRejectedCounter   = metrics.RegisterCounter(Dia::Core::StringCRC("cow.gamespeed.steps_rejected"));
    mSpeedChangeCounter    = metrics.RegisterCounter(Dia::Core::StringCRC("cow.gamespeed.speed_changes"));
    mPublishDroppedCounter = metrics.RegisterCounter(Dia::Core::StringCRC("cow.gamespeed.tick_publish_dropped"));
    mClockBackwardsCounter = metrics.RegisterCounter(Dia::Core::StringCRC("cow.gamespeed.clock_backwards"));
    mConfigFallbackCounter = metrics.RegisterCounter(Dia::Core::StringCRC("cow.gamespeed.config_fallbacks"));

    // Validate the preset config against the SimPU rate; fall back to defaults if invalid.
    const float simHz = GetProcessingUnit() ? GetProcessingUnit()->GetFrequencyHz() : 30.0f;
    SpeedPresetConfig config = mPendingConfig;
    mUsingFallbackConfig = false;
    if (mConfigParseFailed)
    {
        DIA_LOG_ERROR("CoW", "GameSpeedControllerModule: config block malformed, using default presets");
        mUsingFallbackConfig = true;
    }
    else
    {
        const PresetConfigError error = ValidateSpeedPresetConfig(config, simHz);
        if (error != PresetConfigError::None)
        {
            DIA_LOG_ERROR("CoW", "GameSpeedControllerModule: invalid preset config (%s) at %.1f Hz, using default presets",
                          PresetConfigErrorName(error), simHz);
            mUsingFallbackConfig = true;
        }
    }
    if (mUsingFallbackConfig)
    {
        config = DefaultSpeedPresetConfig();
        mConfigFallbackCounter->Inc();
    }
    mController = GameSpeedController(config, mPendingCalendar);
    mDayClock.Reset();
    mPendingAccumulatedUs = 0;
    mAppliedValid = false;
    mStepPending = false;
    mQueuedStepDays = 0;
    mAwaitStepTick = false;
    mClockResetPending = true;
    mPublishFailed = false;
    mBackwardsSeen = 0;

    Dia::MessageBus::Bus& bus = host->GetBus();
    bus.RegisterType<SimulationTick, 16>();
    bus.RegisterType<SpeedChangeRequested, 16>();
    bus.RegisterType<ManualAdvanceRequested, 16>();
    bus.RegisterType<ModalOpened, 16>();
    bus.RegisterType<ModalClosed, 16>();
    bus.RegisterType<WorldGenerationComplete, 4>();
    bus.RegisterProducer<SimulationTick>(GetInstanceId());

    mSubscriptions[0] = bus.Subscribe<SpeedChangeRequested>(GetInstanceId(),
        [this](const SpeedChangeRequested& msg) {
            const GameSpeedState before = mController.GetState();
            mController.OnSpeedChangeRequested(msg.tier);
            LogTransition("SpeedChangeRequested", before);
        });
    mSubscriptions[1] = bus.Subscribe<ManualAdvanceRequested>(GetInstanceId(),
        [this](const ManualAdvanceRequested&) {
            if (mController.OnManualAdvanceRequested())
            {
                mStepPending = true;
            }
            else
            {
                mQueuedStepDays = 0;
                mStepRejectedCounter->Inc();
                DIA_LOG_WARNING("CoW", "GameSpeedControllerModule: manual advance rejected, game is running (%s)",
                                SpeedTierName(mController.GetState().speedTier));
            }
        });
    mSubscriptions[2] = bus.Subscribe<ModalOpened>(GetInstanceId(),
        [this](const ModalOpened&) {
            const GameSpeedState before = mController.GetState();
            mController.OnModalOpened();
            LogTransition("ModalOpened", before);
        });
    mSubscriptions[3] = bus.Subscribe<ModalClosed>(GetInstanceId(),
        [this](const ModalClosed&) {
            const GameSpeedState before = mController.GetState();
            mController.OnModalClosed();
            LogTransition("ModalClosed", before);
        });
    mSubscriptions[4] = bus.Subscribe<WorldGenerationComplete>(GetInstanceId(),
        [this](const WorldGenerationComplete&) {
            const GameSpeedState before = mController.GetState();
            mController.OnNewGame();
            mStepPending = false;
            mQueuedStepDays = 0;
            mAwaitStepTick = false;
            mClockResetPending = true;
            mPendingAccumulatedUs = 0;
            LogTransition("WorldGenerationComplete", before);
        });

    bool subscriptionsOk = true;
    for (const auto& handle : mSubscriptions)
        subscriptionsOk = subscriptionsOk && handle.IsValid();
    if (!subscriptionsOk)
    {
        DIA_LOG_ERROR("CoW", "GameSpeedControllerModule: a bus subscription failed (handler pool full?)");
        mHealth.IncrementErrors();
    }
    mSubscriptionsFailed = !subscriptionsOk;

#ifdef DIA_DEBUG
    mDebugDomain = std::make_unique<GameSpeedDebugDomain>(*this);
    mDomainRegistered = false;
#endif

    Dia::Observation::Health::HealthRegistry::Instance().Register(&mHealth);
    mHealthRegistered = true;
    UpdateGauges();
    UpdateHealth();
    mCommandsAttempted = false;
    TryRegisterCommands();

    DIA_LOG_INFO("CoW", "GameSpeedControllerModule: started at %.1f Hz, presets slow=%.3f normal=%.3f fast=%.3f fastest=%.3f s/day%s",
                 simHz, config.wallSecondsPerDay[0], config.wallSecondsPerDay[1], config.wallSecondsPerDay[2],
                 config.wallSecondsPerDay[3], mUsingFallbackConfig ? " (fallback)" : "");
    return StartResult::kReady;
}

void GameSpeedControllerModule::RestoreState(const GameSpeedState& saved, int64_t accumulatedUs)
{
    const GameSpeedState before = mController.GetState();
    mController.RestoreState(saved);
    mStepPending = false;
    mQueuedStepDays = 0;
    mAwaitStepTick = false;
    mClockResetPending = true;
    mPendingAccumulatedUs = accumulatedUs;

    // Apply the restored scale at once: the queued path would let one more tick run at the old scale.
    if (Dia::ApplicationFlow::ProcessingUnit* pu = GetProcessingUnit())
    {
        const float scale = mController.GetTimeScale();
        pu->GetWorldDomain().SetScaleImmediate(scale);
        mAppliedScale = scale;
        mAppliedValid = true;
    }
    LogTransition("RestoreState", before);
}

void GameSpeedControllerModule::ApplyClockState()
{
    Dia::ApplicationFlow::ProcessingUnit* pu = GetProcessingUnit();
    if (!pu)
        return;
    Dia::SimTime::SimTimeDomain& domain = pu->GetWorldDomain();

    // Pause is scale 0, NOT SimTimeDomain::Pause(): a paused world domain stops the whole SimPU
    // forward pass, so no module (including this one and the bus) would run to resume it.
    // The scale takes effect on the following sim tick (TimeServer queues it).
    const float scale = mController.GetTimeScale();
    if (!mAppliedValid || scale != mAppliedScale)
    {
        domain.SetScale(scale);
        mAppliedScale = scale;
    }
    mAppliedValid = true;
}

void GameSpeedControllerModule::LogTransition(const char* cause, const GameSpeedState& before) const
{
    const GameSpeedState& now = mController.GetState();
    if (now.speedTier != before.speedTier || now.pauseSource != before.pauseSource
        || now.modalDepth != before.modalDepth || now.dayCounter != before.dayCounter)
    {
        DIA_LOG_INFO("CoW", "GameSpeedController: %s -> tier %s->%s, pause %d->%d, modalDepth %u->%u, day %llu",
                     cause, SpeedTierName(before.speedTier), SpeedTierName(now.speedTier),
                     static_cast<int>(before.pauseSource), static_cast<int>(now.pauseSource),
                     static_cast<unsigned>(before.modalDepth), static_cast<unsigned>(now.modalDepth),
                     static_cast<unsigned long long>(now.dayCounter));
        if (mSpeedChangeCounter && now.speedTier != before.speedTier)
            mSpeedChangeCounter->Inc();
    }
    else
    {
        DIA_LOG_DEBUG("CoW", "GameSpeedController: %s ignored (no state change)", cause);
    }
}

void GameSpeedControllerModule::PublishTick()
{
    Cluiche::AppFlow::MessageBusHostModule* host = mBus.Get();
    const uint64_t day = mController.AdvanceDay();

    SimulationTick tick;
    tick.day  = day;
    tick.band = static_cast<TimeBand>(mController.GetCalendar().BandOf(day));

    if (host && host->GetBus().Broadcast(tick))
    {
        mPublishFailed = false;
        mTickCounter->Inc();
        if (tick.band >= TimeBand::Season)
        {
            DIA_LOG_INFO("CoW", "GameSpeedController: day %llu (%s)", static_cast<unsigned long long>(day), mController.GetCalendar().BandName(static_cast<uint8_t>(tick.band)));
        }
    }
    else
    {
        mPublishFailed = true;
        mPublishDroppedCounter->Inc();
        mHealth.IncrementErrors();
        DIA_LOG_ERROR("CoW", "GameSpeedController: SimulationTick for day %llu could not be published",
                      static_cast<unsigned long long>(day));
    }
}

void GameSpeedControllerModule::UpdateGauges()
{
    const GameSpeedState& s = mController.GetState();
    mDayGauge->Set(static_cast<double>(s.dayCounter));
    mTierGauge->Set(static_cast<double>(static_cast<int>(s.speedTier)));
    mPausedGauge->Set(mController.IsPaused() ? 1.0 : 0.0);
    mModalDepthGauge->Set(static_cast<double>(s.modalDepth));
    mCarryGauge->Set(static_cast<double>(mDayClock.CarryDays()));
}

void GameSpeedControllerModule::UpdateHealth()
{
    if (mSubscriptionsFailed)
        mHealth.SetFailing(Dia::Core::StringCRC("subscription_failed"));
    else if (mPublishFailed)
        mHealth.SetFailing(Dia::Core::StringCRC("tick_publish_failed"));
    else if (mDayClock.CarryDays() > 0)
        mHealth.SetDegraded(Dia::Core::StringCRC("day_ticks_lagging"));
    else if (mUsingFallbackConfig)
        mHealth.SetDegraded(Dia::Core::StringCRC("fallback_preset_config"));
    else
        mHealth.SetOK();
}

void GameSpeedControllerModule::DoUpdate(const Dia::SimTime::SimTimeContext& ctx)
{
    DIA_TRACE_ZONE("GameSpeedControllerModule::DoUpdate", Dia::Observation::Trace::Category::kNone);
    DIA_PROFILE_SCOPE("GameSpeedControllerModule::DoUpdate", Dia::Observation::Trace::Category::kNone);

    if (mClockResetPending)
    {
        mDayClock.Reset();
        mDayClock.SetAccumulatedUs(mPendingAccumulatedUs);   // 0 unless a save v2 restore asked for more
        mPendingAccumulatedUs = 0;
        mClockResetPending = false;
    }

    // Bus handlers ran earlier this frame (the module depends on MessageBusHostModule).
    ApplyClockState();

    bool steppedThisFrame = false;
    if (mStepPending)
    {
        mStepPending = false;
        if (Dia::ApplicationFlow::ProcessingUnit* pu = GetProcessingUnit())
        {
            // Advance exactly to the next day boundary; the tick is published on the next sim frame.
            pu->GetWorldDomain().Step(Dia::Core::TimeRelative::CreateFromMicroseconds(
                static_cast<float>(mDayClock.RemainingUs())));
            mStepCounter->Inc();
            steppedThisFrame = true;
            mAwaitStepTick = true;
            DIA_LOG_DEBUG("CoW", "GameSpeedController: manual step to next day boundary");
        }
    }

    if (mDayClock.Advance(ctx.gameTime.AsLongLongInMicroseconds()))
        PublishTick();

    if (mAwaitStepTick && !steppedThisFrame)
    {
        mAwaitStepTick = false;
        if (mQueuedStepDays > 0 && mController.IsPaused())
        {
            --mQueuedStepDays;
            mStepPending = true;
        }
        else
        {
            mQueuedStepDays = 0;
        }
    }

    const uint32_t backwards = mDayClock.GetBackwardsCount();
    if (backwards != mBackwardsSeen)
    {
        mClockBackwardsCounter->Inc(backwards - mBackwardsSeen);
        DIA_LOG_WARNING("CoW", "GameSpeedController: game clock moved backwards (%u total)", backwards);
        mBackwardsSeen = backwards;
    }

    UpdateGauges();
    UpdateHealth();
    TryRegisterSaveParticipant();
    TryRegisterCommands();
#ifdef DIA_DEBUG
    TryRegisterDebugDomain();
#endif
}

void GameSpeedControllerModule::TryRegisterSaveParticipant()
{
    if (mSaveParticipantRegistered)
        return;
    if (SaveLoadModule* sl = mSaveLoad.Get())
    {
        mSaveParticipantRegistered = true;
        mSaveParticipantOwned = sl->RegisterParticipant(Dia::Core::StringCRC("game_speed"), &mSaveParticipant);
        if (mSaveParticipantOwned)
            DIA_LOG_INFO("CoW", "GameSpeedControllerModule: save participant 'game_speed' registered");
        else
            DIA_LOG_ERROR("CoW", "GameSpeedControllerModule: save participant 'game_speed' could not be registered");
    }
}

void GameSpeedControllerModule::UnregisterSaveParticipant()
{
    if (!mSaveParticipantRegistered)
        return;
    if (mSaveParticipantOwned)
    {
        if (SaveLoadModule* sl = mSaveLoad.Get())
            sl->UnregisterParticipant(Dia::Core::StringCRC("game_speed"));
    }
    mSaveParticipantRegistered = false;
    mSaveParticipantOwned = false;
}

void GameSpeedSaveParticipant::Serialize(Dia::SaveGame::SaveContext& ctx) const
{
    // v2 keys: acc_us (sub-day progress) and pre_modal_tier. The tier / pause source / modal depth are
    // deliberately NOT saved: a load always resumes paused (EC-03).
    ctx.Write(Dia::Core::StringCRC("day"), static_cast<int64_t>(mModule.GetController().GetState().dayCounter));
    ctx.Write(Dia::Core::StringCRC("acc_us"), mModule.GetAccumulatedUs());
    ctx.Write(Dia::Core::StringCRC("pre_modal_tier"), static_cast<int64_t>(mModule.GetController().GetState().preModalSpeedTier));
}

void GameSpeedSaveParticipant::Deserialize(Dia::SaveGame::LoadContext& ctx)
{
    int64_t day = 0;
    if (!ctx.Read(Dia::Core::StringCRC("day"), day) || day < 0)
    {
        DIA_LOG_ERROR("CoW", "GameSpeedSaveParticipant: missing or invalid 'day', state left unchanged");
        return;
    }
    GameSpeedState state;   // defaults: Paused tier, Player pause source, modalDepth 0
    state.dayCounter = static_cast<uint64_t>(day);

    // v1 saves carry the day only: the v2 keys are optional and default to a day start / Normal.
    int64_t accUs = 0;
    int64_t preModal = 0;
    if (!ctx.Read(Dia::Core::StringCRC("acc_us"), accUs))
        accUs = 0;
    if (ctx.Read(Dia::Core::StringCRC("pre_modal_tier"), preModal)
        && preModal >= 0 && preModal <= 255 && IsValidSpeedTier(static_cast<SpeedTier>(preModal)))
        state.preModalSpeedTier = static_cast<SpeedTier>(preModal);
    mModule.RestoreState(state, accUs);
}

#ifdef DIA_DEBUG
void GameSpeedControllerModule::TryRegisterDebugDomain()
{
    if (mDomainRegistered || !mDebugDomain)
        return;
    if (Cluiche::AppFlow::VisualDebuggerModule* vd = mVisualDebuggerRef.Get())
    {
        vd->RegisterDomain(*mDebugDomain);
        mDomainRegistered = true;
        DIA_LOG_INFO("CoW", "GameSpeedControllerModule: debug domain registered with the visual debugger");
    }
}

void GameSpeedControllerModule::UnregisterDebugDomain()
{
    if (!mDomainRegistered || !mDebugDomain)
        return;
    if (Cluiche::AppFlow::VisualDebuggerModule* vd = mVisualDebuggerRef.Get())
        vd->UnregisterDomain(*mDebugDomain);
    mDomainRegistered = false;
}
#endif

Dia::ApplicationFlow::StopResult GameSpeedControllerModule::DoStop()
{
#ifdef DIA_DEBUG
    UnregisterDebugDomain();
    mDebugDomain.reset();
#endif
    UnregisterSaveParticipant();
    UnregisterCommands();
    mCommandsAttempted = true;   // no re-registration after Stop
    for (auto& handle : mSubscriptions)
        handle = Dia::MessageBus::BusSubscriptionHandle();

    if (mHealthRegistered)
    {
        Dia::Observation::Health::HealthRegistry::Instance().Unregister(&mHealth);
        mHealthRegistered = false;
    }
    mDayGauge = mTierGauge = mPausedGauge = mModalDepthGauge = mCarryGauge = nullptr;
    mTickCounter = mStepCounter = mStepRejectedCounter = mSpeedChangeCounter = nullptr;
    mPublishDroppedCounter = mClockBackwardsCounter = mConfigFallbackCounter = nullptr;

    DIA_LOG_INFO("CoW", "GameSpeedControllerModule: stopped at day %llu",
                 static_cast<unsigned long long>(mController.GetState().dayCounter));
    return Dia::ApplicationFlow::StopResult::kDone;
}

} // namespace CoW

namespace { using GameSpeedControllerModule_ = CoW::GameSpeedControllerModule; }
DIA_MODULE(GameSpeedControllerModule_);
DIA_DESCRIBE(GameSpeedControllerModule_::kTypeId, "Game speed presets, pause rules and daily SimulationTick.");
