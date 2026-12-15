#include "WorldBundleCommands.h"

#include <DiaAPI/CommandRegistry/CommandRegistry.h>
#include <DiaAttribute/AssetEnvelope.h>
#include <DraoiHexWorldAssetBundle/ParticipantRegistry.h>
#include <DraoiHexWorldAssetBundle/WorldContentHash.h>

#include <algorithm>
#include <cstring>

using namespace Draoi::HexWorld::AssetBundle;

namespace CoW {

namespace {
    using Dia::API::ValueParam;
    using Dia::Core::StringCRC;

    constexpr const char* kOwner = "HexWorldAssetBundleModule";
    constexpr const char* kCategory = "cow.world";
    constexpr const char* kKindEnum = "weather|ecology|hydro";

    const ValueParam kIdParam[] = { { "id", "string", true, "bundle id (file name without extension)" } };
    const ValueParam kKindParam[] = { { "kind", "enum", true, "pack kind", nullptr, false, 0.0f, 0.0f, kKindEnum } };
    const ValueParam kKindIdParams[] = {
        { "kind", "enum", true, "pack kind", nullptr, false, 0.0f, 0.0f, kKindEnum },
        { "id", "string", true, "pack id (file name without its extension)" } };
    const ValueParam kPageParam[] = { { "page", "int", false, "0-based page of override rows (default 0)" } };
    const ValueParam kStartStateParam[] = { { "id", "string", true, "start state id" } };
    const ValueParam kBakedParam[] = { { "id", "string", true, "baked world id" } };

    const ValueParam kOverwriteParam = { "overwrite", "bool", false, "replace an existing file written by the game (never a hand-authored record)" };
    const ValueParam kDisplayNameParam = { "displayName", "string", false, "name shown in listings (catalogue record only)" };
    const ValueParam kPackSaveParams[] = {
        { "kind", "enum", true, "pack kind", nullptr, false, 0.0f, 0.0f, kKindEnum },
        { "id", "string", true, "new pack id: 1-48 chars of a-z 0-9 _" }, kDisplayNameParam, kOverwriteParam };
    const ValueParam kBakeSaveParams[] = { { "id", "string", true, "baked world id: 1-48 chars of a-z 0-9 _" }, kOverwriteParam };
    const ValueParam kStartSaveParams[] = { { "id", "string", true, "start state id: 1-48 chars of a-z 0-9 _" }, kOverwriteParam };
    const ValueParam kBundleSaveParams[] = { { "id", "string", true, "bundle id: 1-48 chars of a-z 0-9 _" }, kDisplayNameParam, kOverwriteParam };
    const ValueParam kPreviewParams[] = {
        { "what", "string", true, "pack weather|pack ecology|pack hydro|bake|startstate|bundle" },
        { "id", "string", true, "id the save would write" }, kOverwriteParam };

    constexpr const char* kSaveCommandNames[] = { "cow.world.pack.save_as", "cow.world.terrain.bake", "cow.world.startstate.save_as",
        "cow.world.bundle.save_as", "cow.world.bundle.set_default", "cow.world.save.preview" };

    Json::Value Refuse(const std::string& reason)
    {
        Json::Value v(Json::objectValue);
        v["error"] = reason;
        return v;
    }

    // Reads argument `index` by name, then from an `args` array, then from a bare array. Empty when absent.
    std::string Arg(const Json::Value& params, const char* name, unsigned index)
    {
        if (params.isObject())
        {
            if (params[name].isString()) return params[name].asString();
            const Json::Value& args = params["args"];
            if (args.isArray() && index < args.size() && args[index].isString()) return args[index].asString();
        }
        else if (params.isArray() && index < params.size() && params[index].isString())
        {
            return params[index].asString();
        }
        return std::string();
    }

    std::string StripExtension(const std::string& path, const char* ext)
    {
        const size_t slash = path.find_last_of("/\\");
        const std::string file = slash == std::string::npos ? path : path.substr(slash + 1);
        const size_t n = std::strlen(ext);
        if (file.size() <= n || file.compare(file.size() - n, n, ext) != 0) return std::string();
        return file.substr(0, file.size() - n);
    }

    const char* StateName(BundleLoadState s)
    {
        switch (s)
        {
        case BundleLoadState::Prepare:         return "prepare";
        case BundleLoadState::Snapshot:        return "snapshot";
        case BundleLoadState::ApplyParameters: return "apply_parameters";
        case BundleLoadState::Terrain:         return "terrain";
        case BundleLoadState::Ready:           return "ready";
        case BundleLoadState::StartState:      return "start_state";
        case BundleLoadState::Partial:         return "partial";
        case BundleLoadState::Failed:          return "failed";
        default:                               return "idle";   // Idle and Done
        }
    }

    const char* const kPartNames[kPackKindCount] = { "weather", "ecology", "hydro" };
}

WorldBundleCommands::WorldBundleCommands(const WorldBundleCommandSeams& seams) : mSeams(seams) {}

WorldBundleCommands::~WorldBundleCommands() { Unregister(); }

void WorldBundleCommands::Log(BundleLogLevel level, const std::string& text) const
{
    if (mSeams.log) mSeams.log(level, text);
}

namespace {
    struct Entry
    {
        const char* name;
        const char* description;
        const ValueParam* params;
        unsigned paramCount;
        Json::Value (WorldBundleCommands::*handler)(const Json::Value&);
        Dia::API::CommandEffect effect;
    };
}

bool WorldBundleCommands::Register()
{
    if (mRegistered) return true;
    const Entry entries[] = {
        { "cow.world.status", "Loaded world bundle, terrain source, packs, start state, load state and the enabled actions", nullptr, 0, &WorldBundleCommands::Status, Dia::API::CommandEffect::kObserve },
        { "cow.world.bundle.list", "World bundles with display names", nullptr, 0, &WorldBundleCommands::BundleList, Dia::API::CommandEffect::kObserve },
        { "cow.world.bundle.load", "Load a world bundle (prepare, snapshot, parameters, terrain, ready, start state)", kIdParam, 1, &WorldBundleCommands::BundleLoad, Dia::API::CommandEffect::kControl },
        { "cow.world.session.hint", "Write the next-launch bundle hint with the current stage as from_stage", kIdParam, 1, &WorldBundleCommands::SessionHintCmd, Dia::API::CommandEffect::kControl },
        { "cow.world.pack.list", "Packs of one kind with display names", kKindParam, 1, &WorldBundleCommands::PackList, Dia::API::CommandEffect::kObserve },
        { "cow.world.pack.load", "Apply a pack live to its system", kKindIdParams, 2, &WorldBundleCommands::PackLoad, Dia::API::CommandEffect::kControl },
        { "cow.world.pack.clear", "Apply the defaults for one pack kind", kKindParam, 1, &WorldBundleCommands::PackClear, Dia::API::CommandEffect::kDestructive },
        { "cow.world.startstate.load", "Apply a start state on top of the current ecology state", kStartStateParam, 1, &WorldBundleCommands::StartStateLoad, Dia::API::CommandEffect::kControl },
        { "cow.world.startstate.clear", "Forget which start state the world has (cells stay)", nullptr, 0, &WorldBundleCommands::StartStateClear, Dia::API::CommandEffect::kDestructive },
        { "cow.world.terrain.list", "Baked worlds with origin and size", nullptr, 0, &WorldBundleCommands::TerrainList, Dia::API::CommandEffect::kObserve },
        { "cow.world.terrain.load", "Load a baked world with the current parameters", kBakedParam, 1, &WorldBundleCommands::TerrainLoad, Dia::API::CommandEffect::kControl },
        { "cow.world.bundle.describe", "Loaded bundle: part status, stale flag and reason, parameter overrides (paged, 0-based)", kPageParam, 1, &WorldBundleCommands::BundleDescribe, Dia::API::CommandEffect::kObserve },
        { "cow.world.pack.save_as", "Save the live weather/ecology/hydro parameters as a new pack under the source tree (needs a dev launch)", kPackSaveParams, 4, &WorldBundleCommands::PackSaveAs, Dia::API::CommandEffect::kDestructive },
        { "cow.world.terrain.bake", "Bake the accepted world to Global/WorldGen/Baked (needs a dev launch)", kBakeSaveParams, 2, &WorldBundleCommands::TerrainBake, Dia::API::CommandEffect::kDestructive },
        { "cow.world.startstate.save_as", "Save the edited cells as a start state for the baked terrain (needs a dev launch)", kStartSaveParams, 2, &WorldBundleCommands::StartStateSaveAs, Dia::API::CommandEffect::kDestructive },
        { "cow.world.bundle.save_as", "Save the loaded parts as a world bundle (needs a dev launch)", kBundleSaveParams, 3, &WorldBundleCommands::BundleSaveAs, Dia::API::CommandEffect::kDestructive },
        { "cow.world.bundle.set_default", "Make a bundle the default world in cow.diagame (needs a dev launch)", kIdParam, 1, &WorldBundleCommands::BundleSetDefault, Dia::API::CommandEffect::kControl },
        { "cow.world.save.preview", "What a save would write and why it would be refused; writes nothing", kPreviewParams, 3, &WorldBundleCommands::SavePreviewCmd, Dia::API::CommandEffect::kObserve },
    };
    mRegistered = true;
    for (const Entry& e : entries)
    {
        Dia::API::CommandInfoJson c;
        c.name = StringCRC(e.name);
        c.meta.description = e.description;
        c.meta.category = kCategory;
        c.meta.owner = kOwner;
        c.meta.effect = e.effect;
        c.meta.params = e.params;
        c.meta.paramCount = e.paramCount;
        c.meta.noArgs = e.paramCount == 0;
        auto handler = e.handler;
        c.callback = [this, handler](const Json::Value& params) { return (this->*handler)(params); };
        if (!Dia::API::RegisterCommandJson(c))
        {
            Unregister();
            return false;
        }
    }
    return true;
}

void WorldBundleCommands::Unregister()
{
    if (!mRegistered) return;
    mRegistered = false;
    for (const char* name : { "cow.world.status", "cow.world.bundle.list", "cow.world.bundle.load", "cow.world.session.hint",
            "cow.world.pack.list", "cow.world.pack.load", "cow.world.pack.clear", "cow.world.startstate.load",
            "cow.world.startstate.clear", "cow.world.terrain.list", "cow.world.terrain.load", "cow.world.bundle.describe" })
        Dia::API::UnregisterCommandJson(StringCRC(name));
    for (const char* name : kSaveCommandNames) Dia::API::UnregisterCommandJson(StringCRC(name));
}

// ---- shared helpers -----------------------------------------------------------------------------------------------

std::string WorldBundleCommands::LoadRefusal() const
{
    return mSeams.loader && mSeams.loader->IsLoading() ? std::string(kBundleIsLoading) : std::string();
}

Json::Value WorldBundleCommands::Action(bool enabled, const std::string& reason) const
{
    Json::Value a(Json::objectValue);
    a["enabled"] = enabled;
    a["reason"] = enabled ? std::string() : reason;
    return a;
}

void WorldBundleCommands::MarkCustom(const PackKind* kind, bool startState)
{
    const uint32_t loads = mSeams.loader->Counters().loads;
    if (!mCustom || loads != mLoadsAtCustom)
    {
        for (bool& t : mPackTouched) t = false;
        mStartTouched = false;
    }
    mCustom = true;
    mLoadsAtCustom = loads;
    if (kind) mPackTouched[static_cast<size_t>(*kind)] = true;
    if (startState) mStartTouched = true;
}

bool WorldBundleCommands::IsCustom() const
{
    return mCustom && mSeams.loader->Counters().loads == mLoadsAtCustom;
}

bool WorldBundleCommands::ParseKind(const Json::Value& params, unsigned index, PackKind& kind, std::string& error) const
{
    const std::string text = Arg(params, "kind", index);
    if (text.empty())
    {
        error = "pack kind is required: weather, ecology or hydro";
        return false;
    }
    for (size_t i = 0; i < kPackKindCount; ++i)
    {
        if (text == kPackKindTable[i].name)
        {
            kind = static_cast<PackKind>(i);
            return true;
        }
    }
    error = "unknown pack kind '" + text + "': expected weather, ecology or hydro";
    return false;
}

// ---- cow.world.status -----------------------------------------------------------------------------------------------

Json::Value WorldBundleCommands::Status(const Json::Value&)
{
    const BundleLoader& loader = *mSeams.loader;
    const bool custom = IsCustom();
    Json::Value d(Json::objectValue);
    d["bundle"] = custom ? std::string("custom") : (loader.LoadedBundleId().empty() ? std::string("none") : loader.LoadedBundleId());
    d["loadState"] = StateName(loader.State());
    d["lastError"] = loader.LastError();
    d["terrain"]["source"] = loader.TerrainSource();

    const std::string loaded[kPackKindCount] = { loader.Loaded().weather, loader.Loaded().ecology, loader.Loaded().hydro };
    for (size_t i = 0; i < kPackKindCount; ++i)
    {
        const bool touched = custom && mPackTouched[i];
        Json::Value part(Json::objectValue);
        part["pack"] = touched ? mSeams.packs->CurrentPack(static_cast<PackKind>(i)) : loaded[i];
        part["stale"] = mSeams.isStale ? mSeams.isStale(kPartNames[i]) : false;
        d[kPartNames[i]] = part;
    }
    Json::Value start(Json::objectValue);
    start["id"] = (custom && mStartTouched) ? mSeams.startState->CurrentStartState() : loader.Loaded().startState;
    start["stale"] = mSeams.isStale ? mSeams.isStale("startState") : false;
    d["startState"] = start;

    Json::Value participants(Json::arrayValue);
    if (mSeams.registry)
    {
        const struct { const char* name; StringCRC kind; } all[] = {
            { "terrain", mSeams.kinds.terrain }, { "weather", mSeams.kinds.weather }, { "ecology", mSeams.kinds.ecology },
            { "hydro", mSeams.kinds.hydro }, { "startState", mSeams.kinds.startState } };
        for (const auto& p : all)
            if (mSeams.registry->Find(p.kind) != nullptr) participants.append(p.name);
    }
    d["participants"] = participants;
    Json::Value skipped(Json::arrayValue);
    for (const std::string& s : loader.SkippedLabels()) skipped.append(s);
    d["skipped"] = skipped;

    // Same reason strings the commands return when they refuse.
    const std::string loading = LoadRefusal();
    Json::Value actions(Json::objectValue);
    for (const char* name : { "bundle.load", "pack.load", "pack.clear", "startstate.load", "startstate.clear", "terrain.load" })
        actions[name] = Action(loading.empty(), loading);
    const bool canSave = !mSeams.sourceRoot.empty();
    for (const char* name : { "pack.save_as", "bundle.save_as", "startstate.save_as", "terrain.bake", "set_default" })
        actions[name] = Action(canSave, kSavingNeedsDevLaunch);
    d["actions"] = actions;
    Json::Value saved(Json::objectValue);
    saved["kind"] = mSavedKind;
    saved["id"] = mSavedId;
    d["saved"] = saved;
    return d;
}

// ---- bundles ------------------------------------------------------------------------------------------------------------

Json::Value WorldBundleCommands::BundleList(const Json::Value&)
{
    struct Row { std::string id, name; };
    std::vector<Row> rows;
    for (const std::string& path : mSeams.files->List(mSeams.bundleFolder))
    {
        const std::string id = StripExtension(path, BundleKind().match);
        if (id.empty()) continue;
        Row row{ id, id };
        std::string text;
        Json::Value doc;
        Json::Reader reader;
        if (mSeams.files->Read(path, text) && reader.parse(text, doc) && doc.isObject() && doc["displayName"].isString()
            && !doc["displayName"].asString().empty())
            row.name = doc["displayName"].asString();
        rows.push_back(row);
    }
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.id < b.id; });
    Json::Value d(Json::objectValue);
    Json::Value list(Json::arrayValue);
    for (const Row& r : rows)
    {
        Json::Value e(Json::objectValue);
        e["id"] = r.id;
        e["displayName"] = r.name;
        list.append(e);
    }
    d["bundles"] = list;
    return d;
}

Json::Value WorldBundleCommands::BundleLoad(const Json::Value& params)
{
    const std::string id = Arg(params, "id", 0);
    if (id.empty()) return Refuse("bundle id is required");
    std::string error;
    if (!mSeams.loader->RequestLoad(id, error)) return Refuse(error);
    Json::Value d(Json::objectValue);
    d["id"] = id;
    d["loadState"] = StateName(mSeams.loader->State());
    return d;
}

Json::Value WorldBundleCommands::SessionHintCmd(const Json::Value& params)
{
    const std::string id = Arg(params, "id", 0);
    if (id.empty()) return Refuse("bundle id is required");
    const std::string stage = mSeams.stageName ? mSeams.stageName() : std::string();
    if (!mSeams.hint->Write(id, stage)) return Refuse("cannot write the session hint");
    Json::Value d(Json::objectValue);
    d["bundle"] = id;
    d["from_stage"] = stage;
    return d;
}

// ---- packs and start state ------------------------------------------------------------------------------------------

Json::Value WorldBundleCommands::PackList(const Json::Value& params)
{
    PackKind kind;
    std::string error;
    if (!ParseKind(params, 0, kind, error)) return Refuse(error);
    Json::Value d(Json::objectValue);
    d["kind"] = kPackKindTable[static_cast<size_t>(kind)].name;
    Json::Value list(Json::arrayValue);
    for (const PackListEntry& p : mSeams.packs->List(kind))
    {
        Json::Value e(Json::objectValue);
        e["id"] = p.id;
        e["displayName"] = p.displayName;
        e["stale"] = p.stale;
        e["staleKnown"] = p.staleKnown;
        list.append(e);
    }
    d["packs"] = list;
    return d;
}

Json::Value WorldBundleCommands::PackLoad(const Json::Value& params)
{
    PackKind kind;
    std::string error;
    if (!ParseKind(params, 0, kind, error)) return Refuse(error);
    const std::string id = Arg(params, "id", 1);
    if (id.empty()) return Refuse("pack id is required");
    const std::string loading = LoadRefusal();
    if (!loading.empty()) return Refuse(loading);
    if (!mSeams.packs->Load(kind, id, error)) return Refuse(error);
    MarkCustom(&kind, false);
    Json::Value d(Json::objectValue);
    d["kind"] = kPackKindTable[static_cast<size_t>(kind)].name;
    d["id"] = id;
    return d;
}

Json::Value WorldBundleCommands::PackClear(const Json::Value& params)
{
    PackKind kind;
    std::string error;
    if (!ParseKind(params, 0, kind, error)) return Refuse(error);
    const std::string loading = LoadRefusal();
    if (!loading.empty()) return Refuse(loading);
    if (!mSeams.packs->Clear(kind, error)) return Refuse(error);
    MarkCustom(&kind, false);
    Json::Value d(Json::objectValue);
    d["kind"] = kPackKindTable[static_cast<size_t>(kind)].name;
    return d;
}

Json::Value WorldBundleCommands::StartStateLoad(const Json::Value& params)
{
    const std::string id = Arg(params, "id", 0);
    if (id.empty()) return Refuse("start state id is required");
    const std::string loading = LoadRefusal();
    if (!loading.empty()) return Refuse(loading);
    std::string error;
    if (!mSeams.startState->Load(id, error)) return Refuse(error);
    MarkCustom(nullptr, true);
    Json::Value d(Json::objectValue);
    d["id"] = id;
    return d;
}

Json::Value WorldBundleCommands::StartStateClear(const Json::Value&)
{
    const std::string loading = LoadRefusal();
    if (!loading.empty()) return Refuse(loading);
    mSeams.startState->Clear();
    MarkCustom(nullptr, true);
    return Json::Value(Json::objectValue);
}

// ---- terrain --------------------------------------------------------------------------------------------------------

Json::Value WorldBundleCommands::TerrainList(const Json::Value&)
{
    Json::Value d(Json::objectValue);
    Json::Value list(Json::arrayValue);
    for (const BakedWorldInfo& w : ListBakedWorlds(*mSeams.files, mSeams.bakedFolder,
             [this](bool warning, const std::string& m) { Log(warning ? BundleLogLevel::Warning : BundleLogLevel::Info, m); }))
    {
        Json::Value e(Json::objectValue);
        e["id"] = w.id;
        e["origin"] = w.origin;
        e["size"] = w.size;
        list.append(e);
    }
    d["worlds"] = list;
    return d;
}

Json::Value WorldBundleCommands::TerrainLoad(const Json::Value& params)
{
    const std::string id = Arg(params, "id", 0);
    if (id.empty()) return Refuse("baked world id is required");
    const std::string loading = LoadRefusal();
    if (!loading.empty()) return Refuse(loading);

    BakedWorldInfo info;
    Json::Value doc;
    std::string error;
    if (!ReadBakedWorld(*mSeams.files, mSeams.bakedFolder, id, info, doc, error)) return Refuse(error);
    if (!mSeams.loader->RequestTerrainOnlyLoad(id, error)) return Refuse(error);
    MarkCustom(nullptr, false);

    // A start state recorded against another terrain no longer fits the new world: forget it, with a Warning.
    bool cleared = false;
    const std::string current = mSeams.startState->CurrentStartState();
    if (!current.empty())
    {
        const std::string newHash = WorldContentHash(doc);
        std::string recorded;
        std::string text;
        Json::Value stateDoc;
        Json::Reader reader;
        if (mSeams.files->Read(StartStatePath(current), text)
            && reader.parse(text, stateDoc) && stateDoc["world"]["hash"].isString())
            recorded = stateDoc["world"]["hash"].asString();
        if (recorded != newHash)
        {
            Log(BundleLogLevel::Warning, "start state '" + current + "' does not match terrain '" + id + "': cleared");
            mSeams.startState->Clear();
            MarkCustom(nullptr, true);
            cleared = true;
        }
    }
    Json::Value d(Json::objectValue);
    d["id"] = id;
    d["startStateCleared"] = cleared;
    return d;
}

// ---- cow.world.bundle.describe ----------------------------------------------------------------------------------------

Json::Value WorldBundleCommands::BundleDescribe(const Json::Value& params)
{
    // Page: a number by name, or text by name / args[0]. Absent = 0.
    size_t page = 0;
    if (params.isObject() && params["page"].isIntegral())
    {
        if (params["page"].asInt64() < 0) return Refuse("page must be a whole number, 0 or more");
        page = static_cast<size_t>(params["page"].asUInt64());
    }
    else
    {
        const std::string text = Arg(params, "page", 0);
        if (!text.empty())
        {
            if (text.size() > 9 || text.find_first_not_of("0123456789") != std::string::npos)
                return Refuse("page must be a whole number, 0 or more");
            page = static_cast<size_t>(std::stoul(text));
        }
    }
    const std::string loading = LoadRefusal();
    if (!loading.empty()) return Refuse(loading);

    const BundleLoader& loader = *mSeams.loader;
    DescriptionInput in;
    in.bundleId = loader.LoadedBundleId();
    in.terrainSource = loader.TerrainSource();
    const struct { const char* name; const std::string& path; PackKind kind; bool isPack; } parts[] = {
        { "weather", loader.Loaded().weather, PackKind::Weather, true },
        { "ecology", loader.Loaded().ecology, PackKind::Ecology, true },
        { "hydro", loader.Loaded().hydro, PackKind::Hydro, true },
        { "startState", loader.Loaded().startState, PackKind::Weather, false } };
    for (const auto& p : parts)
    {
        PartInput part;
        part.name = p.name;
        part.path = p.path;
        part.applied = !p.path.empty();   // the loader only records parts it applied
        part.stale = mSeams.isStale ? mSeams.isStale(p.name) : false;
        if (p.isPack && !p.path.empty())
        {
            std::string text;
            Json::Reader reader;
            if (!mSeams.files->Read(p.path, text) || !reader.parse(text, part.pack) || !part.pack.isObject())
            {
                part.pack = Json::Value();
                Log(BundleLogLevel::Warning, std::string("describe: cannot read pack '") + p.path + "' for " + p.name + ": clamped and dropped values unknown");
            }
            std::string error;
            if (!mSeams.packs->Capture(p.kind, part.live, error))
            {
                part.live = Json::Value();
                Log(BundleLogLevel::Warning, std::string("describe: no live values for ") + p.name + ": " + error);
            }
            if (mSeams.defaultValues && !mSeams.defaultValues(p.name, part.defaults)) part.defaults = Json::Value();
        }
        in.parts.push_back(part);
    }

    const BundleDescription description = BuildBundleDescription(in);
    Json::Value out;
    if (!DescriptionPageToJson(description, page, out))
    {
        const size_t count = DescriptionPageCount(description);
        Log(BundleLogLevel::Warning, "describe: page " + std::to_string(page) + " is out of range");
        return Refuse("page " + std::to_string(page) + " is out of range: " + std::to_string(count) + " page(s), 0-based");
    }
    return out;
}

} // namespace CoW
