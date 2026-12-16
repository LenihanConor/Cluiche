#include <World/Hydrology/Debug/HydrologyCommands.h>

#include <DiaAPI/CommandRegistry/ValueParam.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Trace/DiaTrace.h>

#include <World/Hydrology/HydrologyParameterRules.h>

#include <cstring>
#include <functional>
#include <string>

namespace CoW {
namespace Hydrology {

namespace {

constexpr const char* kChannel = "HYD";
constexpr const char* kCategory = "hydrology";
constexpr const char* kOwner = "HydrologyModule";

}  // namespace

// ---- CountingHost ---------------------------------------------------------------------------------------------------

bool HydrologyCommands::CountingHost::RegisterQuery(const Dia::Core::StringCRC& name, const Dia::DebugServer::SimHelpInfo& help, Handler handler)
{
    ++mAttempts;
    return mTarget != nullptr && mTarget->RegisterQuery(name, help, handler);
}

bool HydrologyCommands::CountingHost::RegisterCommand(const Dia::Core::StringCRC& name, const Dia::DebugServer::SimHelpInfo& help, Handler handler)
{
    ++mAttempts;
    return mTarget != nullptr && mTarget->RegisterCommand(name, help, handler);
}

bool HydrologyCommands::CountingHost::Unregister(const Dia::Core::StringCRC& name, Debug::EntryKind kind)
{
    return mTarget != nullptr && mTarget->Unregister(name, kind);
}

// ---- HydrologyCommands ----------------------------------------------------------------------------------------------

HydrologyCommands::HydrologyCommands(HydrologyStage& stage, IHydrologyCommandSink& sink)
    : mStage(stage)
    , mSink(sink)
{
}

HydrologyCommands::~HydrologyCommands()
{
    Unregister();
}

void HydrologyCommands::Unregister()
{
    mSet.UnregisterAll();
    mRegistered = false;
}

void HydrologyCommands::EnsureParams()
{
    Dia::Attribute::ParameterFile* file = mStage.ParameterFile();
    if (file == nullptr) { file = &mUnloadedFile; }
    if (mParams != nullptr && mParamsFile == file) { return; }
    mParams.reset(new Debug::ParamCommandHelper(World::kHydro, *file));
    mParamsFile = file;
    // A queued set or reload goes to the stage queue and applies at the next Capture (the stage applies it to its own store).
    mParams->SetMutationEnqueue([this](const Debug::ParamMutation& m) {
        if (m.kind == Debug::ParamMutation::Kind::kReload) { return mStage.QueueReload(); }
        if (m.value.isString()) { return false; }   // no enum parameters in the hydrology sidecar
        const float value = m.value.isBool() ? (m.value.asBool() ? 1.0f : 0.0f) : m.value.asFloat();
        ParamError err;
        if (mStage.QueueParameterSet(m.key, value, err)) { return true; }
        // A full queue leaves the helper's own "queue full" text; any other refusal names the key and why.
        if (std::strstr(err.reason, "full") == nullptr) { mEnqueueError = std::string(m.key) + ": " + err.reason; }
        return false;
    });
    mParams->SetDayProvider([this]() { return mDayProvider ? mDayProvider() : Debug::ParamDayInfo(); });
    // Queue-time check only: the stage's queue applies the reload at Capture. The preview reads the sidecar, reports an
    // unreadable or invalid one as an error (nothing queued), and names the init-only keys the reload would defer.
    mParams->SetReloadFn([this](bool apply, Debug::ParamReloadResult& result) {
        if (apply) { result.error = "reload is applied by the hydrology stage at Capture"; return false; }
        ParamError err;
        mReloadDeferred.clear();
        if (!mStage.PreviewReloadDeferredKeys(mReloadDeferred, err))
        {
            result.error = std::string(err.key) + ": " + err.reason;
            return false;
        }
        return true;
    });
    if (mSidecarRead && mSidecarWrite) { mParams->SetSidecarIO(mSidecarRead, mSidecarWrite); }
}

Json::Value HydrologyCommands::NotImplemented(const char* verb)
{
    Json::Value r(Json::objectValue);
    r["success"] = false;
    r["error"] = std::string("cow.hydro.") + verb + " is not implemented yet";
    return r;
}

// A parse or readiness failure: Warning naming the verb and field, nothing queued, a HydroQueryError-shaped reply.
Json::Value HydrologyCommands::Reject(const char* verb, const char* field, const char* message)
{
    DIA_LOG_WARNING(kChannel, "HYD: cow.hydro.%s rejected: %s: %s", verb, field, message);
    return HydroQueryError(field, message);
}

// The parameters the committed state is read under: what the latest Capture latched, else the current values.
Draoi::HexWorld::Hydrology::HydrologyParameters HydrologyCommands::QueryParameters() const
{
    Draoi::HexWorld::Hydrology::HydrologyParameters params;
    mStage.ParametersForWeather(params);
    return params;
}

bool HydrologyCommands::ParseQuery(HydrologyVerb verb, const char* verbName, const Json::Value& args,
                                   const Draoi::HexWorld::Hydrology::HydrologySimulation*& sim, HydrologyCommand& out,
                                   Json::Value& reply) const
{
    sim = mStage.CommittedSim();
    if (sim == nullptr)
    {
        reply = Reject(verbName, "simulation", "no committed hydrology state yet (world not ready)");
        return false;
    }
    const Draoi::HexWorld::Hydrology::HydrologySimulation* committed = sim;
    HydrologyCommandContext ctx;
    ctx.cellCount = committed->Fields().CellCount();
    ctx.gridWidth = committed->Terrain().width;
    ctx.checkBasin = [committed](uint32_t id) { return id < committed->WorkingBasins().Size(); };

    // `basins` paging: BuildBasinsReply emits next:{"from":N}, so `from` and `next` are aliases of `cursor`.
    Json::Value normalised;
    const Json::Value* use = &args;
    if (verb == HydrologyVerb::Basins && args.isObject() && (args.isMember("from") || args.isMember("next")))
    {
        if (args.isMember("cursor"))
        {
            reply = Reject(verbName, "cursor", "give one of cursor, from or next, not several");
            sim = nullptr;
            return false;
        }
        normalised = args;
        Json::Value value = args.isMember("from") ? args["from"] : args["next"];
        if (args.isMember("next") && value.isObject()) { value = value.isMember("from") ? value["from"] : Json::Value("missing from"); }
        normalised.removeMember("from");
        normalised.removeMember("next");
        normalised["cursor"] = value;
        use = &normalised;
    }

    const HydrologyParseResult parsed = ParseHydrologyCommand(verb, *use, ctx);
    if (!parsed.ok)
    {
        reply = Reject(verbName, parsed.error.field.AsCStr(), parsed.error.message.AsCStr());
        sim = nullptr;
        return false;
    }
    out = parsed.command;
    return true;
}

Json::Value HydrologyCommands::HandleState(const Json::Value& args)
{
    DIA_TRACE_ZONE("HydrologyCommands::State", Dia::Observation::Trace::Category::kNone);
    const Draoi::HexWorld::Hydrology::HydrologySimulation* sim = nullptr;
    HydrologyCommand cmd;
    Json::Value reply;
    if (!ParseQuery(HydrologyVerb::State, "state", args, sim, cmd, reply)) { return reply; }
    HydroStateInputs inputs;
    inputs.inputSource = mStage.InputSourceName();
    inputs.parameterSource = mStage.Parameters().IsLoaded() ? "file" : "fallback";
    return BuildStateReply(*sim, QueryParameters(), cmd, inputs);
}

Json::Value HydrologyCommands::HandleBasins(const Json::Value& args)
{
    DIA_TRACE_ZONE("HydrologyCommands::Basins", Dia::Observation::Trace::Category::kNone);
    const Draoi::HexWorld::Hydrology::HydrologySimulation* sim = nullptr;
    HydrologyCommand cmd;
    Json::Value reply;
    if (!ParseQuery(HydrologyVerb::Basins, "basins", args, sim, cmd, reply)) { return reply; }
    return BuildBasinsReply(*sim, QueryParameters(), cmd);
}

Json::Value HydrologyCommands::HandleFind(const Json::Value& args)
{
    DIA_TRACE_ZONE("HydrologyCommands::Find", Dia::Observation::Trace::Category::kNone);
    const Draoi::HexWorld::Hydrology::HydrologySimulation* sim = nullptr;
    HydrologyCommand cmd;
    Json::Value reply;
    if (!ParseQuery(HydrologyVerb::Find, "find", args, sim, cmd, reply)) { return reply; }
    HydroFindInputs inputs;
    inputs.records = mRecords;
    inputs.floodMinSize = mEventConfig.floodMinCells;
    inputs.dryMinCells = mEventConfig.dryMinCells;
    reply = BuildFindReply(*sim, QueryParameters(), cmd, inputs);
    if (!reply["success"].asBool())
    {
        // A builder refusal (for example no tracker for `records`) is still a rejected request: one Warning, nothing queued.
        DIA_LOG_WARNING(kChannel, "HYD: cow.hydro.find rejected: %s", reply["error"].asString().c_str());
    }
    return reply;
}

Json::Value HydrologyCommands::HandleBalance(const Json::Value& args)
{
    DIA_TRACE_ZONE("HydrologyCommands::Balance", Dia::Observation::Trace::Category::kNone);
    const Draoi::HexWorld::Hydrology::HydrologySimulation* sim = nullptr;
    HydrologyCommand cmd;
    Json::Value reply;
    if (!ParseQuery(HydrologyVerb::Balance, "balance", args, sim, cmd, reply)) { return reply; }

    Json::Value r(Json::objectValue);
    r["success"] = true;
    r["inputSource"] = mStage.InputSourceName();
    if (!cmd.hasWeeks)
    {
        // The live record: the last committed week's totals.
        const WaterByStore w = WaterByStore::FromTotals(sim->LastTotals());
        r["mode"] = "live";
        r["week"] = static_cast<Json::UInt64>(sim->CommittedWeek());
        r["error"] = w.error;
        r["storage"] = w.storage;
        r["in"] = w.in;
        r["out"] = w.OutSum();
        return r;
    }

    // A headless run on a copy: the last applied week's mean input held constant, the committed state untouched.
    const HydrologyHooks::AppliedInput& applied = mStage.LastAppliedInput();
    if (!applied.valid) { return Reject("balance", "input", "no week has been applied yet, so there is no input to run"); }
    BalanceRunInput input;
    input.waterToGround = applied.meanWater;
    input.temperature = applied.meanTemperature;
    const BalanceRunResult run = RunBalance(*sim, QueryParameters(), cmd.weeks, input);
    if (!run.ok) { return Reject("balance", run.field, run.error); }
    r["mode"] = "run";
    r["weeks"] = static_cast<Json::UInt>(run.weeks);
    Json::Value errors(Json::arrayValue);
    for (uint32_t i = 0; i < run.weeks; ++i) { errors.append(run.weekError[i]); }
    r["weekErrors"] = errors;
    r["worstError"] = run.worstError;
    r["storage"] = run.finalStores.storage;
    Json::Value in(Json::objectValue);
    in["waterToGround"] = static_cast<double>(input.waterToGround);
    in["temperature"] = static_cast<double>(input.temperature);
    r["input"] = in;
    return r;
}

Json::Value HydrologyCommands::HandleParams(const Json::Value& args)
{
    DIA_TRACE_ZONE("HydrologyCommands::Params", Dia::Observation::Trace::Category::kNone);
    EnsureParams();

    const bool isObject = args.isObject();
    const std::string action = (isObject && args["action"].isString()) ? args["action"].asString() : std::string();

    // `set` on an init-only key is refused here: the helper cannot tell it from a full queue. Nothing is queued.
    if (action == "set" && args["key"].isString() && ParameterRules::IsInitOnlyKey(args["key"].asCString()))
    {
        const std::string key = args["key"].asString();
        const std::string message = key + ": init-only parameter, takes effect with the next world (use a pack or reload)";
        DIA_LOG_WARNING(kChannel, "HYD: cow.hydro.params rejected: %s", message.c_str());
        Json::Value r(Json::objectValue);
        r["success"] = false;
        r["error"] = message;
        r["field"] = "key";
        return r;
    }

    mEnqueueError.clear();
    mReloadDeferred.clear();
    Json::Value r = mParams->Handle(args);
    if (!r.isObject())
    {
        return Reject("params", "action", "internal error: non-object result");
    }
    if (!r["success"].asBool())
    {
        // The stage refused a set the helper's own checks let through (not a full queue): say why, naming the key.
        if (!mEnqueueError.empty() && r["error"].asString().find("queue full") != std::string::npos)
        {
            r["error"] = mEnqueueError;
        }
        DIA_LOG_WARNING(kChannel, "HYD: cow.hydro.params rejected: %s", r["error"].asString().c_str());
        return r;
    }
    if (!mDayProvider)
    {
        r.removeMember("effectiveDay");   // the helper writes 0 when no day source is wired; say nothing instead
        r.removeMember("visibleDay");
    }
    if (r["queued"].asBool())
    {
        r["message"] = "queued, effective at next Capture";
        if (action == "reload")
        {
            // Init-only keys the sidecar changes are stored but wait for the next world; the stage logs the one Warning when
            // it applies the reload at the Capture.
            Json::Value deferred(Json::arrayValue);
            for (const std::string& key : mReloadDeferred) { deferred.append(key); }
            r["deferred"] = deferred;
            if (!mReloadDeferred.empty())
            {
                r["message"] = "queued, effective at next Capture; init-only keys are stored and take effect with the next world";
            }
        }
    }
    return r;
}

Json::Value HydrologyCommands::HandlePreset(const Json::Value& args)
{
    DIA_TRACE_ZONE("HydrologyCommands::Preset", Dia::Observation::Trace::Category::kNone);

    Dia::Core::Containers::DynamicArray<Dia::Core::Containers::String64> names;
    mSink.ListPresetNames(names);

    // With no presets on offer (no loader) the name is not pre-checked: the sink's own refusal is the reply.
    HydrologyCommandContext ctx;
    if (names.Size() > 0)
    {
        ctx.checkPreset = [&names](const char* name) {
            for (uint32_t i = 0; i < names.Size(); ++i)
            {
                if (std::strcmp(names[i].AsCStr(), name) == 0) { return true; }
            }
            return false;
        };
    }
    const HydrologyParseResult parsed = ParseHydrologyCommand(HydrologyVerb::Preset, args, ctx);
    if (!parsed.ok)
    {
        std::string message = parsed.error.message.AsCStr();
        Json::Value available(Json::arrayValue);
        if (std::strcmp(parsed.error.field.AsCStr(), "name") == 0 && message == "unknown preset")
        {
            message += " '" + args["name"].asString() + "'; available: ";
            for (uint32_t i = 0; i < names.Size(); ++i)
            {
                message += (i > 0 ? ", " : "");
                message += names[i].AsCStr();
                available.append(names[i].AsCStr());
            }
        }
        Json::Value r = Reject("preset", parsed.error.field.AsCStr(), message.c_str());
        if (available.size() > 0) { r["available"] = available; }
        return r;
    }

    const SinkResult result = mSink.ApplyPreset(parsed.command.presetName.AsCStr());
    if (!result.success)
    {
        // The sink's error text is the reply (the queued sink refuses presets: the stage has no queued preset entry).
        DIA_LOG_WARNING(kChannel, "HYD: cow.hydro.preset refused: %s", result.message.AsCStr());
        Json::Value r(Json::objectValue);
        r["success"] = false;
        r["error"] = result.message.AsCStr();
        return r;
    }
    DIA_LOG_INFO(kChannel, "HYD: preset '%s' applied", parsed.command.presetName.AsCStr());
    Json::Value r(Json::objectValue);
    r["success"] = true;
    r["preset"] = parsed.command.presetName.AsCStr();
    r["mode"] = parsed.command.coupled ? "coupled" : "fixed";
    r["message"] = result.message.AsCStr();
    return r;
}

bool HydrologyCommands::Register(Debug::ISimCommandHost& host)
{
    using Dia::API::ValueParam;
    using Debug::EntryKind;
    using Debug::SimCommandEntry;
    DIA_TRACE_ZONE("HydrologyCommands::Register", Dia::Observation::Trace::Category::kNone);

    EnsureParams();

    static const ValueParam kStateParams[] = {
        { "cell", "int", false, "Cell index (or an object {q, r}); omit for the world totals" } };
    static const ValueParam kBasinsParams[] = {
        { "id", "int", false, "Basin id; omit to list every basin (paged)" } };
    static const ValueParam kFindParams[] = {
        { "kind", "enum", true, "floods | dry_rivers | records | deep", nullptr, false, 0.0f, 0.0f, "floods|dry_rivers|records|deep" },
        { "limit", "int", false, "1..200, default 50", nullptr, true, 1.0f, 200.0f } };
    static const ValueParam kPresetParams[] = {
        { "name", "string", true, "Water input preset id; an unknown name lists the available ones" },
        { "mode", "enum", false, "fixed (default) | coupled", nullptr, false, 0.0f, 0.0f, "fixed|coupled" } };
    static const ValueParam kBalanceParams[] = {
        { "weeks", "int", false, "1..4: run that many weeks on a copy and report the worst error; omit for the live record", nullptr, true, 1.0f, 4.0f } };

    const World::Name nState = World::CommandName(World::kHydro, "state");
    const World::Name nBasins = World::CommandName(World::kHydro, "basins");
    const World::Name nFind = World::CommandName(World::kHydro, "find");
    const World::Name nPreset = World::CommandName(World::kHydro, "preset");
    const World::Name nBalance = World::CommandName(World::kHydro, "balance");

    SimCommandEntry entries[kCommandCount];
    uint32_t n = 0;
    auto add = [&](const World::Name& name, EntryKind kind, const char* description, const ValueParam* params, unsigned count,
                   std::function<Json::Value(const Json::Value&)> fn) {
        SimCommandEntry& e = entries[n++];
        e.name = name.c_str();
        e.kind = kind;
        e.help.meta.description = description;
        e.help.meta.category = kCategory;
        e.help.meta.owner = kOwner;
        e.help.meta.params = params;
        e.help.meta.paramCount = count;
        e.handler = std::move(fn);
    };
    add(nState, EntryKind::kQuery, "Committed water state: week, totals, balance error and sources; with a cell, that cell's detail rows",
        kStateParams, sizeof(kStateParams) / sizeof(kStateParams[0]), [this](const Json::Value& a) { return HandleState(a); });
    add(nBasins, EntryKind::kQuery, "List every basin with level, volume, fullness and inundated cells (paged), or one basin in detail by id",
        kBasinsParams, sizeof(kBasinsParams) / sizeof(kBasinsParams[0]), [this](const Json::Value& a) { return HandleBasins(a); });
    add(nFind, EntryKind::kQuery, "Find current floods, dry rivers, lake level records or deep cells in the committed water state",
        kFindParams, sizeof(kFindParams) / sizeof(kFindParams[0]), [this](const Json::Value& a) { return HandleFind(a); });
    add(nPreset, EntryKind::kCommand, "Load and validate a water input preset (fixed or coupled), then queue it. An unknown name lists the available ones",
        kPresetParams, sizeof(kPresetParams) / sizeof(kPresetParams[0]), [this](const Json::Value& a) { return HandlePreset(a); });
    add(nBalance, EntryKind::kQuery, "Water balance: the live record, or with weeks (1 to 4) a headless run on a copy of the committed state",
        kBalanceParams, sizeof(kBalanceParams) / sizeof(kBalanceParams[0]), [this](const Json::Value& a) { return HandleBalance(a); });

    // The kit's params helper builds its own entry (name cow.hydro.params, help included). It must outlive the
    // registration, and this object owns it.
    SimCommandEntry& params = entries[n++];
    params = mParams->BuildEntry();
    params.help.meta.category = kCategory;
    params.help.meta.owner = kOwner;
    params.handler = [this](const Json::Value& a) { return HandleParams(a); };

    entries[3].help.meta.effect = Dia::API::CommandEffect::kControl;       // preset load
    entries[5].help.meta.effect = Dia::API::CommandEffect::kDestructive;   // params: reload / save_defaults share the command

    mHost.Bind(&host);
    mRegistered = mSet.RegisterAll(mHost, entries, n, kOwner);
    if (mRegistered)
    {
        mFailedEntry = "";
        DIA_LOG_INFO(kChannel, "HYD: %u cow.hydro commands registered", static_cast<unsigned>(n));
    }
    else
    {
        const uint32_t attempts = mHost.Attempts();
        // entries[] is a stack array: copy the name into a member that outlives this call.
        mFailedName = (attempts >= 1 && attempts <= n) ? entries[attempts - 1].name : "";
        mFailedEntry = mFailedName.c_str();
    }
    return mRegistered;
}

}  // namespace Hydrology
}  // namespace CoW
