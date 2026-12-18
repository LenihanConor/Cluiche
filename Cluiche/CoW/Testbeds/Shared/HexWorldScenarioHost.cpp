#include "WeatherScenarioHost.h"

#include "WeatherTestbedWeatherChecks.h"

#include <DiaObservation/Health/HealthRegistry.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Trace/DiaTrace.h>

namespace CoW {

namespace
{
constexpr const char* kLog = "SCN";
}

//-----------------------------------------------------------------------------
WeatherScenarioHost::WeatherScenarioHost(const Deps& deps)
    : mDeps(deps)
    , mCatalogue(deps.exportHost != nullptr ? new Scenarios::SimHostCatalogue(*deps.exportHost) : nullptr)
    , mSink(deps.execute)
    , mRunner(*deps.world, mSink, *deps.clock, *deps.view, mVocabulary, mCatalogue.get())
{
    if (mDeps.chosenCell) { mRunner.SetChosenCellResolver(mDeps.chosenCell); }
    WeatherTestbed::WeatherTestbedWeatherChecks::RegisterAll(mRegistry);
}

//-----------------------------------------------------------------------------
WeatherScenarioHost::~WeatherScenarioHost() { Stop(); }

//-----------------------------------------------------------------------------
bool WeatherScenarioHost::Start(Debug::ISimCommandHost& commandHost)
{
    if (mStarted) { return true; }
    DIA_TRACE_ZONE("WeatherScenarioHost::Start", Dia::Observation::Trace::Category::kNone);

    mVocabularyError.clear();
    mVocabularyOk = mVocabulary.LoadFromFile(mDeps.vocabularyPath.c_str(), mVocabularyError);
    if (!mVocabularyOk)
    {
        DIA_LOG_WARNING(kLog, "scenario vocabulary '%s' not loaded: %s", mDeps.vocabularyPath.c_str(), mVocabularyError.c_str());
    }

    const Scenarios::IFolderSource* folder = mDeps.folder;
    if (folder == nullptr)
    {
        mOwnedFolder.reset(new Scenarios::DirectoryFolderSource(mDeps.folderPath));
        folder = mOwnedFolder.get();
    }
    Scenarios::ScenarioLibrary::Sources sources;
    sources.folder = folder;
    sources.registry = &mRegistry;
    sources.context.catalogue = mCatalogue.get();
    sources.context.vocabulary = mVocabularyOk ? &mVocabulary : nullptr;
    sources.context.worlds = &mWorlds;
    mLibrary.reset(new Scenarios::ScenarioLibrary(sources));

    mCommands.reset(new Scenarios::ScenarioCommandList(*mLibrary, mRunner, kOwner));
    if (!mCommands->Register(commandHost))
    {
        DIA_LOG_ERROR(kLog, "registration of the cow.scenario.* names was rejected, none registered");
        mCommands.reset();
        mLibrary.reset();
        return false;
    }

    Dia::Observation::Health::HealthRegistry::Instance().Register(this);
    mHealthRegistered = true;
    mLoaded = false;
    mWaitFrames = 0;
    mStarted = true;
    DIA_LOG_INFO(kLog, "scenario host started (folder '%s')", mDeps.folderPath.c_str());
    return true;
}

//-----------------------------------------------------------------------------
void WeatherScenarioHost::Stop()
{
    if (mHealthRegistered)
    {
        Dia::Observation::Health::HealthRegistry::Instance().Unregister(this);
        mHealthRegistered = false;
    }
    if (mStarted) { mRunner.Stop(); }
    if (mCommands) { mCommands->Unregister(); }
    mCommands.reset();
    mStarted = false;
}

//-----------------------------------------------------------------------------
void WeatherScenarioHost::TryLoad()
{
    if (mDeps.exportHost != nullptr
        && !mDeps.exportHost->Has(Dia::Core::StringCRC(mDeps.readyCommand.c_str()))
        && ++mWaitFrames <= kLoadWaitFrames)
    {
        return;
    }
    mWorlds.ids.clear();
    if (mDeps.worldIds)
    {
        for (const std::string& id : mDeps.worldIds()) { mWorlds.ids.insert(id); }
    }
    mLibrary->Load();
    mLoaded = true;
    RunLaunchScenario();
}

//-----------------------------------------------------------------------------
void WeatherScenarioHost::SetLaunchScenario(const std::string& id)
{
    mLaunchScenario = id;
    mLaunchPending = !id.empty();
    mLaunchFailed = false;
    if (mLaunchPending && mLoaded) { RunLaunchScenario(); }
}

//-----------------------------------------------------------------------------
void WeatherScenarioHost::RunLaunchScenario()
{
    if (!mLaunchPending || !mLoaded || !mLibrary) { return; }
    // The stage's own initial world load may still be in flight; a scenario that asks for a world while one loads is refused.
    // Wait for it to settle (a failed load runs the scenario anyway: it requests its own world).
    std::string whyFailed;
    if (!mDeps.world->IsReady() && !mDeps.world->HasFailed(whyFailed)) { return; }
    mLaunchPending = false;
    const Scenarios::Scenario* scenario = mLibrary->Find(mLaunchScenario);
    if (scenario == nullptr)
    {
        mLaunchFailed = true;
        DIA_LOG_ERROR(kLog, "launch scenario '%s' is not in the library (missing or rejected), nothing started", mLaunchScenario.c_str());
        return;
    }
    DIA_LOG_INFO(kLog, "launch scenario '%s' starting", mLaunchScenario.c_str());
    mRunner.Start(*scenario);
}

//-----------------------------------------------------------------------------
void WeatherScenarioHost::Update(bool clockRunning)
{
    if (!mStarted) { return; }
    if (!mLoaded) { TryLoad(); }
    else if (mLaunchPending) { RunLaunchScenario(); }
    mRunner.Tick(clockRunning);
}

//-----------------------------------------------------------------------------
Json::Value WeatherScenarioHost::Status() const
{
    Json::Value r(Json::objectValue);
    r["started"] = mStarted;
    r["loaded"] = mLoaded;
    r["vocabulary"] = mVocabularyOk;
    if (!mLaunchScenario.empty()) { r["launch_scenario"] = mLaunchScenario; }
    if (mLibrary)
    {
        r["scenarios"] = static_cast<Json::UInt>(mLibrary->Result().valid.size());
        r["rejected"] = static_cast<Json::UInt>(mLibrary->Result().rejected.size());
    }
    r["run"] = Scenarios::StatusToJson(mRunner.GetStatus());
    return r;
}

//-----------------------------------------------------------------------------
Dia::Core::StringCRC WeatherScenarioHost::GetReporterName() const { return Dia::Core::StringCRC("weather_testbed.scenarios"); }

//-----------------------------------------------------------------------------
Dia::Observation::Health::Health WeatherScenarioHost::Report() const
{
    using Dia::Observation::Health::HealthStatus;
    Dia::Observation::Health::Health h{ HealthStatus::kOK, 0, 0, Dia::Core::StringCRC("") };
    if (!mVocabularyOk && mStarted)
    {
        h.status = HealthStatus::kDegraded;
        h.errors += 1;
        h.reason = Dia::Core::StringCRC("scenario_vocabulary_not_loaded");
    }
    if (mLaunchFailed)
    {
        h.status = HealthStatus::kDegraded;
        h.errors += 1;
        h.reason = Dia::Core::StringCRC("launch_scenario_not_found");
    }
    if (mLibrary && mLoaded)
    {
        for (const Scenarios::FileFinding& f : mLibrary->Result().findings)
        {
            if (f.finding.severity == Scenarios::Severity::Error) { h.errors += 1; }
            else { h.warnings += 1; }
        }
        if (mLibrary->IsDegraded())
        {
            h.status = HealthStatus::kDegraded;
            h.reason = Dia::Core::StringCRC("scenario_files_rejected");
        }
    }
    return h;
}

} // namespace CoW
