// A4 weather debug (Feature 5, task 15a; `influence` added by Feature 7 task 20): the eight sim-hosted `cow.weather.*` names, registered all-or-nothing through the
// kit's SimCommandSet, and the handlers behind them. Everything here runs on SimPU.
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/weather-debug.md ("Commands", "Queries", AC 12-15, 19)
//
// Names: force, wind, params, state, load_preset, influence (commands); find, info (queries). `cow.weather.reload` is
// retired and not registered. `force` action `storm` is a thin AddInfluence call (source "debug.force"; no hold is queued). Arguments are JSON objects; verbs are selected by
// `action` (force, wind, state, params), `what` (find, info) or `name` (load_preset). Every mutation is queued on the
// stage and applies at the next Capture. A bad input returns {"success":false,"error":"<field>: <why>","field":"<field>"}
// and queues nothing.
#pragma once

#include <Modules/Weather/WeatherInfluenceCommands.h>
#include <Shared/Debug/ParamCommandHelper.h>
#include <Shared/Debug/SimCommandSet.h>
#include <Shared/Weather/Debug/IPrecipitationHistory.h>
#include <Shared/Weather/Debug/WeatherCommand.h>
#include <Shared/Weather/WeatherStage.h>
#include <Shared/World/WorldSimNames.h>

#include <DiaAttribute/ParameterFile.h>
#include <DraoiHexWorld/CellVocabulary.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace CoW {
namespace WeatherDebug {

// Where `load_preset` finds preset documents. SimPU only.
class IWeatherPresetSource
{
public:
    virtual ~IWeatherPresetSource() {}
    // Fills `names` (cleared first) with the available preset ids, ascending.
    virtual void List(std::vector<std::string>& names) = 0;
    // Reads and parses preset `name` (one of List). false + error when unreadable or not JSON.
    virtual bool Load(const char* name, Json::Value& doc, std::string& error) = 0;
};

// The shipped presets: <assetRoot>/Global/Weather/Presets/<id>.weather_preset.json (the World::PresetPath layout).
// assetRoot is relative to the working directory (the repo root) unless absolute.
class DirectoryPresetSource : public IWeatherPresetSource
{
public:
    explicit DirectoryPresetSource(const std::string& assetRoot = "Cluiche/Assets/CoW") : mRoot(assetRoot) {}
    void List(std::vector<std::string>& names) override;
    bool Load(const char* name, Json::Value& doc, std::string& error) override;

private:
    std::string mRoot;
};

class WeatherCommands
{
public:
    static const uint32_t kCommandCount = 9;

    explicit WeatherCommands(Weather::WeatherStage& stage);
    WeatherCommands(const WeatherCommands&) = delete;
    WeatherCommands& operator=(const WeatherCommands&) = delete;
    ~WeatherCommands();

    // Registers the nine names on `host` all-or-nothing (SimCommandSet). false: nothing is left registered and
    // FailedEntry() names the entry the host refused. The host must outlive the registration (Unregister before it dies).
    bool Register(Debug::ISimCommandHost& host);
    void Unregister();
    bool IsRegistered() const { return mRegistered; }
    // The name of the entry whose registration failed in the last Register; empty after a success.
    const char* FailedEntry() const { return mFailedEntry; }

    // ---- seams the host stage supplies; every unset one fails loudly (an error reply naming it), never silently ----
    // find droughts: the precipitation history (null = "history recorder unavailable").
    void SetHistoryProvider(const Weather::IPrecipitationHistory* history) { mHistory = history; }
    // find droughts: one region id per cell, cellCount entries (null = "region ids unavailable").
    void SetRegionIds(const Draoi::HexWorld::RegionId* regionIds) { mRegionIds = regionIds; }
    // wind set_region: selector or region name -> cells (null or unknown name = an error naming `selector`). Output is
    // sorted, de-duplicated and range-checked here, so the resolver need not.
    void SetSelectorResolver(Weather::WeatherCommandContext::SelectorResolver resolver) { mResolver = std::move(resolver); }
    // load_preset: where presets come from (default: DirectoryPresetSource over the shipped assets). Borrowed.
    void SetPresetSource(IWeatherPresetSource* source) { mPresets = source != nullptr ? source : &mDefaultPresets; }
    // state export / import directory (default Weather::kDefaultStateDirectory).
    void SetStateDirectory(const std::string& directory) { mStateDirectory = directory; }
    // state import validates against this record spec (null result = the save schema is not configured yet).
    void SetRecordSpecSource(std::function<const WorldStep::RecordSpec*()> source) { mSpecSource = std::move(source); }
    // The day the next Capture runs and the defer lag. Unset = unknown: replies then omit effectiveDay/visibleDay.
    void SetDayProvider(Debug::ParamCommandHelper::DayProvider provider) { mDayProvider = std::move(provider); }
    // info memory: whether the cell layers are registered (default false).
    void SetLayersRegisteredSource(std::function<bool()> source) { mLayersRegistered = std::move(source); }
    // params save_defaults: the sidecar text and path, and its writer (unset = save_defaults replies with an error).
    void SetSidecarIO(Debug::ParamCommandHelper::SidecarReadFn read, Debug::ParamCommandHelper::SidecarWriteFn write)
    {
        mSidecarRead = std::move(read);
        mSidecarWrite = std::move(write);
        mParamsFile = nullptr;   // rebuilt with the new seams on the next use
    }

    // ---- handlers (what the registered names call; tests call them directly) ----
    Json::Value Force(const Json::Value& args);
    Json::Value Wind(const Json::Value& args);
    Json::Value Params(const Json::Value& args);
    Json::Value State(const Json::Value& args);
    Json::Value LoadPreset(const Json::Value& args);
    Json::Value Find(const Json::Value& args);
    Json::Value Info(const Json::Value& args);
    Json::Value Influence(const Json::Value& args) { return mInfluence.Handle(args); }
    // cow.weather.records {action: list|reload}: the influence kinds file through the kit records helper (queued, strict).
    Json::Value Records(const Json::Value& args) { return mStage.InfluenceKindRecords().Handle(args); }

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

    Weather::WeatherCommandContext MakeContext() const;
    Json::Value Reject(const char* verb, const char* field, const char* message) const;
    Json::Value Refuse(const char* verb, const char* message) const;
    Json::Value Queued(uint32_t count) const;
    void AddDay(Json::Value& reply) const;
    bool EnsureParams();   // (re)builds the ParamCommandHelper over the stage's current ParameterFile
    bool Parse(Weather::WeatherVerb verb, const char* verbName, const char* fallbackField, const Json::Value& args,
               Weather::WeatherCommand& cmd, Json::Value& reply) const;
    Json::Value Mutate(const char* verb, const Weather::WeatherCommand& cmd);
    Json::Value SystemAction(const std::string& action, const Json::Value& args);   // the helper's hook: `cycle`
    Json::Value CycleAction(const Json::Value& args);                               // params action:cycle (climate cycles, Feature 8)
    Json::Value InfoCycles(const Weather::WeatherCommand& cmd) const;               // info what:cycles
    Json::Value QueryReply(const char* verb, Json::Value reply) const;

    Weather::WeatherStage& mStage;
    WeatherInfluenceCommands mInfluence{mStage};
    World::Name mNames[kCommandCount];
    const char* mFailedEntry = "";
    bool mRegistered = false;

    const Weather::IPrecipitationHistory* mHistory = nullptr;
    const Draoi::HexWorld::RegionId* mRegionIds = nullptr;
    Weather::WeatherCommandContext::SelectorResolver mResolver;
    DirectoryPresetSource mDefaultPresets;
    IWeatherPresetSource* mPresets = &mDefaultPresets;
    std::string mStateDirectory;
    std::function<const WorldStep::RecordSpec*()> mSpecSource;
    Debug::ParamCommandHelper::DayProvider mDayProvider;
    std::function<bool()> mLayersRegistered;
    Debug::ParamCommandHelper::SidecarReadFn mSidecarRead;
    Debug::ParamCommandHelper::SidecarWriteFn mSidecarWrite;

    Dia::Attribute::ParameterFile mUnloadedFile;   // stands in while the stage has no loaded parameter file
    std::unique_ptr<Debug::ParamCommandHelper> mParams;
    Dia::Attribute::ParameterFile* mParamsFile = nullptr;

    CountingHost mHost;           // declared before the set: it must outlive the set's unregister
    Debug::SimCommandSet mSet;
};

}  // namespace WeatherDebug
}  // namespace CoW
