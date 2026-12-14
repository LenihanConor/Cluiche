#pragma once
// The three sim-hosted scenario names, registered through SimCommandSet as ONE all-or-nothing list. Shared by every stage
// that hosts scenarios (each stage owns its own instance). Handlers run on SimPU; invalid arguments return an error naming
// the field and change nothing.
//   cow.scenario.list {reload?}            (query)   ids with world, mode, check count; rejected files and findings
//   cow.scenario.run  {id} | {action:stop} (command)
//   cow.scenario.walk {action:next|prev}   (command)
// Spec: docs/specs/applications/cow/systems/weathertestbed/scenarios-and-walkthrough.md (Commands, AC 17, 18).
#include "ScenarioLoader.h"
#include "ScenarioRunner.h"

#include <Shared/Debug/SimCommandSet.h>

#include <DiaCore/Json/external/json/json.h>

namespace CoW {
namespace Scenarios {

class ScenarioCommandList
{
public:
    static constexpr const char* kListName = "cow.scenario.list";
    static constexpr const char* kRunName = "cow.scenario.run";
    static constexpr const char* kWalkName = "cow.scenario.walk";
    static constexpr const char* kCategory = "scenario";
    static const uint32_t kEntryCount = 3;

    ScenarioCommandList(ScenarioLibrary& library, ScenarioRunner& runner, const char* owner)
        : mLibrary(library), mRunner(runner), mOwner(owner) {}
    ScenarioCommandList(const ScenarioCommandList&) = delete;
    ScenarioCommandList& operator=(const ScenarioCommandList&) = delete;

    // False: nothing is left registered (SimCommandSet logs the failing entry).
    bool Register(Debug::ISimCommandHost& host);
    void Unregister() { mSet.UnregisterAll(); }
    bool IsRegistered() const { return mSet.Count() > 0; }

    Json::Value HandleList(const Json::Value& args);
    Json::Value HandleRun(const Json::Value& args);
    Json::Value HandleWalk(const Json::Value& args);

private:
    ScenarioLibrary&     mLibrary;
    ScenarioRunner&      mRunner;
    const char*          mOwner;
    Debug::SimCommandSet mSet;
};

// The runner's status as the reply/E2E JSON (state, scenario id, watch text, step, failure).
Json::Value StatusToJson(const RunStatus& status);

} // namespace Scenarios
} // namespace CoW
