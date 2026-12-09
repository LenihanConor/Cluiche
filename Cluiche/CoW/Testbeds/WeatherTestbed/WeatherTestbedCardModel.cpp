#include "Testbeds/WeatherTestbed/WeatherTestbedCardModel.h"

#include <World/WorldStep/WorldStepModule.h>
#include <Shared/WorldSimNames.h>

#include <cstdio>

namespace CoW {

const char* WeatherTestbedStepModeName(WeatherTestbedStepMode mode)
{
    return mode == WeatherTestbedStepMode::kDeferred ? "deferred" : "sync";
}

namespace WeatherTestbedCardModel {

namespace {

WeatherTestbedCardCommand SimCommand(const char* name, Json::Value args)
{
    WeatherTestbedCardCommand c;
    c.target = WeatherTestbedCardCommand::Target::kSimCommand;
    c.name = name;
    c.args = std::move(args);
    return c;
}

WeatherTestbedCardCommand GameSpeedCommand(const char* name, Json::Value args)
{
    WeatherTestbedCardCommand c;
    c.target = WeatherTestbedCardCommand::Target::kDomainCommand;
    c.domain = kGameSpeedDomain;
    c.name = name;
    c.args = std::move(args);
    return c;
}

void Append(std::vector<WeatherTestbedCardCommand>& to, const std::vector<WeatherTestbedCardCommand>& from)
{
    for (const WeatherTestbedCardCommand& c : from)
    {
        bool known = false;
        for (const WeatherTestbedCardCommand& t : to)
        {
            if (t.target == c.target && t.domain == c.domain && t.name == c.name) { known = true; break; }
        }
        if (!known) { to.push_back(c); }
    }
}

} // namespace

WeatherTestbedCardStats Make(const WeatherTestbedBundleStatus& bundle, WeatherTestbedStepMode mode,
                             const WeatherTestbedHealthInput& health)
{
    WeatherTestbedCardStats s;
    s.bundleId = bundle.bundleId;
    s.size = bundle.size;
    s.revision = bundle.revision;
    if (bundle.terrainHash != 0)
    {
        char buf[24];
        std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(bundle.terrainHash));
        s.terrainHash = buf;
    }
    s.stepMode = mode;
    s.baselineNote = kBaselineNote;
    s.healthStatus = health.status;
    s.healthCause = health.cause;
    if (s.healthStatus == Dia::Observation::Health::HealthStatus::kFailing && s.healthCause.empty()) { s.healthCause = "unknown"; }
    return s;
}

std::vector<WeatherTestbedCardCommand> ModeSwitchCommands(WeatherTestbedStepMode target)
{
    Json::Value args(Json::objectValue);
    args["action"] = "set_mode";
    args["mode"] = WeatherTestbedStepModeName(target);
    return { SimCommand(WorldStepModule::kStepCommandName, args) };
}

std::vector<WeatherTestbedCardCommand> StepOneWeekCommands(WeatherTestbedStepMode current)
{
    std::vector<WeatherTestbedCardCommand> out;
    if (current == WeatherTestbedStepMode::kDeferred)
    {
        Json::Value days(Json::objectValue);
        days["days"] = 7;
        out.push_back(GameSpeedCommand("step", days));
        return out;
    }
    Json::Value kick(Json::objectValue);
    kick["action"] = "kick";
    out.push_back(SimCommand(WorldStepModule::kStepCommandName, kick));
    Json::Value pause(Json::objectValue);
    pause["key"] = "speed";
    pause["value"] = 0;
    out.push_back(GameSpeedCommand("setScale", pause));
    return out;
}

std::vector<WeatherTestbedCardCommand> BoundarySwitchCommands(bool edgeInflow)
{
    Json::Value args(Json::objectValue);
    args["action"] = "set";
    args["key"] = kBoundaryKey;
    args["value"] = edgeInflow ? 1 : 0;
    return { SimCommand(World::CommandName(World::kWeather, "params").c_str(), args) };
}

const std::vector<WeatherTestbedControlHandoff>& Controls()
{
    static const std::vector<WeatherTestbedControlHandoff> kControls = []
    {
        std::vector<WeatherTestbedControlHandoff> list(3);
        list[0].control = WeatherTestbedControl::kModeSwitch;
        list[0].id = "mode_switch";
        list[0].label = "Sync / Deferred";
        Append(list[0].commands, ModeSwitchCommands(WeatherTestbedStepMode::kSync));
        Append(list[0].commands, ModeSwitchCommands(WeatherTestbedStepMode::kDeferred));
        list[1].control = WeatherTestbedControl::kStepOneWeek;
        list[1].id = "step_one_week";
        list[1].label = "Step one week";
        Append(list[1].commands, StepOneWeekCommands(WeatherTestbedStepMode::kSync));
        Append(list[1].commands, StepOneWeekCommands(WeatherTestbedStepMode::kDeferred));
        list[2].control = WeatherTestbedControl::kBoundarySwitch;
        list[2].id = "boundary_switch";
        list[2].label = "Edge inflow";
        Append(list[2].commands, BoundarySwitchCommands(true));
        Append(list[2].commands, BoundarySwitchCommands(false));
        return list;
    }();
    return kControls;
}

} // namespace WeatherTestbedCardModel
} // namespace CoW
