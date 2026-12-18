#pragma once
// WeatherScenarioHost: the WeatherTestbed stage's guided-scenario host (scenarios-and-walkthrough plan rows 16, 18, 19). It
// loads the vocabulary and the scenario folder, validates against the REAL command export (the help every registered sim-hosted
// name carries) once the weather commands exist, registers the three cow.scenario.* names through SimCommandSet, ticks the
// runner each Sim frame, and reports DiaObservation health (Degraded when a file was rejected or the vocabulary failed).
// Everything the stage owns reaches it through seams (world source, clock, view, command executor), so the host is unit-testable;
// WeatherTestbedModule supplies the production ones. SimPU only.
// Spec: docs/specs/applications/cow/systems/weathertestbed/scenarios-and-walkthrough.md (ScenarioModule, Commands, Instrumentation).
#include <Shared/Debug/SimCommandSet.h>
#include <Shared/Scenarios/LiveCommandSink.h>
#include <Shared/Scenarios/ScenarioCommandList.h>
#include <Shared/Scenarios/ScenarioLoader.h>
#include <Shared/Scenarios/ScenarioRunner.h>
#include <Shared/Scenarios/ScenarioVocabulary.h>
#include <Shared/Scenarios/SimHostCatalogue.h>

#include <DiaDebugServer/SimQueryHost.h>
#include <DiaObservation/Health/IHealthReporter.h>
#include <DraoiHexWorldSimRunner/CheckRegistry.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace CoW {

class WeatherScenarioHost : public Dia::Observation::Health::IHealthReporter
{
public:
    static constexpr const char* kDefaultFolder = "Cluiche/Assets/CoW/Stages/WeatherTestbed/scenarios";
    static constexpr const char* kDefaultVocabulary = "Cluiche/Assets/CoW/Stages/WeatherTestbed/scenarios/vocabulary.json";
    static constexpr const char* kOwner = "WeatherTestbedModule";
    // Sim frames the library waits for the weather commands to be registered before it validates against what exists.
    static constexpr uint32_t kLoadWaitFrames = 600;

    struct Deps
    {
        // Required, borrowed.
        Scenarios::IWorldSource*  world = nullptr;
        Scenarios::IClockControl* clock = nullptr;
        Scenarios::IViewControl*  view = nullptr;
        // SimQueryHost::Execute in production.
        Scenarios::LiveCommandSink::Executor execute;
        // The real command export (borrowed). Null: setup lines are not checked against a catalogue (one Warning per file).
        const Dia::DebugServer::SimQueryHost* exportHost = nullptr;
        // The load waits until this name is registered on exportHost (the weather commands).
        std::string readyCommand = "cow.weather.params";
        // The world bundle ids a scenario may name, read when the library loads.
        std::function<std::vector<std::string>()> worldIds;
        // Resolves `<chosen>` (the storm cell) when a scenario runs. Unset: a line holding it fails the scenario.
        std::function<bool(std::string& value, std::string& error)> chosenCell;
        std::string folderPath = kDefaultFolder;
        std::string vocabularyPath = kDefaultVocabulary;
        const Scenarios::IFolderSource* folder = nullptr;   // test seam; default is a DirectoryFolderSource over folderPath
    };

    explicit WeatherScenarioHost(const Deps& deps);
    ~WeatherScenarioHost() override;
    WeatherScenarioHost(const WeatherScenarioHost&) = delete;
    WeatherScenarioHost& operator=(const WeatherScenarioHost&) = delete;

    // Loads the vocabulary, builds the library and registers the three names all-or-nothing. False: none registered (the
    // SimCommandSet logs the entry); the host stays stopped.
    bool Start(Debug::ISimCommandHost& commandHost);
    // Idempotent. Stops a running scenario (restoring the view defaults) and unregisters the names and the health reporter.
    void Stop();
    // Once per Sim frame: loads the library when due, then ticks the runner. `clockRunning`: the world clock is not paused.
    void Update(bool clockRunning);

    // The `scenario=<id>` launch parameter: run this scenario once, as soon as the library has loaded. An id the library
    // does not hold (or one that was rejected) starts nothing, logs an error and leaves the host Degraded. Empty clears it.
    void SetLaunchScenario(const std::string& id);
    const std::string& LaunchScenario() const { return mLaunchScenario; }

    bool IsStarted() const { return mStarted; }
    bool IsLoaded() const { return mLoaded; }
    Scenarios::ScenarioLibrary*  Library() { return mLibrary.get(); }
    Scenarios::ScenarioRunner&   Runner() { return mRunner; }
    // {started, loaded, scenarios, rejected, vocabulary, run:{...}}: the stage's scenario status (E2E).
    Json::Value Status() const;

    // IHealthReporter
    Dia::Core::StringCRC GetReporterName() const override;
    Dia::Observation::Health::Health Report() const override;

private:
    class WorldIds : public Scenarios::IWorldIds
    {
    public:
        bool HasWorld(const std::string& id) const override { return ids.count(id) != 0; }
        std::set<std::string> ids;
    };

    void TryLoad();
    void RunLaunchScenario();

    Deps mDeps;
    Scenarios::ScenarioVocabulary mVocabulary;
    bool mVocabularyOk = false;
    std::string mVocabularyError;
    std::unique_ptr<Scenarios::SimHostCatalogue> mCatalogue;
    Scenarios::LiveCommandSink mSink;
    Scenarios::ScenarioRunner mRunner;
    Draoi::HexWorld::SimRunner::CheckRegistry mRegistry;
    WorldIds mWorlds;
    std::unique_ptr<Scenarios::DirectoryFolderSource> mOwnedFolder;
    std::unique_ptr<Scenarios::ScenarioLibrary> mLibrary;
    std::unique_ptr<Scenarios::ScenarioCommandList> mCommands;
    bool mStarted = false;
    bool mLoaded = false;
    uint32_t mWaitFrames = 0;
    bool mHealthRegistered = false;
    std::string mLaunchScenario;
    bool mLaunchPending = false;
    bool mLaunchFailed = false;
};

} // namespace CoW
