#include <World/Hydrology/Debug/HydrologyDebugDomain.h>
#ifdef DIA_DEBUG

#include <DiaCore/DebugDomain/DebugGroupAccents.h>
#include <DiaObservation/Log/DiaLog.h>
#include <World/Hydrology/HydrologyModule.h>

#include <cstdio>
#include <string>

namespace CoW::Hydrology {

namespace {
constexpr const char* kDomainChannel = "HYD";
const Dia::Core::StringCRC kCmdPreset("preset");
const Dia::Core::StringCRC kCmdForceYear("force_year");
const Dia::Core::StringCRC kCmdParams("params");

// UTF-8 glyphs (escapes so the source encoding cannot change them).
const char* const kBullet = "\xE2\x97\x8F";    // black circle
const char* const kDash = "\xE2\x80\x93";      // en dash
const char* const kDot = "\xC2\xB7";           // middle dot
const char* const kEllipsis = "\xE2\x80\xA6";
const char* const kPendingText = "pending until next world";

std::string Fmt(const char* format, double v)
{
    char text[48];
    std::snprintf(text, sizeof(text), format, v);
    return text;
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

Json::Value Row(const char* label, const std::string& value, const char* unit = nullptr)
{
    Json::Value r(Json::objectValue);
    r["label"] = label;
    r["value"] = value;
    if (unit != nullptr) r["unit"] = unit;
    return r;
}

Json::Value FooterItem(const char* label, const std::string& value, const char* tone = nullptr)
{
    Json::Value f(Json::objectValue);
    f["label"] = label;
    f["value"] = value;
    if (tone != nullptr) f["tone"] = tone;
    return f;
}

Json::Value Section(const char* title, const char* aside)
{
    Json::Value sec(Json::objectValue);
    sec["title"] = title;
    if (aside != nullptr) sec["aside"] = aside;
    sec["rows"] = Json::Value(Json::arrayValue);
    return sec;
}

void AttachCommand(Json::Value& row, const char* name, const Json::Value& args)
{
    Json::Value& cmd = row["command"] = Json::Value(Json::objectValue);
    cmd["domain"] = "Hydrology";
    cmd["name"] = name;
    cmd["args"] = args;
}

bool SpinningUp(const HydrologyDebugStats& s) { return s.committed && !s.inputKnown; }

std::string Headline(const HydrologyDebugStats& s)
{
    if (s.failing) return std::string(kBullet) + " failing: " + (s.healthText.empty() ? "unhealthy" : s.healthText);
    if (!s.committed) return std::string("waiting for world") + kEllipsis;
    if (SpinningUp(s)) return std::string("spinning up ") + kDot + " wk " + std::to_string(s.week);
    std::string out = "wk " + std::to_string(s.week) + " " + kDot + " ";
    if (s.degraded) return out + "degraded";
    return out + "water " + Fmt("%.0f", s.water.StoreSum());
}

void WriteStatus(const HydrologyDebugStats& s, Json::Value& out)
{
    Json::Value& status = out["status"] = Json::Value(Json::objectValue);
    Json::Value& chips = status["chips"] = Json::Value(Json::arrayValue);
    const std::string cause = s.healthText.empty() ? std::string("unhealthy") : s.healthText;
    if (s.failing)
    {
        chips.append(Chip("bad", std::string(kBullet) + " failing"));
        Json::Value& banner = status["banner"] = Json::Value(Json::objectValue);
        banner["tone"] = "bad";
        banner["text"] = "Hydrology is not stepping";
        banner["why"] = cause;
    }
    else if (s.degraded)
    {
        chips.append(Chip("warn", std::string(kBullet) + " degraded: " + cause));
        Json::Value& banner = status["banner"] = Json::Value(Json::objectValue);
        banner["tone"] = "warn";
        banner["text"] = "Hydrology is degraded";
        banner["why"] = cause;
    }
    else if (!s.committed) { chips.append(Chip("info", std::string(kBullet) + " waiting for world")); }
    else if (SpinningUp(s)) { chips.append(Chip("info", std::string(kBullet) + " spinning up")); }
    else { chips.append(Chip("ok", std::string(kBullet) + " ready")); }

    if (!s.presetName.empty()) { chips.append(Chip("info", "input: preset " + s.presetName)); }
    else { chips.append(Chip("info", "input: " + s.inputSource)); }
}

Json::Value InputSection(const HydrologyDebugStats& s)
{
    Json::Value sec = Section("Water input", "posts cow.hydro.preset");
    Json::Value& rows = sec["rows"];
    if (s.presetNames.empty()) { sec["empty"] = "no presets loaded"; }
    for (const std::string& name : s.presetNames)
    {
        Json::Value r = Row(name.c_str(), name == s.presetName ? "active" : "");
        if (name == s.presetName) r["tone"] = "ok";
        Json::Value args(Json::objectValue);
        args["name"] = name;
        AttachCommand(r, "preset", args);
        rows.append(r);
    }
    const char* const kinds[2][2] = { { "Force wet year", "wet" }, { "Force dry year", "dry" } };
    for (const auto& k : kinds)
    {
        Json::Value r = Row(k[0], s.forcedYearPresetsAvailable ? "" : "unavailable");
        if (s.forcedYearPresetsAvailable)
        {
            Json::Value args(Json::objectValue);
            args["kind"] = k[1];
            AttachCommand(r, "force_year", args);
        }
        else
        {
            r["disabled"] = true;
            r["reason"] = "forced-year presets are not built yet";
        }
        rows.append(r);
    }
    return sec;
}

Json::Value ParametersSection(const HydrologyDebugStats& s)
{
    Json::Value sec = Section("Parameters", "posts cow.hydro.params");
    Json::Value& rows = sec["rows"];
    if (s.params.empty()) { sec["empty"] = "no parameters loaded"; }
    for (const HydrologyParamRow& p : s.params)
    {
        Json::Value r = Row(p.key.c_str(), Fmt("%.4g", p.stored));
        r["bar"] = Bar(p.stored, p.minimum, p.maximum);
        r["note"] = Fmt("%.4g", p.minimum) + " " + kDash + " " + Fmt("%.4g", p.maximum) + (p.initOnly ? " (init-only)" : "");
        rows.append(r);
        if (p.pendingUntilNextWorld)
        {
            Json::Value pend = Row("", kPendingText);
            pend["tone"] = "warn";
            pend["note"] = "stored " + Fmt("%.4g", p.stored) + ", in use " + Fmt("%.4g", p.inUse);
            rows.append(pend);
        }
    }
    return sec;
}

Json::Value StoresSection(const HydrologyDebugStats& s)
{
    const WaterByStore& w = s.water;
    const double total = w.StoreSum();
    Json::Value sec = Section("Water by store", ("total " + Fmt("%.0f", total)).c_str());
    Json::Value& rows = sec["rows"];
    const struct { const char* label; double value; } stores[] = {
        { "Soil", w.soil }, { "Ground", w.ground }, { "Surface", w.surface }, { "River", w.riverStore },
        { "Basin", w.basins }, { "Ice", w.ice }, { "Glacier", w.glacier } };
    for (const auto& st : stores)
    {
        Json::Value r = Row(st.label, Fmt("%.0f", st.value));
        r["bar"] = Bar(st.value, 0.0, total > 0.0 ? total : 1.0);
        r["note"] = Fmt("%.0f", total > 0.0 ? 100.0 * st.value / total : 0.0) + "%";
        rows.append(r);
    }
    return sec;
}

Json::Value FlowsSection(const HydrologyDebugStats& s)
{
    const WaterByStore& w = s.water;
    Json::Value sec = Section("Balance & flows", "this week");
    Json::Value& rows = sec["rows"];
    Json::Value err = Row("Balance error", Fmt("%.4f", w.error));
    if (s.degraded || s.failing) err["tone"] = "warn";
    rows.append(err);
    rows.append(Row("In (rain, melt)", Fmt("%.0f", w.in)));
    rows.append(Row("To sea", Fmt("%.0f", w.seaOut)));
    rows.append(Row("Evaporation", Fmt("%.0f", w.etOut)));
    if (w.largestTreeNodesKnown) rows.append(Row("Largest river tree", std::to_string(w.largestTreeNodes), "nodes"));
    return sec;
}

Json::Value SuccessionSection(const HydrologyDebugStats& s)
{
    Json::Value sec = Section("Succession", "counters");
    Json::Value& rows = sec["rows"];
    if (!s.successionKnown)
    {
        Json::Value r = Row("Counters", "not available");
        r["tone"] = "dim";
        r["note"] = "DraoiHexWorldEcologySuccession is not built yet";
        rows.append(r);
    }
    else { sec["empty"] = "counters are not part of this card yet"; }
    return sec;
}
}

Dia::VisualDebugger::CardDescriptor MakeHydrologyCardDescriptor()
{
    Dia::VisualDebugger::CardDescriptor d;
    d.cardId = Dia::Core::StringCRC("Hydrology");
    d.uses = { Dia::Core::StringCRC("world"), Dia::Core::StringCRC("clock"), Dia::Core::StringCRC("health"),
               Dia::Core::StringCRC("viewer") };
    return d;
}

Dia::Core::StringCRC HydrologyDebugDomain::GetDomainId() const { return Dia::Core::StringCRC("Hydrology"); }
const char* HydrologyDebugDomain::GetDisplayName() const { return "Hydrology"; }
const char* HydrologyDebugDomain::GetDescription() const { return "Hydrology: water stores, balance, input presets and tunable parameters"; }
Dia::Core::StringCRC HydrologyDebugDomain::GetGroup() const { return Dia::Core::StringCRC("Systems"); }
Dia::Core::RGBA HydrologyDebugDomain::GetAccentColour() const { return Dia::VisualDebugger::DebugGroupAccents::kSpatial; }

void HydrologyDebugDomain::GetJSONState(Json::Value& out)
{
    const HydrologyDebugStats& s = mStats;
    out["drawers"] = Json::Value(Json::arrayValue);

    Json::Value& stats = out["stats"] = Json::Value(Json::objectValue);
    stats["committed"] = s.committed;
    stats["week"] = static_cast<Json::UInt64>(s.week);
    stats["storage"] = s.water.storage;
    stats["balanceError"] = s.water.error;
    stats["inputSource"] = s.inputSource;
    stats["preset"] = s.presetName;
    stats["parameterSource"] = s.parameterSource;
    stats["pendingInitOnlyCount"] = s.pendingInitOnlyCount;
    stats["degraded"] = s.degraded;
    stats["failing"] = s.failing;
    stats["healthText"] = s.healthText;

    out["headline"] = Headline(s);
    WriteStatus(s, out);

    Json::Value& sections = out["sections"] = Json::Value(Json::arrayValue);
    sections.append(InputSection(s));
    if (s.paramsLoaded || !s.params.empty()) sections.append(ParametersSection(s));
    if (s.committed || s.failing)
    {
        sections.append(StoresSection(s));
        sections.append(FlowsSection(s));
    }
    sections.append(SuccessionSection(s));

    Json::Value& footer = out["footer"] = Json::Value(Json::arrayValue);
    footer.append(FooterItem("params", s.parameterSource, s.parameterSource == "file" ? nullptr : (s.failing ? "bad" : "warn")));
    footer.append(FooterItem("cmds", s.commandsRegistered ? "registered" : "none", s.commandsRegistered ? nullptr : "warn"));
}

void HydrologyDebugDomain::OnCommand(Dia::Core::StringCRC cmd, const Json::Value& args)
{
    if (cmd == kCmdPreset)
    {
        if (!mPoster || !args.isObject() || !args["name"].isString())
        {
            DIA_LOG_WARNING(kDomainChannel, "HYD: hydrology debug domain: preset needs a string {name} and a poster");
            return;
        }
        Json::Value a(Json::objectValue);
        a["name"] = args["name"];
        mPoster("cow.hydro.preset", a);
    }
    else if (cmd == kCmdForceYear)
    {
        const std::string kind = args.isObject() && args["kind"].isString() ? args["kind"].asString() : std::string();
        if (!mPoster || (kind != "wet" && kind != "dry"))
        {
            DIA_LOG_WARNING(kDomainChannel, "HYD: hydrology debug domain: force_year needs {kind: wet|dry} and a poster");
            return;
        }
        Json::Value a(Json::objectValue);
        a["name"] = kind == "wet" ? "forced_wet_year" : "forced_dry_year";
        mPoster("cow.hydro.preset", a);
    }
    else if (cmd == kCmdParams)
    {
        if (!mPoster || !args.isObject() || !args["action"].isString())
        {
            DIA_LOG_WARNING(kDomainChannel, "HYD: hydrology debug domain: params needs a string {action} and a poster");
            return;
        }
        mPoster("cow.hydro.params", args);
    }
    else
    {
        DIA_LOG_WARNING(kDomainChannel, "HYD: hydrology debug domain: unknown command ignored");
    }
}

void ConnectHydrologyDebugDomain(HydrologyModule& module, HydrologyDebugDomain& domain)
{
    module.SetStatsSink([&domain](const HydrologyDebugStats& stats) { domain.SetStats(stats); });
}

} // namespace CoW::Hydrology

#endif // DIA_DEBUG
