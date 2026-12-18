#pragma once
// LiveCommandSink: runs a scenario setup command through the sim-hosted dispatch (SimQueryHost::Execute), the same handlers
// the console reaches. SimPU only. A reply with `success:false` is a refusal carrying its `error`; an unknown name, a handler
// that threw and a missing executor are refusals too. A reply with no `success` member (a query) is accepted.
// Spec: docs/specs/applications/cow/systems/weathertestbed/scenarios-and-walkthrough.md (Runner, sinks, AC 13).
#include "ScenarioRunner.h"

#include <DiaDebugServer/SimHostedTypes.h>

#include <functional>
#include <string>

namespace CoW {
namespace Scenarios {

class LiveCommandSink : public IScenarioCommandSink
{
public:
    // The production executor forwards to SimQueryHost::Execute.
    using Executor = std::function<Dia::DebugServer::SimReplyStatus(const std::string& name, const Json::Value& args, Json::Value& result)>;

    explicit LiveCommandSink(Executor executor) : mExecutor(std::move(executor)) {}

    bool Execute(const std::string& command, const Json::Value& args, std::string& error) override;

private:
    Executor mExecutor;
};

} // namespace Scenarios
} // namespace CoW
