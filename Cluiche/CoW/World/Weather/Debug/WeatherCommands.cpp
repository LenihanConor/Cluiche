#include <World/Weather/Debug/WeatherCommands.h>

#include <DiaAPI/CommandRegistry/ValueParam.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Trace/DiaTrace.h>
#include <DraoiHexWorldWeather/WeatherPreset.h>
#include <DraoiHexWorldWeather/WeatherSimulation.h>
#include <World/Weather/Debug/WeatherCommandSink.h>
#include <World/Weather/Debug/WeatherQueries.h>
#include <World/Weather/Debug/WeatherStateCommands.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace CoW {
namespace WeatherDebug {

namespace {

constexpr const char* kChannel = Weather::kLogChannel;
constexpr const char* kCategory = "weather";
constexpr const char* kOwner = "WeatherModule";

const char* const kVerbs[WeatherCommands::kCommandCount] = { "force", "wind", "params", "state", "load_preset", "find", "info", "influence", "records" };

}  // namespace

// ---- DirectoryPresetSource ------------------------------------------------------------------------------------------

void DirectoryPresetSource::List(std::vector<std::string>& names)
{
    names.clear();
    namespace fs = std::filesystem;
    const World::Name probe = World::PresetPath(World::kWeather, "x");   // Global/Weather/Presets/x.weather_preset.json
    const fs::path dir = (fs::path(mRoot) / probe.c_str()).parent_path();
    static const std::string kSuffix = std::string(".") + World::kWeather + "_preset.json";
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
    {
        if (!it->is_regular_file(ec)) { continue; }
        const std::string file = it->path().filename().string();
        if (file.size() > kSuffix.size() && file.compare(file.size() - kSuffix.size(), kSuffix.size(), kSuffix) == 0)
        {
            names.push_back(file.substr(0, file.size() - kSuffix.size()));
        }
    }
    std::sort(names.begin(), names.end());
}

bool DirectoryPresetSource::Load(const char* name, Json::Value& doc, std::string& error)
{
    const World::Name rel = World::PresetPath(World::kWeather, name);
    if (rel.IsEmpty()) { error = "preset name is empty or too long"; return false; }
    const std::string path = (std::filesystem::path(mRoot) / rel.c_str()).string();
    std::ifstream in(path, std::ios::binary);
    if (!in.good()) { error = "cannot read " + path; return false; }
    std::stringstream ss;
    ss << in.rdbuf();
    Json::Reader reader;
    if (!reader.parse(ss.str(), doc)) { error = path + " is not valid JSON"; return false; }
    return true;
}

// ---- CountingHost ---------------------------------------------------------------------------------------------------

bool WeatherCommands::CountingHost::RegisterQuery(const Dia::Core::StringCRC& name, const Dia::DebugServer::SimHelpInfo& help, Handler handler)
{
    ++mAttempts;
    return mTarget != nullptr && mTarget->RegisterQuery(name, help, handler);
}

bool WeatherCommands::CountingHost::RegisterCommand(const Dia::Core::StringCRC& name, const Dia::DebugServer::SimHelpInfo& help, Handler handler)
{
    ++mAttempts;
    return mTarget != nullptr && mTarget->RegisterCommand(name, help, handler);
}

bool WeatherCommands::CountingHost::Unregister(const Dia::Core::StringCRC& name, Debug::EntryKind kind)
{
    return mTarget != nullptr && mTarget->Unregister(name, kind);
}

// ---- WeatherCommands ------------------------------------------------------------------------------------------------

WeatherCommands::WeatherCommands(Weather::WeatherStage& stage)
    : mStage(stage)
    , mStateDirectory(Weather::kDefaultStateDirectory)
{
    for (uint32_t i = 0; i < kCommandCount; ++i) { mNames[i] = World::CommandName(World::kWeather, kVerbs[i]); }
}

WeatherCommands::~WeatherCommands()
{
    Unregister();
}

void WeatherCommands::Unregister()
{
    mSet.UnregisterAll();
    mRegistered = false;
}

bool WeatherCommands::EnsureParams()
{
    Dia::Attribute::ParameterFile* file = mStage.ParameterFile();
    if (file == nullptr) { file = &mUnloadedFile; }
    if (mParams != nullptr && mParamsFile == file) { return true; }
    mParams.reset(new Debug::ParamCommandHelper(World::kWeather, *file));
    mParamsFile = file;
    mParams->SetMutationEnqueue([this](const Debug::ParamMutation& m) {
        Weather::ParamError err;
        if (m.kind == Debug::ParamMutation::Kind::kReload) { return mStage.QueueReload(); }
        const float value = m.value.isBool() ? (m.value.asBool() ? 1.0f : 0.0f) : m.value.asFloat();
        return mStage.QueueParameterSet(m.key, value, err);
    });
    if (mDayProvider) { mParams->SetDayProvider(mDayProvider); }
    // Queue time checks only (the stage's own queue applies the reload at Capture); apply=true is never used here.
    mParams->SetReloadFn([](bool apply, Debug::ParamReloadResult& result) {
        if (apply) { result.error = "reload is applied by the weather stage at Capture"; return false; }
        return true;
    });
    if (mSidecarRead && mSidecarWrite) { mParams->SetSidecarIO(mSidecarRead, mSidecarWrite); }
    mParams->SetSystemActionHandler([this](const std::string& action, const Json::Value& args) { return SystemAction(action, args); });
    return true;
}

Json::Value WeatherCommands::SystemAction(const std::string& action, const Json::Value& args)
{
    if (action == "cycle") { return CycleAction(args); }
    Json::Value r(Json::objectValue);
    r["success"] = false;
    r["error"] = "action: unknown action '" + action + "' (get, list, set, reload, save_defaults, cycle)";
    r["field"] = "action";
    return r;
}

// params action:cycle: one runtime change to a climate cycle, queued on the stage and applied at the next Capture.
Json::Value WeatherCommands::CycleAction(const Json::Value& args)
{
    DIA_TRACE_ZONE("WeatherCommands::CycleAction", Dia::Observation::Trace::Category::kNone);
    Weather::WeatherCommand cmd;
    Json::Value reply;
    if (!Parse(Weather::WeatherVerb::ParamsCycle, "params", "id", args, cmd, reply)) { return reply; }

    Weather::CycleChange change;
    change.id = Dia::Core::StringCRC(cmd.cycleId.AsCStr());
    if (cmd.cycleUnpin)      { change.kind = Weather::CycleChange::Kind::Unpin; }
    else if (cmd.cyclePin)   { change.kind = Weather::CycleChange::Kind::Pin;   change.value = static_cast<uint32_t>(cmd.cycleDays); }
    else if (cmd.cycleStart) { change.kind = Weather::CycleChange::Kind::Start; change.value = static_cast<uint32_t>(cmd.cycleDays); }
    else                     { change.kind = cmd.cycleEnabled ? Weather::CycleChange::Kind::Enable : Weather::CycleChange::Kind::Disable; }

    if (!mStage.HasClimateCycle(change.id))
    {
        const std::string message = std::string("unknown cycle id '") + cmd.cycleId.AsCStr() + "'";
        return Reject("params", "id", message.c_str());
    }
    if (!mStage.QueueCycleChange(change))
    {
        return Refuse("params", "mutation queue is full, nothing queued; try again after the next step");
    }
    Json::Value r = Queued(1);
    r["id"] = cmd.cycleId.AsCStr();
    return r;
}

bool WeatherCommands::Register(Debug::ISimCommandHost& host)
{
    using Dia::API::ValueParam;
    using Debug::EntryKind;
    using Debug::SimCommandEntry;
    DIA_TRACE_ZONE("WeatherCommands::Register", Dia::Observation::Trace::Category::kNone);

    EnsureParams();

    static const ValueParam kForceParams[] = {
        { "action", "enum", true, "storm | high_pressure | rain", nullptr, false, 0.0f, 0.0f, "storm|high_pressure|rain" },
        { "cell", "int", true, "Target cell index" },
        { "intensity", "float", false, "storm, high_pressure: strength 0..1", nullptr, true, 0.0f, 1.0f },
        { "weeks", "int", false, "storm: 1..13, default 4; high_pressure: 1..52" },
        { "radius", "int", false, "storm: radius in cells, default 3" },
        { "amount", "float", false, "rain: amount 0..1", nullptr, true, 0.0f, 1.0f } };
    static const ValueParam kWindParams[] = {
        { "action", "enum", true, "set | set_region | clear", nullptr, false, 0.0f, 0.0f, "set|set_region|clear" },
        { "cell", "int", false, "set: target cell index" },
        { "degrees", "float", false, "set, set_region: on-screen counter-clockwise direction", "deg", true, 0.0f, 360.0f },
        { "speed", "float", false, "set, set_region: wind speed 0..1", nullptr, true, 0.0f, 1.0f },
        { "selector", "string", false, "set_region: named selector or region (alias: region)" } };
    static const ValueParam kParamsParams[] = {
        { "action", "enum", true, "get | list | set | reload | save_defaults | cycle", nullptr, false, 0.0f, 0.0f,
          "get|list|set|reload|save_defaults|cycle" },
        { "key", "string", false, "Parameter key (get, set)" },
        { "prefix", "string", false, "Only parameters whose key starts with this (list)" },
        { "value", "string", false, "New value (set): a number or bool" },
        { "target", "enum", false, "reload: params (default) | cycles (re-read the climate cycle file)", nullptr, false, 0.0f, 0.0f, "params|cycles" },
        { "id", "string", false, "cycle: the climate cycle id" },
        { "enabled", "bool", false, "cycle: enable (true) or disable (false) the cycle" },
        { "pin", "int", false, "cycle: pin the cycle at this phase day" },
        { "unpin", "bool", false, "cycle: true releases the pin" },
        { "start", "int", false, "cycle: set the cycle's start phase day" } };
    static const ValueParam kStateParams[] = {
        { "action", "enum", true, "export | import", nullptr, false, 0.0f, 0.0f, "export|import" },
        { "file", "string", true, "State file name without directory or extension" } };
    static const ValueParam kPresetParams[] = {
        { "name", "string", true, "Preset id; an unknown name lists the available ones" } };
    static const ValueParam kFindParams[] = {
        { "what", "enum", true, "storms | droughts | rain_shadow", nullptr, false, 0.0f, 0.0f, "storms|droughts|rain_shadow" },
        { "weeks", "int", false, "droughts: weeks of history to scan" },
        { "cell", "int", false, "rain_shadow: the cell to explain" } };
    static const ValueParam kInfoParams[] = {
        { "what", "enum", true, "profile | memory | cycles", nullptr, false, 0.0f, 0.0f, "profile|memory|cycles" },
        { "day", "int", false, "cycles: scrub to this day (default the latest captured day)" },
        { "cell", "int", false, "cycles: a cell for its weighted contributions and coldness" } };

    static const ValueParam kInfluenceParams[] = {
        { "action", "enum", true, "add | remove | list | clear", nullptr, false, 0.0f, 0.0f, "add|remove|list|clear" },
        { "kind", "string", false, "add: catalogue kind id (list shows them)" },
        { "source", "string", false, "add: source name, default debug; clear: only this source" },
        { "strength", "float", false, "add: influence strength" },
        { "weeks", "int", false, "add: lifetime in weeks" },
        { "falloff", "enum", false, "add: none | linear | smooth, default the kind's", nullptr, false, 0.0f, 0.0f, "none|linear|smooth" },
        { "cells", "string", false, "add: list of cell indices (or centre + radius)" },
        { "centre", "int", false, "add: circle centre cell" },
        { "radius", "int", false, "add: circle radius in cells" },
        { "id", "int", false, "remove: influence id" } };

    SimCommandEntry entries[kCommandCount];
    uint32_t n = 0;
    auto add = [&](uint32_t nameIndex, EntryKind kind, const char* description, const ValueParam* params, unsigned count,
                   std::function<Json::Value(const Json::Value&)> fn) {
        SimCommandEntry& e = entries[n++];
        e.name = mNames[nameIndex].c_str();
        e.kind = kind;
        e.help.meta.description = description;
        e.help.meta.category = kCategory;
        e.help.meta.owner = kOwner;
        e.help.meta.params = params;
        e.help.meta.paramCount = count;
        e.handler = std::move(fn);
    };
    add(0, EntryKind::kCommand, "Force a storm (an influence, next weekly step), high pressure or rain (queued, next Capture) on a cell",
        kForceParams, sizeof(kForceParams) / sizeof(kForceParams[0]), [this](const Json::Value& a) { return Force(a); });
    add(1, EntryKind::kCommand, "Override the wind on a cell or a selector's cells, or clear every override. Queued, applies at the next Capture",
        kWindParams, sizeof(kWindParams) / sizeof(kWindParams[0]), [this](const Json::Value& a) { return Wind(a); });
    add(2, EntryKind::kCommand, "Weather parameters: get, list, set, reload (target params or cycles), save_defaults, and cycle (enable, pin, unpin or start a climate cycle; a preset cannot set the start, the config climate.start or the warm default does)",
        kParamsParams, sizeof(kParamsParams) / sizeof(kParamsParams[0]), [this](const Json::Value& a) { return Params(a); });
    add(3, EntryKind::kCommand, "Export the committed weather state to a file, or import one (validated, then queued for the next Capture)",
        kStateParams, sizeof(kStateParams) / sizeof(kStateParams[0]), [this](const Json::Value& a) { return State(a); });
    add(4, EntryKind::kCommand, "Load and validate a weather preset, then queue it for the next Capture. An unknown name lists the available ones",
        kPresetParams, sizeof(kPresetParams) / sizeof(kPresetParams[0]), [this](const Json::Value& a) { return LoadPreset(a); });
    add(5, EntryKind::kQuery, "Find storms, droughts or the rain shadow of a cell in the committed weather",
        kFindParams, sizeof(kFindParams) / sizeof(kFindParams[0]), [this](const Json::Value& a) { return Find(a); });
    add(6, EntryKind::kQuery, "Step profile, memory and queue use, or climate cycles (spin-up sees them frozen at day 0). Blackboard weather.season/climate_phase/drought/drought_regions are committed-week values, never smoothed; drought refreshes every 4th week",
        kInfoParams, sizeof(kInfoParams) / sizeof(kInfoParams[0]), [this](const Json::Value& a) { return Info(a); });

    add(7, EntryKind::kCommand, "Weather influences: add (kind, strength, weeks, cells or centre+radius), remove, list, clear. Takes effect at the next weekly step",
        kInfluenceParams, sizeof(kInfluenceParams) / sizeof(kInfluenceParams[0]), [this](const Json::Value& a) { return Influence(a); });

    {
        entries[0].help.meta.effect = Dia::API::CommandEffect::kControl;   // force
    entries[1].help.meta.effect = Dia::API::CommandEffect::kControl;   // wind
    entries[2].help.meta.effect = Dia::API::CommandEffect::kDestructive;   // params: reload / save_defaults share the command
    entries[3].help.meta.effect = Dia::API::CommandEffect::kControl;   // state export / import
    entries[4].help.meta.effect = Dia::API::CommandEffect::kControl;   // preset load
    entries[7].help.meta.effect = Dia::API::CommandEffect::kDestructive;   // influences: remove / clear share the command

        // The kit's records helper builds its own entry (name cow.weather.records, help included); it must outlive the registration,
        // and the stage that owns it does. Slot 8 of kVerbs is the same name, kept for the count.
        SimCommandEntry& rec = entries[n++];
        rec = mStage.InfluenceKindRecords().BuildEntry();
        rec.help.meta.category = kCategory;
        rec.help.meta.owner = kOwner;
    }

    mHost.Bind(&host);
    mRegistered = mSet.RegisterAll(mHost, entries, n, kOwner);
    if (mRegistered)
    {
        mFailedEntry = "";
        DIA_LOG_INFO(kChannel, "WTH: %u cow.weather commands registered", static_cast<unsigned>(n));
    }
    else
    {
        const uint32_t attempts = mHost.Attempts();
        mFailedEntry = (attempts >= 1 && attempts <= n) ? entries[attempts - 1].name : "";
    }
    return mRegistered;
}


// ---- handlers -------------------------------------------------------------------------------------------------------

Json::Value WeatherCommands::Reject(const char* verb, const char* field, const char* message) const
{
    DIA_LOG_WARNING(kChannel, "WTH: cow.weather.%s rejected: %s: %s", verb, field, message);
    Json::Value r(Json::objectValue);
    r["success"] = false;
    r["error"] = std::string(field) + ": " + message;
    r["field"] = field;
    return r;
}

// A refusal that is not about one field (a full queue, no committed weather yet).
Json::Value WeatherCommands::Refuse(const char* verb, const char* message) const
{
    DIA_LOG_WARNING(kChannel, "WTH: cow.weather.%s refused: %s", verb, message);
    Json::Value r(Json::objectValue);
    r["success"] = false;
    r["error"] = message;
    return r;
}

void WeatherCommands::AddDay(Json::Value& reply) const
{
    if (!mDayProvider) { return; }   // unknown: the reply says nothing rather than a wrong day
    const Debug::ParamDayInfo day = mDayProvider();
    reply["effectiveDay"] = day.effectiveDay;
    if (day.deferLag > 0) { reply["visibleDay"] = day.effectiveDay + day.deferLag; }
}

Json::Value WeatherCommands::Queued(uint32_t count) const
{
    Json::Value r(Json::objectValue);
    r["success"] = true;
    r["queued"] = true;
    r["entries"] = count;
    r["message"] = "queued, effective at next Capture";
    AddDay(r);
    return r;
}

Weather::WeatherCommandContext WeatherCommands::MakeContext() const
{
    Weather::WeatherCommandContext ctx;
    const uint32_t cellCount = mStage.GetSnapshot().cellCount;
    ctx.cellCount = cellCount;
    if (mResolver)
    {
        // The parser reserves room for every cell. Sort and de-duplicate here (the sinks need ascending cells) and
        // refuse a cell past the grid, whatever the resolver does.
        ctx.resolveSelector = [this, cellCount](const char* name, Dia::Core::Containers::DynamicArray<uint32_t>& cells) {
            if (!mResolver(name, cells)) { return false; }
            std::vector<uint32_t> sorted;
            sorted.reserve(cells.Size());
            for (uint32_t i = 0; i < cells.Size(); ++i) { sorted.push_back(cells[i]); }
            std::sort(sorted.begin(), sorted.end());
            sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());
            if (!sorted.empty() && sorted.back() >= cellCount) { return false; }
            cells.RemoveAll();
            for (uint32_t c : sorted) { cells.Add(c); }
            return true;
        };
    }
    ctx.checkPreset = [this](const char* name, Dia::Core::Containers::DynamicArray<Dia::Core::Containers::String64>& available) {
        std::vector<std::string> names;
        mPresets->List(names);
        bool found = false;
        for (const std::string& n : names)
        {
            if (n == name) { found = true; }
            if (available.Size() < Weather::WeatherCommandContext::kMaxPresetNames)
            {
                Dia::Core::Containers::String64 s;
                s.SetText(n.c_str());
                available.Add(s);
            }
        }
        return found;
    };
    return ctx;
}

// Parses `args` for `verb`. false: `reply` is the rejection. A non-object request names `fallbackField`.
bool WeatherCommands::Parse(Weather::WeatherVerb verb, const char* verbName, const char* fallbackField, const Json::Value& args,
                            Weather::WeatherCommand& cmd, Json::Value& reply) const
{
    if (!args.isObject())
    {
        reply = Reject(verbName, fallbackField, "the arguments must be a JSON object");
        return false;
    }
    const Weather::WeatherCommandContext ctx = MakeContext();
    Weather::CommandError err;
    if (!Weather::ParseWeatherCommand(verb, args, ctx, cmd, err))
    {
        reply = Reject(verbName, err.field.AsCStr(), err.message.AsCStr());
        return false;
    }
    return true;
}

// Queues a parsed force or wind command through the queued sink. Nothing is queued when it is refused.
Json::Value WeatherCommands::Mutate(const char* verb, const Weather::WeatherCommand& cmd)
{
    using Weather::WeatherCommandKind;
    uint32_t needed = 1;
    if (cmd.kind == WeatherCommandKind::WindSetRegion)
    {
        if (cmd.resolvedCells.Size() == 0) { return Reject(verb, "selector", "selects no cells"); }
        if (cmd.resolvedCells.Size() > Weather::kMaxRegionCells) { return Reject(verb, "selector", "selects too many cells for one forcing"); }
    }
    else if (cmd.kind != WeatherCommandKind::WindClear)
    {
        Draoi::HexWorld::Weather::WeatherForcing forcings[4];
        needed = Weather::BuildForcingsFromCommand(cmd, forcings, 4);
    }
    // A storm is two forcings: queue both or neither (a lone half would be a different storm).
    const uint32_t free = Weather::WeatherStage::kQueueCapacity - mStage.QueueCount();
    if (needed > 1 && free < needed) { return Refuse(verb, "mutation queue is full, nothing queued; try again after the next step"); }

    Weather::QueuedSink sink(mStage);
    const Weather::SinkResult result = sink.Apply(cmd);
    if (!result.success)
    {
        return Refuse(verb, mStage.QueueCount() >= Weather::WeatherStage::kQueueCapacity
                                ? "mutation queue is full, nothing queued; try again after the next step"
                                : result.message.AsCStr());
    }
    return Queued(needed);
}

Json::Value WeatherCommands::Force(const Json::Value& args)
{
    DIA_TRACE_ZONE("WeatherCommands::Force", Dia::Observation::Trace::Category::kNone);
    Weather::WeatherCommand cmd;
    Json::Value reply;
    if (!Parse(Weather::WeatherVerb::Force, "force", "action", args, cmd, reply)) { return reply; }
    // A storm is a book influence (source "debug.force"), not a pair of holds: one AddInfluence call, nothing queued.
    // high_pressure and rain keep the queued hooks.
    if (cmd.kind == Weather::WeatherCommandKind::ForceStorm)
    {
        return mInfluence.AddStorm(cmd.cell, cmd.intensity, cmd.weeks, cmd.radius);
    }
    return Mutate("force", cmd);
}

Json::Value WeatherCommands::Wind(const Json::Value& args)
{
    DIA_TRACE_ZONE("WeatherCommands::Wind", Dia::Observation::Trace::Category::kNone);
    Weather::WeatherCommand cmd;
    Json::Value reply;
    if (!Parse(Weather::WeatherVerb::Wind, "wind", "action", args, cmd, reply)) { return reply; }
    return Mutate("wind", cmd);
}

Json::Value WeatherCommands::Params(const Json::Value& args)
{
    DIA_TRACE_ZONE("WeatherCommands::Params", Dia::Observation::Trace::Category::kNone);
    EnsureParams();
    // `reload` takes an optional target: params (the default, the kit helper's reload) or cycles (the climate cycle file).
    Json::Value forwarded = args;
    if (args.isObject() && args["action"].isString() && args["action"].asString() == "reload" && args.isMember("target"))
    {
        if (!args["target"].isString()) { return Reject("params", "target", "not a string"); }
        const std::string target = args["target"].asString();
        if (target == "cycles")
        {
            if (!mStage.QueueReloadClimateCycles())
            {
                return Refuse("params", "mutation queue is full, nothing queued; try again after the next step");
            }
            Json::Value q = Queued(1);
            q["target"] = "cycles";
            DIA_LOG_INFO(kChannel, "WTH: climate cycles reload queued");
            return q;
        }
        if (target != "params")
        {
            const std::string message = "unknown target '" + target + "' (expected params or cycles)";
            return Reject("params", "target", message.c_str());
        }
        forwarded.removeMember("target");
    }
    Json::Value r = mParams->Handle(forwarded);
    if (!r.isObject()) { return Refuse("params", "internal error: non-object result"); }
    if (!r["success"].asBool())
    {
        DIA_LOG_WARNING(kChannel, "WTH: cow.weather.params rejected: %s", r["error"].asString().c_str());
        return r;
    }
    if (!mDayProvider)
    {
        r.removeMember("effectiveDay");   // the helper writes 0 when no day source is wired; say nothing instead
        r.removeMember("visibleDay");
    }
    if (r["queued"].asBool() && !r.isMember("message")) { r["message"] = "queued, effective at next Capture"; }
    return r;
}

Json::Value WeatherCommands::State(const Json::Value& args)
{
    DIA_TRACE_ZONE("WeatherCommands::State", Dia::Observation::Trace::Category::kNone);
    Weather::WeatherCommand cmd;
    Json::Value reply;
    if (!Parse(Weather::WeatherVerb::State, "state", "action", args, cmd, reply)) { return reply; }
    const std::string file = cmd.fileName.AsCStr();
    if (cmd.kind == Weather::WeatherCommandKind::StateExport)
    {
        const Weather::WeatherStateResult result = Weather::ExportWeatherState(mStage, mStateDirectory, file);
        if (!result.ok) { return Reject("state", "file", result.message.c_str()); }
        DIA_LOG_INFO(kChannel, "WTH: weather state exported to '%s'", result.path.c_str());
        Json::Value r(Json::objectValue);
        r["success"] = true;
        r["file"] = result.path;
        r["message"] = result.message;
        return r;
    }
    const WorldStep::RecordSpec* spec = mSpecSource ? mSpecSource() : nullptr;
    if (spec == nullptr) { return Reject("state", "schema", "the weather save schema is not configured, cannot validate an import"); }
    const Weather::WeatherStateResult result = Weather::ImportWeatherState(mStage, *spec, mStateDirectory, file);
    if (!result.ok) { return Reject("state", "file", result.message.c_str()); }
    DIA_LOG_INFO(kChannel, "WTH: weather state imported from '%s', replace queued", result.path.c_str());
    Json::Value r = Queued(1);
    r["file"] = result.path;
    return r;
}

Json::Value WeatherCommands::LoadPreset(const Json::Value& args)
{
    DIA_TRACE_ZONE("WeatherCommands::LoadPreset", Dia::Observation::Trace::Category::kNone);
    Weather::WeatherCommand cmd;
    Json::Value reply;
    if (!Parse(Weather::WeatherVerb::LoadPreset, "load_preset", "name", args, cmd, reply)) { return reply; }
    const char* name = cmd.presetName.AsCStr();
    Json::Value doc;
    std::string error;
    if (!mPresets->Load(name, doc, error)) { return Reject("load_preset", "name", error.c_str()); }
    Weather::WeatherPreset preset;
    Draoi::HexWorld::Weather::PresetError perr;
    if (!Draoi::HexWorld::Weather::LoadWeatherPreset(doc, preset, perr))
    {
        return Reject("load_preset", perr.key.IsEmpty() ? "preset" : perr.key.AsCStr(), perr.reason.AsCStr());
    }
    if (!mStage.QueuePreset(std::move(preset)))
    {
        return Refuse("load_preset", "mutation queue is full, nothing queued; try again after the next step");
    }
    DIA_LOG_INFO(kChannel, "WTH: preset '%s' loaded and queued", name);
    Json::Value r = Queued(1);
    r["preset"] = name;
    return r;
}

// A query reply: an object with an "error" member (the WeatherQueries convention) becomes success:false.
Json::Value WeatherCommands::QueryReply(const char* verb, Json::Value reply) const
{
    if (reply.isObject() && reply.isMember("error")) { return Refuse(verb, reply["error"].asString().c_str()); }
    reply["success"] = true;
    return reply;
}

Json::Value WeatherCommands::Find(const Json::Value& args)
{
    DIA_TRACE_ZONE("WeatherCommands::Find", Dia::Observation::Trace::Category::kNone);
    using Weather::WeatherCommandKind;
    Weather::WeatherCommand cmd;
    Json::Value reply;
    if (!Parse(Weather::WeatherVerb::Find, "find", "what", args, cmd, reply)) { return reply; }
    if (cmd.kind == WeatherCommandKind::FindDroughts)
    {
        if (mHistory == nullptr) { return Reject("find", "history", "the precipitation history recorder is unavailable"); }
        return QueryReply("find", Weather::FindDroughtsReply(*mHistory, mRegionIds, cmd.findWeeks));
    }
    const Draoi::HexWorld::Weather::WeatherSimulation* sim = mStage.CommittedSim();
    const Weather::WeatherSnapshot snap = mStage.GetSnapshot();
    if (sim == nullptr || snap.fields == nullptr || snap.cellCount == 0) { return Refuse("find", "no committed weather yet"); }
    const uint32_t width = sim->Terrain().width;
    if (sim->Neighbours().Size() == 0) { return Refuse("find", "no grid tables yet"); }
    const uint32_t* neighbours = &sim->Neighbours()[0u];
    if (cmd.kind == WeatherCommandKind::FindStorms)
    {
        return QueryReply("find", Weather::FindStormsReply(&snap.fields->pressure[0u], neighbours, snap.cellCount, width));
    }
    return QueryReply("find", Weather::FindRainShadowReply(*snap.fields, neighbours, width, cmd.findCell));
}

Json::Value WeatherCommands::Info(const Json::Value& args)
{
    DIA_TRACE_ZONE("WeatherCommands::Info", Dia::Observation::Trace::Category::kNone);
    Weather::WeatherCommand cmd;
    Json::Value reply;
    if (!Parse(Weather::WeatherVerb::Info, "info", "what", args, cmd, reply)) { return reply; }
    if (cmd.kind == Weather::WeatherCommandKind::InfoMemory)
    {
        return QueryReply("info", Weather::InfoMemoryReply(Weather::GatherMemoryInfo(mStage, mLayersRegistered ? mLayersRegistered() : false)));
    }
    if (cmd.kind == Weather::WeatherCommandKind::InfoCycles) { return InfoCycles(cmd); }
    const Draoi::HexWorld::Weather::WeatherSimulation* sim = mStage.CommittedSim();
    if (sim == nullptr) { return Refuse("info", "no committed weather yet"); }
    return QueryReply("info", Weather::InfoProfileReply(sim->GetLastProfile()));
}

// info what:cycles: BuildCycleReport over the stage's climate. No cycles loaded is an empty `cycles` array, not an error.
Json::Value WeatherCommands::InfoCycles(const Weather::WeatherCommand& cmd) const
{
    const uint32_t day = cmd.hasInfoDay ? cmd.infoDay : mStage.LastCaptureDay();
    const int64_t cell = cmd.hasInfoCell ? static_cast<int64_t>(cmd.infoCell) : -1;
    const Draoi::HexWorld::Weather::CycleReport report = Draoi::HexWorld::Weather::BuildCycleReport(mStage.GetClimate(), day, cell);

    Json::Value r(Json::objectValue);
    r["success"] = true;
    r["day"] = day;
    Json::Value rows(Json::arrayValue);
    for (uint32_t i = 0; i < report.rows.Size(); ++i)
    {
        const Draoi::HexWorld::Weather::CycleReportRow& row = report.rows[i];
        Json::Value j(Json::objectValue);
        j["id"] = row.idText;
        j["enabled"] = row.enabled;
        j["pinned"] = row.pinned;
        j["periodDays"] = row.periodDays;
        j["u"] = row.u;
        j["wave"] = row.wave;
        j["temperature"] = row.temperature;
        j["evaporation"] = row.evaporation;
        j["windLatitudeShift"] = row.windLatitudeShift;
        rows.append(j);
    }
    r["cycles"] = rows;
    Json::Value totals(Json::objectValue);
    totals["temperature"] = report.totalTemperature;
    totals["evaporation"] = report.totalEvaporation;
    totals["windLatitudeShift"] = report.totalWindLatitudeShift;
    r["totals"] = totals;
    r["hasCell"] = report.hasCell;
    if (report.hasCell)
    {
        r["cell"] = cmd.infoCell;
        r["coldness"] = report.coldness;
    }
    return r;
}

}  // namespace WeatherDebug
}  // namespace CoW
