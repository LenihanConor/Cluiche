#pragma once
// ScenarioRunner: the guided-scenario state machine. Idle -> LoadingWorld -> SettingUp -> Ready -> Running, plus the terminal
// SetupFailed. Loads the scenario's world (skipped when it is already the ready current world), runs the setup lines in
// order through the command sink, shows the watch text, and steps the walkthrough on the shared world view. Pure over
// interfaces; SimPU only. Scenarios are for understanding: the verdict is the SLOW_ GoogleTest over the shared runner.
// Spec: docs/specs/applications/cow/systems/weathertestbed/scenarios-and-walkthrough.md (Scenario runner, Walkthrough;
//       AC 12-15, amended 2026-12-04 PD-015 and re-planned 2026-12-11 for the shared view).
#include "Catalogue.h"
#include "Scenario.h"
#include "ScenarioVocabulary.h"

#include <DiaCore/Json/external/json/json.h>

#include <functional>
#include <string>

namespace CoW {
namespace Scenarios {

enum class RunState { Idle, LoadingWorld, SettingUp, Ready, Running, SetupFailed };

class IWorldSource
{
public:
    virtual ~IWorldSource() = default;
    virtual std::string CurrentWorld() const = 0;                       // the loaded (or loading) bundle id
    virtual bool        IsReady() const = 0;                            // the current world is loaded and its weather spun up
    virtual bool        Request(const std::string& world, std::string& error) = 0;
    virtual bool        HasFailed(std::string& why) const = 0;          // the last request failed
};

// Runs one resolved setup command; the same dispatch the console uses (so a scenario does nothing the console cannot).
class IScenarioCommandSink
{
public:
    virtual ~IScenarioCommandSink() = default;
    virtual bool Execute(const std::string& command, const Json::Value& args, std::string& error) = 0;
};

class IClockControl
{
public:
    virtual ~IClockControl() = default;
    virtual void Pause() = 0;
};

// The shared world view, as the walkthrough drives it (the same actions its layer and overlay commands perform).
class IViewControl
{
public:
    virtual ~IViewControl() = default;
    virtual void ShowLayer(const std::string& layerId) = 0;
    virtual void SetOverlay(const std::string& overlayId, bool on) = 0;
    virtual void RestoreDefaults() = 0;                                  // the stage's default layer and overlays
};

enum class WalkDirection { Next, Prev };

struct WalkResult
{
    bool        ok = false;
    std::string reason;      // set when refused
    int         index = -1;  // the step now shown
};

struct RunStatus
{
    RunState    state = RunState::Idle;
    std::string scenarioId;
    std::string watch;
    int         step = -1;          // -1: no step shown yet
    int         stepCount = 0;
    std::string stepText;
    int         failedLine = 0;     // 1-based setup entry, 0 when the world load failed
    std::string failedCommand;
    std::string failedError;
};

class ScenarioRunner
{
public:
    // `catalogue` may be null (then values are typed by inference and positional values are refused).
    ScenarioRunner(IWorldSource& world, IScenarioCommandSink& sink, IClockControl& clock, IViewControl& view,
                   const IWalkTargets& targets, const ICommandCatalogue* catalogue);

    // Replaces `<chosen>` in a setup line (the storm cell). Unset: a line holding it fails the scenario.
    void SetChosenCellResolver(std::function<bool(std::string& value, std::string& error)> resolver) { mChosen = std::move(resolver); }

    // Stops any running scenario, pauses the clock, requests the world if needed and advances as far as it can. False when
    // the scenario ended in SetupFailed already.
    bool Start(const Scenario& scenario);
    void Stop();
    // Once per Sim frame. `clockRunning`: the world clock is not paused.
    void Tick(bool clockRunning);

    WalkResult Walk(WalkDirection direction);

    RunStatus GetStatus() const;
    RunState  State() const { return mState; }

private:
    void Advance(bool clockRunning);
    void RunSetup();
    void Fail(int line, const std::string& command, const std::string& error);
    void ShowStep(size_t index);

    IWorldSource&         mWorld;
    IScenarioCommandSink& mSink;
    IClockControl&        mClock;
    IViewControl&         mView;
    const IWalkTargets&   mTargets;
    const ICommandCatalogue* mCatalogue;
    std::function<bool(std::string&, std::string&)> mChosen;

    RunState    mState = RunState::Idle;
    Scenario    mScenario;
    int         mStep = -1;
    bool        mViewTouched = false;
    int         mFailedLine = 0;
    std::string mFailedCommand;
    std::string mFailedError;
};

} // namespace Scenarios
} // namespace CoW
