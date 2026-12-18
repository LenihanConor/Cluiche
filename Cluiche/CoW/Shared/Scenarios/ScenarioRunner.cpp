#include "ScenarioRunner.h"

#include <DiaObservation/Log/DiaLog.h>

#include <cstring>
#include <set>

namespace CoW {
namespace Scenarios {

namespace {

constexpr const char* kLog = "SCN";

const char* StateName(RunState s)
{
    switch (s)
    {
    case RunState::Idle: return "Idle";
    case RunState::LoadingWorld: return "LoadingWorld";
    case RunState::SettingUp: return "SettingUp";
    case RunState::Ready: return "Ready";
    case RunState::Running: return "Running";
    case RunState::SetupFailed: return "SetupFailed";
    }
    return "Unknown";
}

} // namespace

ScenarioRunner::ScenarioRunner(IWorldSource& world, IScenarioCommandSink& sink, IClockControl& clock, IViewControl& view,
                               const IWalkTargets& targets, const ICommandCatalogue* catalogue)
    : mWorld(world), mSink(sink), mClock(clock), mView(view), mTargets(targets), mCatalogue(catalogue)
{
}

//-----------------------------------------------------------------------------
bool ScenarioRunner::Start(const Scenario& scenario)
{
    Stop();
    mScenario = scenario;
    mStep = -1;
    mFailedLine = 0;
    mFailedCommand.clear();
    mFailedError.clear();
    mClock.Pause();
    DIA_LOG_INFO(kLog, "scenario '%s' started (world '%s')", mScenario.id.c_str(), mScenario.world.c_str());

    if (mWorld.IsReady() && mWorld.CurrentWorld() == mScenario.world)
    {
        mState = RunState::SettingUp;
    }
    else
    {
        std::string error;
        if (!mWorld.Request(mScenario.world, error))
        {
            Fail(0, "load world " + mScenario.world, error);
            return false;
        }
        mState = RunState::LoadingWorld;
    }
    Advance(false);
    return mState != RunState::SetupFailed;
}

//-----------------------------------------------------------------------------
void ScenarioRunner::Stop()
{
    if (mState == RunState::Idle) { return; }
    DIA_LOG_INFO(kLog, "scenario '%s' stopped in %s", mScenario.id.c_str(), StateName(mState));
    if (mViewTouched) { mView.RestoreDefaults(); }
    mViewTouched = false;
    mState = RunState::Idle;
    mStep = -1;
    mScenario = Scenario();
}

//-----------------------------------------------------------------------------
void ScenarioRunner::Tick(bool clockRunning) { Advance(clockRunning); }

void ScenarioRunner::Advance(bool clockRunning)
{
    if (mState == RunState::LoadingWorld)
    {
        std::string why;
        if (mWorld.HasFailed(why)) { Fail(0, "load world " + mScenario.world, why); return; }
        if (mWorld.IsReady() && mWorld.CurrentWorld() == mScenario.world) { mState = RunState::SettingUp; }
    }
    if (mState == RunState::SettingUp) { RunSetup(); }
    if (mState == RunState::Ready && clockRunning)
    {
        mState = RunState::Running;
        DIA_LOG_INFO(kLog, "scenario '%s' running", mScenario.id.c_str());
    }
}

//-----------------------------------------------------------------------------
void ScenarioRunner::RunSetup()
{
    for (size_t i = 0; i < mScenario.setup.size(); ++i)
    {
        const int entry = static_cast<int>(i) + 1;
        std::string text = mScenario.setup[i];

        const size_t at = text.find(kChosenPlaceholder);
        if (at != std::string::npos)
        {
            std::string value, error;
            if (!mChosen || !mChosen(value, error))
            {
                Fail(entry, mScenario.setup[i], mChosen ? ("no storm cell: " + error) : std::string("no resolver for <chosen>"));
                return;
            }
            text.replace(at, std::strlen(kChosenPlaceholder), value);
        }

        CommandLine line;
        ParseError parseError;
        if (!ParseCommandLine(text.c_str(), line, parseError))
        {
            Fail(entry, text, parseError.message + " (offset " + std::to_string(parseError.offset) + ")");
            return;
        }
        const CommandSpec* spec = (mCatalogue != nullptr) ? mCatalogue->Find(line.name) : nullptr;
        if (spec != nullptr)
        {
            const std::vector<ArgProblem> problems = BindPositional(line, *spec);
            if (!problems.empty()) { Fail(entry, text, problems[0].message); return; }
        }
        Json::Value args;
        std::string error;
        if (!ToJsonArgs(line, spec, args, error)) { Fail(entry, text, error); return; }
        if (!mSink.Execute(line.name, args, error)) { Fail(entry, text, error); return; }
    }
    mState = RunState::Ready;
    DIA_LOG_INFO(kLog, "scenario '%s' ready (%u setup lines ran)", mScenario.id.c_str(), static_cast<unsigned>(mScenario.setup.size()));
}

void ScenarioRunner::Fail(int line, const std::string& command, const std::string& error)
{
    mState = RunState::SetupFailed;
    mFailedLine = line;
    mFailedCommand = command;
    mFailedError = error;
    DIA_LOG_ERROR(kLog, "scenario '%s' setup failed at entry %d (%s): %s", mScenario.id.c_str(), line, command.c_str(), error.c_str());
}

//-----------------------------------------------------------------------------
WalkResult ScenarioRunner::Walk(WalkDirection direction)
{
    WalkResult r;
    if (mState != RunState::Ready && mState != RunState::Running)
    {
        r.reason = "no scenario is running";
        return r;
    }
    if (mScenario.walkthrough.empty())
    {
        r.reason = "scenario '" + mScenario.id + "' has no walkthrough";
        return r;
    }
    const int last = static_cast<int>(mScenario.walkthrough.size()) - 1;
    int target = mStep;
    if (direction == WalkDirection::Next) { target = (mStep < 0) ? 0 : (mStep < last ? mStep + 1 : last); }
    else { target = (mStep <= 0) ? 0 : mStep - 1; }
    if (target != mStep || !mViewTouched) { ShowStep(static_cast<size_t>(target)); }
    mStep = target;
    DIA_LOG_INFO(kLog, "scenario '%s' walkthrough step %d of %d", mScenario.id.c_str(), mStep + 1, last + 1);
    r.ok = true;
    r.index = mStep;
    return r;
}

void ScenarioRunner::ShowStep(size_t index)
{
    const WalkStep& step = mScenario.walkthrough[index];
    std::set<std::string> wanted;
    for (const std::string& id : step.overlays)
    {
        ViewTarget target;
        if (!mTargets.Resolve(id, target)) { continue; }
        if (target.kind == ViewTargetKind::Layer) { mView.ShowLayer(target.viewId); }
        else { wanted.insert(target.viewId); }
    }
    for (const std::string& overlay : mTargets.OverlayViewIds())
    {
        mView.SetOverlay(overlay, wanted.count(overlay) != 0);
    }
    mViewTouched = true;
}

//-----------------------------------------------------------------------------
RunStatus ScenarioRunner::GetStatus() const
{
    RunStatus s;
    s.state = mState;
    if (mState == RunState::Idle) { return s; }
    s.scenarioId = mScenario.id;
    s.watch = mScenario.watch;
    s.step = mStep;
    s.stepCount = static_cast<int>(mScenario.walkthrough.size());
    if (mStep >= 0 && mStep < s.stepCount) { s.stepText = mScenario.walkthrough[static_cast<size_t>(mStep)].text; }
    s.failedLine = mFailedLine;
    s.failedCommand = mFailedCommand;
    s.failedError = mFailedError;
    return s;
}

} // namespace Scenarios
} // namespace CoW
