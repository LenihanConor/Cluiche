#include <World/Weather/Debug/WeatherDebugDomain.h>
#ifdef DIA_DEBUG

#include <DiaObservation/Log/DiaLog.h>
#include <DiaVisualDebugger/Domain/DebugGroupAccents.h>
#include <World/Weather/WeatherStage.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace CoW {
namespace WeatherDebug {

namespace {
const Dia::Core::StringCRC kCmdToggleWindOverlay("toggle_wind_overlay");
const Dia::Core::StringCRC kCmdSetWindOverlay("set_wind_overlay");
const Dia::Core::StringCRC kCmdToggle("toggle");

const char* const kSeasonNames[4] = { "Spring", "Summer", "Autumn", "Winter" };
constexpr uint32_t kWeeksPerSeason = 13;

// UTF-8 glyphs the card uses (kept as escapes so the source encoding cannot change them).
const char* const kDot = "\xC2\xB7";        // middle dot
const char* const kBullet = "\xE2\x97\x8F";  // black circle
const char* const kUp = "\xE2\x96\xB2";      // up triangle
const char* const kDown = "\xE2\x96\xBC";    // down triangle
const char* const kDash = "\xE2\x80\x93";    // en dash
const char* const kMinus = "\xE2\x88\x92";   // minus sign
const char* const kTimes = "\xC3\x97";       // multiplication sign
const char* const kSigma = "\xCE\xA3";       // capital sigma
const char* const kEllipsis = "\xE2\x80\xA6";
const char* const kTableBaselineReason = "fallback_baseline";

std::string Fmt(const char* format, double v)
{
    char text[48];
    std::snprintf(text, sizeof(text), format, v);
    return text;
}

std::string Days(double days)
{
    const double n = days < 0.0 ? -days : days;
    const std::string count = Fmt("%.0f", n);
    return count + (count == "1" ? " day" : " days");
}

// The change since last week: "▲ 31" / "▼ 0.02" / "0" (no change at this precision) / "–" (no previous week).
Json::Value Delta(bool known, double now, double prev, const char* format)
{
    Json::Value d(Json::objectValue);
    if (!known)
    {
        d["text"] = kDash;
        d["dir"] = "none";
        return d;
    }
    const double diff = now - prev;
    const std::string mag = Fmt(format, diff < 0.0 ? -diff : diff);
    if (std::strtod(mag.c_str(), nullptr) == 0.0)
    {
        d["text"] = "0";
        d["dir"] = "none";
        return d;
    }
    d["text"] = std::string(diff > 0.0 ? kUp : kDown) + " " + mag;
    d["dir"] = diff > 0.0 ? "up" : "down";
    return d;
}

Json::Value Bar(double value, double min, double max)
{
    Json::Value b(Json::objectValue);
    b["value"] = value;
    b["min"] = min;
    b["max"] = max;
    return b;
}

Json::Value Chip(const char* tone, const std::string& text, const char* title = nullptr)
{
    Json::Value c(Json::objectValue);
    c["tone"] = tone;
    c["text"] = text;
    if (title != nullptr) c["title"] = title;
    return c;
}

bool StepLate(const WeatherDebugStats& s) { return s.slackKnown && s.slackDays < 0.0; }
bool OtherDegraded(const WeatherDebugStats& s) { return !s.failing && !s.degradedReason.empty() && s.degradedReason != kTableBaselineReason; }

std::string Headline(const WeatherDebugStats& s)
{
    if (s.failing) return std::string(kBullet) + " failing: " + (s.degradedReason.empty() ? "unhealthy" : s.degradedReason);
    if (!s.committed) return std::string("waiting for world") + kEllipsis;
    std::string out = std::string(kSeasonNames[s.season % 4u]) + " " + kDot + " wk " + std::to_string(s.week % kWeeksPerSeason + 1u) + " " + kDot + " ";
    if (StepLate(s)) return out + "step late";
    if (!s.influences.empty())
    {
        bool allStorms = true;
        for (const WeatherDebugInfluence& i : s.influences) { if (i.kind != "storm") allStorms = false; }
        const size_t n = s.influences.size();
        if (allStorms) return out + std::to_string(n) + (n == 1 ? " storm" : " storms");
        return out + std::to_string(n) + (n == 1 ? " influence" : " influences");
    }
    const double share = s.cellCount > 0 ? 100.0 * s.rainingCells / s.cellCount : 0.0;
    return out + Fmt("%.0f", share) + "% raining";
}

void WriteStatus(const WeatherDebugStats& s, Json::Value& out)
{
    Json::Value& status = out["status"] = Json::Value(Json::objectValue);
    Json::Value& chips = status["chips"] = Json::Value(Json::arrayValue);
    if (s.failing)
    {
        chips.append(Chip("bad", std::string(kBullet) + " failing"));
        Json::Value& banner = status["banner"] = Json::Value(Json::objectValue);
        banner["tone"] = "bad";
        banner["text"] = "Weather is not stepping";
        banner["why"] = s.degradedReason.empty() ? "unhealthy" : s.degradedReason;
    }
    else if (OtherDegraded(s)) { chips.append(Chip("warn", std::string(kBullet) + " degraded: " + s.degradedReason)); }
    else if (!s.committed) { chips.append(Chip("info", std::string(kBullet) + " waiting for world")); }
    else if (!StepLate(s)) { chips.append(Chip("ok", std::string(kBullet) + " running")); }
    if (StepLate(s)) { chips.append(Chip("warn", std::string(kBullet) + " step late " + Days(s.slackDays))); }
    if (s.baselineProvider == "table")
    {
        chips.append(Chip("info", "baseline: biome table (no ecology)",
                          "Ecology is not running, so the seasonal baseline comes from the biome table. Expected without ecology."));
    }
}

Json::Value Row(const char* label, const std::string& value, const char* unit = nullptr)
{
    Json::Value r(Json::objectValue);
    r["label"] = label;
    r["value"] = value;
    if (unit != nullptr) r["unit"] = unit;
    return r;
}

Json::Value NowSection(const WeatherDebugStats& s)
{
    Json::Value sec(Json::objectValue);
    sec["title"] = "Now";
    sec["aside"] = s.failing ? "last good week" : "vs last week";
    Json::Value& rows = sec["rows"] = Json::Value(Json::arrayValue);
    const double cells = static_cast<double>(s.cellCount);

    Json::Value rain = Row("Raining cells", std::to_string(s.rainingCells), ("/ " + std::to_string(s.cellCount)).c_str());
    rain["bar"] = Bar(s.rainingCells, 0.0, cells);
    rain["delta"] = Delta(s.hasPrevious, s.rainingCells, s.prevRainingCells, "%.0f");
    rows.append(rain);

    Json::Value moist = Row("Mean moisture", Fmt("%.2f", s.meanMoisture));
    moist["bar"] = Bar(s.meanMoisture, 0.0, 1.0);
    moist["delta"] = Delta(s.hasPrevious, s.meanMoisture, s.prevMeanMoisture, "%.2f");
    rows.append(moist);

    Json::Value snow = Row("Snow pack", Fmt("%.1f", s.totalSnowPack), kSigma);
    snow["bar"] = Bar(s.totalSnowPack, 0.0, cells);   // a full snow pack (1.0) on every cell
    snow["bar"]["tone"] = "snow";
    snow["delta"] = Delta(s.hasPrevious, s.totalSnowPack, s.prevTotalSnowPack, "%.1f");
    rows.append(snow);

    if (s.lowKnown && s.lowAnomaly < 0.0f)
    {
        const double depth = -static_cast<double>(s.lowAnomaly);
        Json::Value low = Row("Deepest low", std::string(kMinus) + Fmt("%.2f", depth));
        std::string note = "cell " + std::to_string(s.lowCell) + " " + kDot + " ";
        note += s.lowRainBoost > 1.0005f ? std::string("rain ") + kTimes + Fmt("%.2f", s.lowRainBoost) : std::string("no rain boost");
        low["note"] = note;
        if (s.gridWidth > 0)
        {
            // The panel posts this on click: the shared viewer section selects the cell (the row is plain text without a grid width).
            Json::Value& cmd = low["command"] = Json::Value(Json::objectValue);
            cmd["domain"] = "viewer";
            cmd["name"] = "select";
            Json::Value& args = cmd["args"] = Json::Value(Json::objectValue);
            args["x"] = static_cast<int>(s.lowCell % s.gridWidth);
            args["y"] = static_cast<int>(s.lowCell / s.gridWidth);
        }
        rows.append(low);
    }
    return sec;
}

Json::Value InfluenceSection(const WeatherDebugStats& s)
{
    Json::Value sec(Json::objectValue);
    sec["title"] = "Storms & influences";
    sec["aside"] = std::to_string(s.influences.size()) + " active";
    if (s.influences.empty())
    {
        sec["empty"] = "none: drop one with cow.weather.influence add storm";
        return sec;
    }
    Json::Value& table = sec["table"] = Json::Value(Json::objectValue);
    Json::Value& cols = table["cols"] = Json::Value(Json::arrayValue);
    for (const char* c : { "#", "kind", "source", "strength", "life", "left" }) cols.append(c);
    Json::Value& rows = table["rows"] = Json::Value(Json::arrayValue);
    for (const WeatherDebugInfluence& i : s.influences)
    {
        Json::Value r(Json::arrayValue);
        r.append(std::to_string(i.id));
        r.append(i.kind);
        r.append(i.source);
        r.append(Fmt("%.2f", i.strength));
        Json::Value life(Json::objectValue);
        life["bar"] = Bar(i.weeksApplied, 0.0, static_cast<double>(i.weeksApplied + i.weeksRemaining));
        r.append(life);
        r.append(std::to_string(i.weeksRemaining) + " wk");
        rows.append(r);
    }
    return sec;
}

Json::Value StepSection(const WeatherDebugStats& s)
{
    Json::Value sec(Json::objectValue);
    sec["title"] = "Step";
    sec["aside"] = "last " + std::to_string(WeatherDebugStats::kStepHistory);
    Json::Value& rows = sec["rows"] = Json::Value(Json::arrayValue);

    Json::Value cpu = Row("CPU", Fmt("%.1f", s.lastStepMs), "ms");
    double scale = s.stepBudgetMs;
    if (scale <= 0.0)
    {
        scale = s.lastStepMs;
        for (double v : s.stepHistoryMs) { if (v > scale) scale = v; }
        if (scale <= 0.0) scale = 1.0;
    }
    cpu["bar"] = Bar(s.lastStepMs, 0.0, scale);
    const bool hot = s.stepBudgetMs > 0.0 && s.lastStepMs > 0.5 * s.stepBudgetMs;
    if (s.stepBudgetMs > 0.0) cpu["bar"]["limit"] = s.stepBudgetMs;
    cpu["bar"]["tone"] = hot ? "warn" : "ok";
    if (hot) cpu["tone"] = "warn";
    Json::Value& spark = cpu["spark"] = Json::Value(Json::arrayValue);
    for (double v : s.stepHistoryMs) spark.append(v);
    rows.append(cpu);

    if (!s.slackKnown) { rows.append(Row("Lands", "n/a")); }
    else if (s.slackDays < 0.0)
    {
        Json::Value lands = Row("Lands", Days(s.slackDays) + " late");
        lands["tone"] = "warn";
        lands["note"] = std::string("slack ") + kMinus + Days(s.slackDays);
        rows.append(lands);
    }
    else
    {
        Json::Value lands = Row("Lands", "on time");
        lands["note"] = "slack " + Days(s.slackDays);
        rows.append(lands);
    }
    return sec;
}

Json::Value FooterItem(const char* label, const std::string& value, const char* tone = nullptr)
{
    Json::Value f(Json::objectValue);
    f["label"] = label;
    f["value"] = value;
    if (tone != nullptr) f["tone"] = tone;
    return f;
}

void WriteCard(const WeatherDebugStats& s, Json::Value& out)
{
    out["headline"] = Headline(s);
    WriteStatus(s, out);

    Json::Value& year = out["year"] = Json::Value(Json::objectValue);
    year["season"] = s.season % 4u;
    year["weekInSeason"] = static_cast<Json::UInt>(s.week % kWeeksPerSeason + 1u);
    year["weeksPerSeason"] = kWeeksPerSeason;
    Json::Value& seasons = year["seasons"] = Json::Value(Json::arrayValue);
    for (const char* n : kSeasonNames) seasons.append(n);

    Json::Value& sections = out["sections"] = Json::Value(Json::arrayValue);
    if (s.committed || s.failing)
    {
        sections.append(NowSection(s));
        sections.append(InfluenceSection(s));
        sections.append(StepSection(s));
    }

    Json::Value& footer = out["footer"] = Json::Value(Json::arrayValue);
    footer.append(FooterItem("world", s.worldBundle.empty() ? std::string("none") : s.worldBundle));
    footer.append(FooterItem("params", s.parameterSource, s.parameterSource == "file" ? nullptr : (s.failing ? "bad" : "warn")));
    footer.append(FooterItem("layers", std::to_string(s.layerCount)));
    footer.append(FooterItem("cmds", std::to_string(s.commandCount)));
}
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

    WriteCard(s, out);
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
