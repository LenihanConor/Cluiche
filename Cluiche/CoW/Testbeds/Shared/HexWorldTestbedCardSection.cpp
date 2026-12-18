#include "Testbeds/WeatherTestbed/WeatherTestbedCardSection.h"

#ifdef DIA_DEBUG

#include <DiaObservation/Log/DiaLog.h>

#include <string>
#include <utility>

namespace CoW {

namespace {
const Dia::Core::StringCRC kCmdSetMode("set_mode");
const Dia::Core::StringCRC kCmdStepOneWeek("step_one_week");
const Dia::Core::StringCRC kCmdSetBoundary("set_boundary");
constexpr const char* kLog = "WeatherTestbed";

const char* HealthName(Dia::Observation::Health::HealthStatus s)
{
    switch (s)
    {
    case Dia::Observation::Health::HealthStatus::kOK:       return "ok";
    case Dia::Observation::Health::HealthStatus::kDegraded: return "degraded";
    case Dia::Observation::Health::HealthStatus::kFailing:  return "failing";
    default:                                                return "unknown";
    }
}
}

WeatherTestbedCardSection::WeatherTestbedCardSection(StatsSource stats, Poster post)
    : mStats(std::move(stats)), mPost(std::move(post))
{}

void WeatherTestbedCardSection::GetJSONState(Json::Value& out)
{
    out = Json::Value(Json::objectValue);
    if (!mStats)
    {
        out["available"] = false;
        return;
    }
    const WeatherTestbedCardStats s = mStats();
    out["available"] = true;
    out["bundle_id"] = s.bundleId;
    out["size"] = s.size;
    out["terrain_hash"] = s.terrainHash;
    out["revision"] = static_cast<Json::UInt>(s.revision);
    out["step_mode"] = WeatherTestbedStepModeName(s.stepMode);
    out["baseline_note"] = s.baselineNote;
    out["health"] = HealthName(s.healthStatus);
    out["health_cause"] = s.healthCause;
    out["description"] = WeatherTestbedCardModel::kDescription;
    Json::Value controls(Json::arrayValue);
    for (const WeatherTestbedControlHandoff& c : WeatherTestbedCardModel::Controls())
    {
        Json::Value entry(Json::objectValue);
        entry["id"] = c.id;
        entry["label"] = c.label;
        controls.append(entry);
    }
    out["controls"] = controls;
}

bool WeatherTestbedCardSection::PostAll(const std::vector<WeatherTestbedCardCommand>& commands)
{
    if (!mPost)
    {
        DIA_LOG_WARNING(kLog, "WeatherTestbedCardSection: no command sink, control ignored");
        return false;
    }
    for (const WeatherTestbedCardCommand& command : commands)
    {
        std::string error;
        if (!mPost(command, &error))
        {
            DIA_LOG_WARNING(kLog, "WeatherTestbedCardSection: command '%s' failed: %s", command.name.c_str(), error.c_str());
            return false;
        }
    }
    return true;
}

void WeatherTestbedCardSection::OnCommand(Dia::Core::StringCRC cmd, const Json::Value& args)
{
    if (cmd == kCmdSetMode)
    {
        const std::string mode = (args.isObject() && args["mode"].isString()) ? args["mode"].asString() : std::string();
        if (mode != "sync" && mode != "deferred")
        {
            DIA_LOG_WARNING(kLog, "WeatherTestbedCardSection: set_mode needs {mode: sync|deferred}");
            return;
        }
        PostAll(WeatherTestbedCardModel::ModeSwitchCommands(mode == "deferred" ? WeatherTestbedStepMode::kDeferred
                                                                                 : WeatherTestbedStepMode::kSync));
        return;
    }
    if (cmd == kCmdStepOneWeek)
    {
        if (!mStats)
        {
            DIA_LOG_WARNING(kLog, "WeatherTestbedCardSection: step_one_week with no stats source, ignored");
            return;
        }
        const WeatherTestbedCardStats s = mStats();
        if (s.bundleId.empty())
        {
            DIA_LOG_WARNING(kLog, "WeatherTestbedCardSection: step_one_week refused, no bundle is Ready");
            return;
        }
        PostAll(WeatherTestbedCardModel::StepOneWeekCommands(s.stepMode));
        return;
    }
    if (cmd == kCmdSetBoundary)
    {
        if (!args.isObject() || !args["edge_inflow"].isBool())
        {
            DIA_LOG_WARNING(kLog, "WeatherTestbedCardSection: set_boundary needs {edge_inflow: bool}");
            return;
        }
        PostAll(WeatherTestbedCardModel::BoundarySwitchCommands(args["edge_inflow"].asBool()));
        return;
    }
    DIA_LOG_WARNING(kLog, "WeatherTestbedCardSection: unknown command ignored");
}

} // namespace CoW

#endif // DIA_DEBUG
