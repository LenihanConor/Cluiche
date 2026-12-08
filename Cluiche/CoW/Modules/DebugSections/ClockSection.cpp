#include "Modules/DebugSections/ClockSection.h"

#ifdef DIA_DEBUG

#include "Modules/GameSpeed/GameSpeedControllerModule.h"
#include "Modules/WorldStep/WorldStepModule.h"
#include <DiaObservation/Log/DiaLog.h>

#include <cmath>
#include <cstdio>
#include <string>
#include <utility>

namespace CoW { namespace DebugSections {

namespace {

const Dia::Core::StringCRC kCmdPause("pause");
const Dia::Core::StringCRC kCmdSpeed("speed");
const Dia::Core::StringCRC kCmdStep("step");
const Dia::Core::StringCRC kCmdMode("mode");

const char* PauseSourceLabel(PauseSource source)
{
    switch (source)
    {
    case PauseSource::None:   return "none";
    case PauseSource::Player: return "player";
    case PauseSource::Modal:  return "modal";
    }
    return "unknown";
}

const char* ModeLabel(ClockStepMode mode)
{
    switch (mode)
    {
    case ClockStepMode::kUnavailable: return "unavailable";
    case ClockStepMode::kSync:        return "sync";
    case ClockStepMode::kDeferred:    return "deferred";
    }
    return "unavailable";
}

bool ParseUnit(const std::string& text, ClockStepUnit& out)
{
    if (text == "day")    { out = ClockStepUnit::Day;    return true; }
    if (text == "week")   { out = ClockStepUnit::Week;   return true; }
    if (text == "season") { out = ClockStepUnit::Season; return true; }
    if (text == "year")   { out = ClockStepUnit::Year;   return true; }
    return false;
}

} // namespace

const char* ClockStepUnitName(ClockStepUnit unit)
{
    switch (unit)
    {
    case ClockStepUnit::Day:    return "day";
    case ClockStepUnit::Week:   return "week";
    case ClockStepUnit::Season: return "season";
    case ClockStepUnit::Year:   return "year";
    }
    return "unknown";
}

ClockSection::ClockSection(ClockSource source)
    : mSource(std::move(source))
{}

ClockSection::ClockSection(GameSpeedControllerModule& gameSpeed, WorldStepModule* worldStep, std::function<bool(ClockStepUnit)> step)
{
    GameSpeedControllerModule* gs = &gameSpeed;
    mSource.read = [gs]()
    {
        const GameSpeedController& controller = gs->GetController();
        const GameSpeedState& state = controller.GetState();
        ClockSnapshot snap;
        snap.day = state.dayCounter;
        snap.speedTier = state.speedTier;
        snap.pauseSource = state.pauseSource;
        snap.paused = controller.IsPaused();
        snap.timeScale = controller.GetTimeScale();
        return snap;
    };
    mSource.requestSpeed = [gs](SpeedTier tier) { return gs->RequestSpeed(tier); };
    mSource.step = std::move(step);
    if (worldStep)
    {
        mSource.readMode = [worldStep]()
        {
            return worldStep->GetConfig().deferred ? ClockStepMode::kDeferred : ClockStepMode::kSync;
        };
        mSource.setDeferred = [worldStep](bool deferred) { return worldStep->SetDeferred(deferred); };
    }
}

void ClockSection::GetJSONState(Json::Value& out)
{
    out = Json::Value(Json::objectValue);
    out["mode"] = ModeLabel(mSource.readMode ? mSource.readMode() : ClockStepMode::kUnavailable);

    if (!mSource.read)
    {
        out["available"] = false;
        return;
    }
    out["available"] = true;

    const ClockSnapshot snap = mSource.read();
    const uint64_t day = snap.day;
    const uint64_t dayOfWeek = day % kDaysPerWeek;
    const uint64_t week = WeekOf(day) % kWeeksPerSeason;
    const uint64_t season = SeasonOf(day) % kSeasonsPerYear;
    const uint64_t year = YearOf(day);

    char date[96];
    std::snprintf(date, sizeof(date), "Year %llu, Season %llu, Week %llu, Day %llu",
                  static_cast<unsigned long long>(year + 1), static_cast<unsigned long long>(season + 1),
                  static_cast<unsigned long long>(week + 1), static_cast<unsigned long long>(dayOfWeek + 1));

    out["date"]        = date;
    out["day"]         = static_cast<Json::UInt64>(day);
    out["dayOfWeek"]   = static_cast<Json::UInt64>(dayOfWeek);
    out["week"]        = static_cast<Json::UInt64>(week);
    out["season"]      = static_cast<Json::UInt64>(season);
    out["year"]        = static_cast<Json::UInt64>(year);
    out["paused"]      = snap.paused;
    out["pauseSource"] = PauseSourceLabel(snap.pauseSource);
    out["speed"]       = SpeedTierName(snap.speedTier);
    out["speedTier"]   = static_cast<int>(snap.speedTier);
    out["timeScale"]   = snap.timeScale;
}

void ClockSection::OnCommand(Dia::Core::StringCRC cmd, const Json::Value& args)
{
    if (cmd == kCmdPause)
    {
        if (!mSource.requestSpeed || !mSource.requestSpeed(SpeedTier::Paused))
            DIA_LOG_WARNING("CoW", "ClockSection: pause request not delivered");
        return;
    }

    if (cmd == kCmdSpeed)
    {
        if (!args.isObject() || !args.isMember("value") || !args["value"].isNumeric())
        {
            DIA_LOG_WARNING("CoW", "ClockSection: speed needs a numeric {value} 0..4");
            return;
        }
        const long tier = std::lround(args["value"].asDouble());
        if (tier < 0 || tier > static_cast<long>(SpeedTier::Fastest))
        {
            DIA_LOG_WARNING("CoW", "ClockSection: speed value %ld out of range 0..4", tier);
            return;
        }
        if (!mSource.requestSpeed || !mSource.requestSpeed(static_cast<SpeedTier>(tier)))
            DIA_LOG_WARNING("CoW", "ClockSection: speed request not delivered");
        return;
    }

    if (cmd == kCmdStep)
    {
        ClockStepUnit unit = ClockStepUnit::Day;
        if (args.isObject() && args.isMember("unit"))
        {
            if (!args["unit"].isString() || !ParseUnit(args["unit"].asString(), unit))
            {
                DIA_LOG_WARNING("CoW", "ClockSection: step unit must be day, week, season or year");
                return;
            }
        }
        if (!mSource.step || !mSource.step(unit))
            DIA_LOG_WARNING("CoW", "ClockSection: step %s refused or unavailable", ClockStepUnitName(unit));
        return;
    }

    if (cmd == kCmdMode)
    {
        if (!args.isObject() || !args.isMember("mode") || !args["mode"].isString())
        {
            DIA_LOG_WARNING("CoW", "ClockSection: mode needs {mode: sync|deferred}");
            return;
        }
        const std::string mode = args["mode"].asString();
        if (mode != "sync" && mode != "deferred")
        {
            DIA_LOG_WARNING("CoW", "ClockSection: unknown mode '%s'", mode.c_str());
            return;
        }
        if (!mSource.setDeferred || !mSource.setDeferred(mode == "deferred"))
            DIA_LOG_WARNING("CoW", "ClockSection: mode switch to %s refused or unavailable", mode.c_str());
        return;
    }

    DIA_LOG_WARNING("CoW", "ClockSection: unknown command ignored");
}

} } // namespace CoW::DebugSections

#endif // DIA_DEBUG
