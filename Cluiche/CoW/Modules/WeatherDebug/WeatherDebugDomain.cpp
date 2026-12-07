#include <Modules/WeatherDebug/WeatherDebugDomain.h>
#ifdef DIA_DEBUG

#include <DiaObservation/Log/DiaLog.h>
#include <DiaVisualDebugger/Domain/DebugGroupAccents.h>
#include <Shared/Weather/WeatherStage.h>

#include <cstdio>

namespace CoW {
namespace WeatherDebug {

namespace {
const Dia::Core::StringCRC kCmdToggleWindOverlay("toggle_wind_overlay");
const Dia::Core::StringCRC kCmdSetWindOverlay("set_wind_overlay");
const Dia::Core::StringCRC kCmdToggle("toggle");

const char* const kSeasonNames[4] = { "Spring", "Summer", "Autumn", "Winter" };
}

WeatherDebugDomain::WeatherDebugDomain()
{
    DIA_LOG_INFO(Weather::kLogChannel, "WTH: weather debug domain created");
}

Dia::Core::StringCRC WeatherDebugDomain::GetDomainId() const { return Dia::Core::StringCRC("Weather"); }
const char* WeatherDebugDomain::GetDisplayName() const { return "Weather"; }
const char* WeatherDebugDomain::GetDescription() const { return "A4 weather: week, season, grid totals, step cost and the wind overlay"; }
Dia::Core::StringCRC WeatherDebugDomain::GetGroup() const { return Dia::Core::StringCRC("Systems"); }
// No accent is weather-specific; kSpatial (cyan) fits best: the card describes fields laid over the hex map, and the
// CellLayers viewer domains it sits beside are spatial.
Dia::Core::RGBA WeatherDebugDomain::GetAccentColour() const { return Dia::VisualDebugger::DebugGroupAccents::kSpatial; }

void WeatherDebugDomain::GetJSONState(Json::Value& out)
{
    const WeatherDebugStats& s = mStats;

    Json::Value drawers(Json::arrayValue);
    Json::Value drawer(Json::objectValue);
    drawer["name"] = kOverlayDrawerName;
    drawer["enabled"] = s.overlayEnabled;
    drawers.append(drawer);
    out["drawers"] = drawers;

    Json::Value& stats = out["stats"] = Json::Value(Json::objectValue);
    stats["week"] = static_cast<Json::UInt64>(s.week);
    stats["season"] = s.season;
    stats["seasonName"] = kSeasonNames[s.season % 4u];
    stats["cellCount"] = s.cellCount;
    stats["meanMoisture"] = s.meanMoisture;
    stats["totalSnowPack"] = s.totalSnowPack;
    stats["rainingCells"] = s.rainingCells;
    stats["parameterSource"] = s.parameterSource;
    stats["baselineProvider"] = s.baselineProvider;
    stats["lastStepMs"] = s.lastStepMs;
    if (s.slackKnown)
    {
        char text[32];
        std::snprintf(text, sizeof(text), "%.0f days", s.slackDays);
        stats["slackDays"] = s.slackDays;
        stats["slackText"] = text;
    }
    else
    {
        stats["slackDays"] = Json::Value(Json::nullValue);
        stats["slackText"] = "n/a";
    }
    stats["worldBundle"] = s.worldBundle;
    stats["overlayEnabled"] = s.overlayEnabled;
    stats["layersRegistered"] = s.layersRegistered;
    stats["commandsRegistered"] = s.commandsRegistered;
    stats["degraded"] = !s.degradedReason.empty();
    stats["degradedReason"] = s.degradedReason;
    // Feature 7 (influences), Feature 8 (climate cycles) and Feature 9 (smoothing) rows join here when those are built.
}

void WeatherDebugDomain::SetOverlay(bool enabled)
{
    mStats.overlayEnabled = enabled;
    if (mOverlayHandler) { mOverlayHandler(enabled); }
}

void WeatherDebugDomain::OnCommand(Dia::Core::StringCRC cmd, const Json::Value& args)
{
    if (cmd == kCmdToggleWindOverlay)
    {
        SetOverlay(!mStats.overlayEnabled);
    }
    else if (cmd == kCmdSetWindOverlay)
    {
        if (args.isObject() && args["enabled"].isBool())
        {
            SetOverlay(args["enabled"].asBool());
        }
        else
        {
            DIA_LOG_WARNING(Weather::kLogChannel, "WTH: weather debug domain: set_wind_overlay needs a boolean {enabled}");
        }
    }
    else if (cmd == kCmdToggle)
    {
        if (args.isObject() && args["drawer"].isString() && args["drawer"].asString() == kOverlayDrawerName)
        {
            SetOverlay(!mStats.overlayEnabled);
        }
        else
        {
            DIA_LOG_WARNING(Weather::kLogChannel, "WTH: weather debug domain: toggle needs a {drawer} of '%s'", kOverlayDrawerName);
        }
    }
    else
    {
        DIA_LOG_WARNING(Weather::kLogChannel, "WTH: weather debug domain: unknown command ignored");
    }
}

} // namespace WeatherDebug
} // namespace CoW

#endif // DIA_DEBUG
