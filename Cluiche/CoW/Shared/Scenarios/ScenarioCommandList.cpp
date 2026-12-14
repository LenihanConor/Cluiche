#include "ScenarioCommandList.h"

#include <DiaAPI/CommandRegistry/CommandRegistry.h>

namespace CoW {
namespace Scenarios {

namespace {

Json::Value Fail(const std::string& error, const char* field = nullptr)
{
    Json::Value r(Json::objectValue);
    r["success"] = false;
    r["error"] = error;
    if (field != nullptr) { r["field"] = field; }
    return r;
}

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

//-----------------------------------------------------------------------------
Json::Value StatusToJson(const RunStatus& s)
{
    Json::Value j(Json::objectValue);
    j["state"] = StateName(s.state);
    j["scenario"] = s.scenarioId;
    j["watch"] = s.watch;
    j["step"] = s.step;
    j["stepCount"] = s.stepCount;
    j["stepText"] = s.stepText;
    if (s.state == RunState::SetupFailed)
    {
        j["failedLine"] = s.failedLine;
        j["failedCommand"] = s.failedCommand;
        j["failedError"] = s.failedError;
    }
    return j;
}

//-----------------------------------------------------------------------------
bool ScenarioCommandList::Register(Debug::ISimCommandHost& host)
{
    using Dia::API::ValueParam;
    static const ValueParam kListParams[] = {
        { "reload", "bool", false, "Reload the scenario folder first" } };
    static const ValueParam kRunParams[] = {
        { "id", "string", false, "Scenario id to run (see cow.scenario.list)" },
        { "action", "enum", false, "stop: stop the running scenario and restore the stage's default view", nullptr, false, 0.0f, 0.0f, "stop" } };
    static const ValueParam kWalkParams[] = {
        { "action", "enum", true, "next | prev: step the running scenario's walkthrough (clamped at both ends)", nullptr, false, 0.0f, 0.0f, "next|prev" } };

    Debug::SimCommandEntry entries[kEntryCount];

    entries[0].name = kListName;
    entries[0].kind = Debug::EntryKind::kQuery;
    entries[0].help.meta.description = "List the loaded scenarios (id, world, check count) and any rejected scenario files";
    entries[0].help.meta.category = kCategory;
    entries[0].help.meta.owner = mOwner;
    entries[0].help.meta.params = kListParams;
    entries[0].help.meta.paramCount = 1;
    entries[0].handler = [this](const Json::Value& a) { return HandleList(a); };

    entries[1].name = kRunName;
    entries[1].kind = Debug::EntryKind::kCommand;
    entries[1].help.meta.description = "Run a guided scenario: pause, load its world, run its setup, show its watch text. {id} or {action:'stop'}";
    entries[1].help.meta.category = kCategory;
    entries[1].help.meta.owner = mOwner;
    entries[1].help.meta.params = kRunParams;
    entries[1].help.meta.paramCount = 2;
    entries[1].help.meta.effect = Dia::API::CommandEffect::kControl;
    entries[1].handler = [this](const Json::Value& a) { return HandleRun(a); };

    entries[2].name = kWalkName;
    entries[2].kind = Debug::EntryKind::kCommand;
    entries[2].help.meta.description = "Step the running scenario's walkthrough: {action:'next'|'prev'}; each step switches the world view layer and overlays";
    entries[2].help.meta.category = kCategory;
    entries[2].help.meta.owner = mOwner;
    entries[2].help.meta.params = kWalkParams;
    entries[2].help.meta.paramCount = 1;
    entries[2].help.meta.effect = Dia::API::CommandEffect::kControl;
    entries[2].handler = [this](const Json::Value& a) { return HandleWalk(a); };

    return mSet.RegisterAll(host, entries, kEntryCount, mOwner);
}

//-----------------------------------------------------------------------------
Json::Value ScenarioCommandList::HandleList(const Json::Value& args)
{
    if (!args.isNull() && !args.isObject()) { return Fail("args: must be an object {reload?}", "args"); }
    if (args.isMember("reload"))
    {
        if (!args["reload"].isBool()) { return Fail("reload: must be true or false", "reload"); }
        if (args["reload"].asBool()) { mLibrary.Load(); }
    }
    const LoadResult& result = mLibrary.Result();
    Json::Value r(Json::objectValue);
    r["success"] = true;
    r["degraded"] = mLibrary.IsDegraded();
    r["scenarios"] = Json::Value(Json::arrayValue);
    for (const Scenario& s : result.valid)
    {
        Json::Value e(Json::objectValue);
        e["id"] = s.id;
        e["world"] = s.world;
        e["mode"] = s.mode;
        e["checks"] = static_cast<Json::UInt>(s.checks.size());
        e["steps"] = static_cast<Json::UInt>(s.walkthrough.size());
        r["scenarios"].append(e);
    }
    r["findings"] = Json::Value(Json::arrayValue);
    for (const FileFinding& f : result.findings)
    {
        Json::Value e(Json::objectValue);
        e["file"] = f.file;
        e["severity"] = (f.finding.severity == Severity::Error) ? "error" : "warning";
        e["rule"] = f.finding.rule;
        e["path"] = f.finding.jsonPath;
        e["message"] = f.finding.message;
        r["findings"].append(e);
    }
    return r;
}

//-----------------------------------------------------------------------------
Json::Value ScenarioCommandList::HandleRun(const Json::Value& args)
{
    if (!args.isObject()) { return Fail("args: must be an object {id} or {action:'stop'}", "args"); }
    const bool hasId = args.isMember("id");
    const bool hasAction = args.isMember("action");
    if (hasId && hasAction) { return Fail("id: give either id or action, not both", "id"); }
    if (!hasId && !hasAction) { return Fail("id: required (or action:'stop')", "id"); }

    if (hasAction)
    {
        if (!args["action"].isString() || args["action"].asString() != "stop")
        {
            return Fail("action: only 'stop' is supported", "action");
        }
        mRunner.Stop();
        Json::Value r = StatusToJson(mRunner.GetStatus());
        r["success"] = true;
        return r;
    }

    if (!args["id"].isString() || args["id"].asString().empty()) { return Fail("id: must be a scenario id", "id"); }
    const std::string id = args["id"].asString();
    const Scenario* scenario = mLibrary.Find(id);
    if (scenario == nullptr)
    {
        std::string valid;
        for (const Scenario& s : mLibrary.Result().valid) { valid += (valid.empty() ? "" : ", ") + s.id; }
        return Fail("id: unknown scenario '" + id + "'; valid ids: " + valid, "id");
    }
    const bool started = mRunner.Start(*scenario);
    const RunStatus status = mRunner.GetStatus();
    Json::Value r = StatusToJson(status);
    r["success"] = started;
    if (!started)
    {
        r["error"] = (status.failedLine > 0 ? "setup line " + std::to_string(status.failedLine) + " (" + status.failedCommand + "): " : std::string("world: "))
                     + status.failedError;
    }
    return r;
}

//-----------------------------------------------------------------------------
Json::Value ScenarioCommandList::HandleWalk(const Json::Value& args)
{
    if (!args.isObject() || !args["action"].isString()) { return Fail("action: required, 'next' or 'prev'", "action"); }
    const std::string action = args["action"].asString();
    if (action != "next" && action != "prev") { return Fail("action: unknown action '" + action + "', use 'next' or 'prev'", "action"); }

    const WalkResult walk = mRunner.Walk(action == "next" ? WalkDirection::Next : WalkDirection::Prev);
    if (!walk.ok) { return Fail(walk.reason); }
    Json::Value r = StatusToJson(mRunner.GetStatus());
    r["success"] = true;
    return r;
}

} // namespace Scenarios
} // namespace CoW
