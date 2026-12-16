// Hydrology debug Feature 5, task 23: the six sim-hosted `cow.hydro.*` names, registered all-or-nothing through the kit's
// SimCommandSet. Everything here runs on SimPU.
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-debug.md ("Commands", AC 18)
//
// Names: state, basins, find, balance (queries); preset (command); params (command, from ParamCommandHelper).
// Task 23 registers them with placeholder handlers that reply a "not implemented" error; tasks 24 and 25 fill the
// handlers in (HandleState/Basins/Find/Balance, then HandleParams/HandlePreset).
#pragma once

#include <Shared/Debug/ParamCommandHelper.h>
#include <Shared/Debug/SimCommandSet.h>
#include <Shared/WorldSimNames.h>
#include <World/Hydrology/Debug/HydrologyCommand.h>
#include <World/Hydrology/Debug/HydrologyCommandSink.h>
#include <World/Hydrology/Debug/HydroEventConfig.h>
#include <World/Hydrology/Debug/HydroFindQueries.h>
#include <World/Hydrology/Debug/BalanceRun.h>
#include <World/Hydrology/HydrologyStage.h>

#include <DiaAttribute/ParameterFile.h>

#include <memory>
#include <string>
#include <vector>

namespace CoW {
namespace Hydrology {

class HydrologyCommands
{
public:
    static const uint32_t kCommandCount = 6;

    // `stage` and `sink` are borrowed and must outlive this object. The sink is the mutation path (queued in the live
    // game, direct in headless runs).
    HydrologyCommands(HydrologyStage& stage, IHydrologyCommandSink& sink);
    HydrologyCommands(const HydrologyCommands&) = delete;
    HydrologyCommands& operator=(const HydrologyCommands&) = delete;
    ~HydrologyCommands();

    // Registers the six names on `host` all-or-nothing. false: nothing is left registered and FailedEntryName() names
    // the entry the host refused. The host must outlive the registration (Unregister before it dies).
    bool Register(Debug::ISimCommandHost& host);
    void Unregister();
    bool IsRegistered() const { return mRegistered; }
    // The name of the entry whose registration failed in the last Register; empty after a success.
    const char* FailedEntryName() const { return mFailedEntry; }

    // What `find kind=records` reads (borrowed, may be null: that kind then replies a field error) and the thresholds
    // `find` uses (flood_min_cells, dry_min_cells). Defaults: no tracker, default HydroEventConfig.
    void SetRecordTracker(const LakeRecordTracker* tracker) { mRecords = tracker; }
    void SetEventConfig(const HydroEventConfig& config) { mEventConfig = config; }

    // ---- seams the host (the module) supplies; an unset one fails loudly or omits, never guesses ----
    // The day the next Capture runs and the defer lag (the module computes it from the world step coordinator, as the Weather
    // testbed does). Unset: `params` replies omit effectiveDay/visibleDay rather than state a wrong day.
    void SetDayProvider(Debug::ParamCommandHelper::DayProvider provider) { mDayProvider = std::move(provider); }
    // params save_defaults: the sidecar text and path, and its writer (unset: save_defaults replies with an error).
    void SetSidecarIO(Debug::ParamCommandHelper::SidecarReadFn read, Debug::ParamCommandHelper::SidecarWriteFn write)
    {
        mSidecarRead = std::move(read);
        mSidecarWrite = std::move(write);
        mParamsFile = nullptr;   // rebuilt with the new seams on the next use
    }
    // Presets: the module injects the sink the commands mutate through (constructor argument): a QueuedSink in the live game,
    // a DirectSink over a loader in headless runs. The preset source is the sink's IHydrologyPresetLoader.

    // ---- handlers (what the registered names call; tests call them directly) ----
    // Read the committed sim only (SimPU). Any parse error replies { success:false, error:"<field>: ...", field }, queues
    // nothing and logs one Warning naming the verb and field; before the first world is ready they reply field "simulation".
    Json::Value HandleState(const Json::Value& args);     // task 24
    Json::Value HandleBasins(const Json::Value& args);    // task 24 (`from` / `next` are aliases of `cursor`)
    Json::Value HandleFind(const Json::Value& args);      // task 24
    Json::Value HandleBalance(const Json::Value& args);   // task 24
    Json::Value HandleParams(const Json::Value& args);    // task 25
    Json::Value HandlePreset(const Json::Value& args);    // task 25

private:
    // Forwards to the real host and counts attempts, so a failure can be pinned to the entry that was refused.
    class CountingHost : public Debug::ISimCommandHost
    {
    public:
        void Bind(Debug::ISimCommandHost* target) { mTarget = target; mAttempts = 0; }
        uint32_t Attempts() const { return mAttempts; }
        bool RegisterQuery(const Dia::Core::StringCRC& name, const Dia::DebugServer::SimHelpInfo& help, Handler handler) override;
        bool RegisterCommand(const Dia::Core::StringCRC& name, const Dia::DebugServer::SimHelpInfo& help, Handler handler) override;
        bool Unregister(const Dia::Core::StringCRC& name, Debug::EntryKind kind) override;

    private:
        Debug::ISimCommandHost* mTarget = nullptr;
        uint32_t mAttempts = 0;
    };

    void EnsureParams();   // (re)builds the ParamCommandHelper over the stage's current ParameterFile
    static Json::Value NotImplemented(const char* verb);
    static Json::Value Reject(const char* verb, const char* field, const char* message);
    // Parses `args` against the committed sim; on failure `reply` is the error reply. `sim` is non-null on success.
    bool ParseQuery(HydrologyVerb verb, const char* verbName, const Json::Value& args,
                    const Draoi::HexWorld::Hydrology::HydrologySimulation*& sim, HydrologyCommand& out, Json::Value& reply) const;
    Draoi::HexWorld::Hydrology::HydrologyParameters QueryParameters() const;

    const LakeRecordTracker* mRecords = nullptr;
    HydroEventConfig mEventConfig;
    HydrologyStage& mStage;
    IHydrologyCommandSink& mSink;
    std::string mFailedName;
    const char* mFailedEntry = "";
    bool mRegistered = false;

    Debug::ParamCommandHelper::DayProvider mDayProvider;
    Debug::ParamCommandHelper::SidecarReadFn mSidecarRead;
    Debug::ParamCommandHelper::SidecarWriteFn mSidecarWrite;
    std::vector<std::string> mReloadDeferred;   // init-only keys the last reload preview found would be deferred
    std::string mEnqueueError;                  // why the stage refused the last queued set (empty: it was full)

    Dia::Attribute::ParameterFile mUnloadedFile;  // stands in while the stage has no loaded parameter file
    std::unique_ptr<Debug::ParamCommandHelper> mParams;
    Dia::Attribute::ParameterFile* mParamsFile = nullptr;

    CountingHost mHost;   // declared before the set: it must outlive the set's unregister
    Debug::SimCommandSet mSet;
};

}  // namespace Hydrology
}  // namespace CoW
