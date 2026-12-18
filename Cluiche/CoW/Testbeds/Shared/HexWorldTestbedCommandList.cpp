#include "WeatherTestbedCommandList.h"
#include <Testbeds/WeatherTestbed/WeatherTestbedModule.h>
#include <Shared/CoWCalendar.h>
#include <DiaAPI/CommandRegistry/CommandRegistry.h>
#include <DiaObservation/Log/DiaLog.h>

#include <algorithm>
#include <cstdio>

namespace CoW {

namespace
{
constexpr const char* kLog = "WeatherTestbed";

Json::Value Fail(const std::string& error, const char* field = nullptr)
{
    Json::Value r(Json::objectValue);
    r["success"] = false;
    r["error"] = error;
    if (field != nullptr) { r["field"] = field; }
    return r;
}

const char* StateName(WeatherTestbedBundleState s)
{
    switch (s)
    {
    case WeatherTestbedBundleState::kIdle: return "Idle";
    case WeatherTestbedBundleState::kRequested: return "Requested";
    case WeatherTestbedBundleState::kReady: return "Ready";
    case WeatherTestbedBundleState::kFailed: return "Failed";
    }
    return "Unknown";
}

std::string Joined(const std::vector<std::string>& ids)
{
    std::string out;
    for (size_t i = 0; i < ids.size(); ++i) { out += (i == 0 ? "" : ", ") + ids[i]; }
    return out;
}
}

//-----------------------------------------------------------------------------
bool WeatherTestbedCommandList::Add(const Debug::SimCommandEntry& entry)
{
    if (kOwnEntryCount + mExtra.size() >= Debug::SimCommandSet::kMaxEntries)
    {
        DIA_LOG_ERROR(kLog, "WeatherTestbedCommandList: entry '%s' refused, the list is at its limit of %u",
                      entry.name != nullptr ? entry.name : "(null)", static_cast<unsigned>(Debug::SimCommandSet::kMaxEntries));
        return false;
    }
    mExtra.push_back(entry);
    return true;
}

//-----------------------------------------------------------------------------
bool WeatherTestbedCommandList::Register(Debug::ISimCommandHost& host)
{
    using Dia::API::ValueParam;
    static const ValueParam kWorldParams[] = {
        { "action", "string", true, "Only 'load' is supported" },
        { "bundle", "string", true, "World bundle id to load (see cow.world.bundle.list)" } };

    std::vector<Debug::SimCommandEntry> entries;
    entries.reserve(kOwnEntryCount + mExtra.size());

    Debug::SimCommandEntry world;
    world.name = kWorldCommandName;
    world.kind = Debug::EntryKind::kCommand;
    world.help.meta.description = "Load a world bundle into the WeatherTestbed: {action:'load', bundle:'<id>'}";
    world.help.meta.category = kCategory;
    world.help.meta.owner = kOwner;
    world.help.meta.params = kWorldParams;
    world.help.meta.paramCount = 2;
    world.help.meta.effect = Dia::API::CommandEffect::kControl;
    world.handler = [this](const Json::Value& args) { return HandleWorld(args); };
    entries.push_back(world);

    Debug::SimCommandEntry status;
    status.name = kStatusQueryName;
    status.kind = Debug::EntryKind::kQuery;
    status.help.meta.description = "WeatherTestbed status: bundle id, terrain hash, size, revision, bundle state, step mode, day, week, season and last step ms";
    status.help.meta.category = kCategory;
    status.help.meta.owner = kOwner;
    status.help.meta.noArgs = true;
    status.handler = [this](const Json::Value& args) { return HandleStatus(args); };
    entries.push_back(status);

    for (const Debug::SimCommandEntry& e : mExtra) { entries.push_back(e); }
    return mSet.RegisterAll(host, entries.data(), static_cast<uint32_t>(entries.size()), kOwner);
}

//-----------------------------------------------------------------------------
Json::Value WeatherTestbedCommandList::HandleWorld(const Json::Value& args)
{
    if (!args.isObject()) { return Fail("args: must be an object {action, bundle}", "args"); }
    const Json::Value& action = args["action"];
    if (!action.isString()) { return Fail("action: required, must be 'load'", "action"); }
    if (action.asString() != "load")
    {
        return Fail("action: unknown action '" + action.asString() + "', only 'load' is supported", "action");
    }
    const Json::Value& bundle = args["bundle"];
    if (!bundle.isString() || bundle.asString().empty()) { return Fail("bundle: required, a bundle id", "bundle"); }
    const std::string id = bundle.asString();

    const std::vector<std::string> valid = mModule.ListBundleIds();
    if (!valid.empty() && std::find(valid.begin(), valid.end(), id) == valid.end())
    {
        DIA_LOG_WARNING(kLog, "WeatherTestbedCommandList: load of unknown bundle '%s' refused", id.c_str());
        return Fail("bundle: unknown bundle '" + id + "'; valid ids: " + Joined(valid), "bundle");
    }
    if (!mModule.LoadBundle(id.c_str()))
    {
        std::string why = mModule.GetLastBundleError();
        if (!valid.empty()) { why += "; valid ids: " + Joined(valid); }
        return Fail("bundle: load of '" + id + "' refused: " + why, "bundle");
    }
    Json::Value r(Json::objectValue);
    r["success"] = true;
    r["bundle"] = id;
    r["state"] = StateName(mModule.GetBundleState());
    return r;
}

//-----------------------------------------------------------------------------
Json::Value WeatherTestbedCommandList::HandleStatus(const Json::Value&)
{
    const WeatherTestbedBundleStatus& b = mModule.GetBundleStatus();
    Json::Value r(Json::objectValue);
    r["success"] = true;
    r["bundleId"] = b.bundleId;
    char hash[24];
    std::snprintf(hash, sizeof(hash), "%016llx", static_cast<unsigned long long>(b.terrainHash));
    r["terrainHash"] = hash;
    r["size"] = b.size;
    r["revision"] = static_cast<Json::UInt>(b.revision);
    r["bundleState"] = StateName(mModule.GetBundleState());
    if (!mModule.GetRequestedBundleId().empty()) { r["requestedBundle"] = mModule.GetRequestedBundleId(); }
    if (mModule.GetBundleState() == WeatherTestbedBundleState::kFailed) { r["bundleError"] = mModule.GetLastBundleError(); }
    r["stepMode"] = mModule.GetStepMode() == WeatherTestbedStepMode::kDeferred ? "Deferred" : "Sync";
    const double readyMs = mModule.GetWorldReadyMs();
    if (readyMs >= 0.0) { r["worldReadyMs"] = readyMs; }
    // Plan row 24 (AC 26): step budget and performance label
    r["stepBudgetMs"] = 4.2;
    if (mClock)
    {
        const ClockReading c = mClock();
        if (c.valid)
        {
            r["day"] = static_cast<Json::UInt64>(c.day);
            r["week"] = static_cast<Json::UInt64>(WeekOf(c.day));
            r["season"] = static_cast<Json::UInt64>(SeasonOf(c.day) % kSeasonsPerYear);
            if (c.hasStepMs)
            {
                r["lastStepMs"] = c.stepMs;
                r["withinBudget"] = c.withinBudget;
            }
        }
    }
    if (mView) { r["view"] = mView(); }
    if (mScenarios)
    {
        const Json::Value scenarios = mScenarios();
        if (!scenarios.isNull()) { r["scenarios"] = scenarios; }
    }
#ifdef DIA_DEBUG
    r["perfLabel"] = "NotMeasured (Debug)";
#else
    r["perfLabel"] = "Measured";
#endif
    return r;
}

} // namespace CoW
