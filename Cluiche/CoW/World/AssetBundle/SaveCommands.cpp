#include "SaveCommands.h"
#include "WorldBundleCommands.h"

#include <DraoiHexWorldAssetBundle/WorldContentHash.h>

#include <utility>

namespace CoW {

using namespace Draoi::HexWorld::AssetBundle;

// ---- LoadBaselineSync ---------------------------------------------------------------------------------------------------

LoadBaselineSync::LoadBaselineSync(const BundleLoader& loader, PackManager& packs, StartStateManager& startState,
                                   TerrainState& terrain, IBundleFileSource& files, BundleLogSink log)
    : mLoader(loader), mPacks(packs), mStartState(startState), mTerrain(terrain), mFiles(files), mLog(std::move(log))
{
}

void LoadBaselineSync::Update()
{
    const bool loading = mLoader.IsLoading();
    const bool finished = mWasLoading && !loading
        && (mLoader.State() == BundleLoadState::Done || mLoader.State() == BundleLoadState::Partial);
    mWasLoading = loading;
    if (finished) Sync();
}

namespace {
    // "WorldGen/Baked/isle.wld.json" -> "isle" (file name up to its first dot).
    std::string BakedIdOf(const std::string& path)
    {
        const size_t slash = path.find_last_of("/\\");
        const std::string file = slash == std::string::npos ? path : path.substr(slash + 1);
        return file.substr(0, file.find('.'));
    }
}

void LoadBaselineSync::Sync()
{
    const TerrainSource& spec = mLoader.LoadedTerrain();
    if (spec.isPreset)
    {
        mTerrain.SetPreset(spec.preset, spec.seed, spec.size);
    }
    else if (!spec.baked.empty())
    {
        // The loader hashed the terrain document while it checked the bundle; only a load that did not (none today) reads it again.
        std::string hash = mLoader.LoadedTerrainHash();
        if (hash.empty())
        {
            std::string text;
            Json::Value doc;
            Json::Reader reader;
            if (mFiles.Read(spec.baked, text) && reader.parse(text, doc) && doc.isObject())
                hash = WorldContentHash(doc);
            else if (mLog)
                mLog(BundleLogLevel::Warning, "cannot read the loaded terrain '" + spec.baked + "' to record its hash");
        }
        mTerrain.SetBaked(BakedIdOf(spec.baked), hash);
    }

    // A terrain-only load leaves parameters and edits alone: nothing new to record for them.
    if (mLoader.TerrainOnly()) return;
    for (size_t i = 0; i < kPackKindCount; ++i) mPacks.ResetBaseline(static_cast<PackKind>(i));
    mStartState.ResetBaseline();
}

// ---- save commands ------------------------------------------------------------------------------------------------------

namespace {
    Json::Value Fail(const std::string& reason)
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

    const Json::Value* ArgsArray(const Json::Value& params)
    {
        if (params.isArray()) return &params;
        if (params.isObject() && params["args"].isArray()) return &params["args"];
        return nullptr;
    }

    bool IsOverwriteToken(const Json::Value& v)
    {
        if (v.isBool()) return v.asBool();
        if (!v.isString()) return false;
        const std::string s = v.asString();
        return s == "overwrite" || s == "true" || s == "1";
    }

    // The optional tail of a save command: `overwrite` by name or as a positional token after the first `required`
    // arguments, and (when wanted) the first other positional token as the display name.
    void ReadTail(const Json::Value& params, unsigned required, bool wantsName, std::string& displayName, bool& overwrite)
    {
        overwrite = false;
        displayName.clear();
        if (params.isObject())
        {
            if (IsOverwriteToken(params["overwrite"])) overwrite = true;
            if (wantsName && params["displayName"].isString()) displayName = params["displayName"].asString();
        }
        const Json::Value* args = ArgsArray(params);
        if (!args) return;
        for (unsigned i = required; i < args->size(); ++i)
        {
            const Json::Value& v = (*args)[i];
            if (IsOverwriteToken(v)) overwrite = true;
            else if (wantsName && v.isString() && displayName.empty()) displayName = v.asString();
        }
    }
}

std::string WorldBundleCommands::SaveGate(const void* saver, const char* what) const
{
    if (mSeams.sourceRoot.empty())
    {
        Log(BundleLogLevel::Error, std::string(what) + " refused: " + kMissingSourceMessage);
        return kMissingSourceMessage;
    }
    if (saver == nullptr) return std::string(what) + " is unavailable: the save commands are not wired in this launch";
    return std::string();
}

Json::Value WorldBundleCommands::Saved(const char* eventKind, const std::string& id, const SafeSaveResult& result)
{
    mSavedKind = eventKind;
    mSavedId = id;
    if (mSeams.saveEvents) mSeams.saveEvents->OnSaved(eventKind, id);
    Json::Value d(Json::objectValue);
    d["kind"] = eventKind;
    d["id"] = id;
    d["path"] = result.path;
    d["createdNew"] = result.createdNew;
    d["overwritten"] = result.overwritten;
    d["retries"] = result.retries;
    return d;
}

Json::Value WorldBundleCommands::PackSaveAs(const Json::Value& params)
{
    const std::string gate = SaveGate(mSeams.packSaver, "pack.save_as");
    if (!gate.empty()) return Fail(gate);
    PackKind kind;
    std::string error;
    if (!ParseKind(params, 0, kind, error)) return Fail(error);
    const std::string id = Arg(params, "id", 1);
    if (id.empty()) return Fail("pack id is required");
    const std::string loading = LoadRefusal();
    if (!loading.empty()) return Fail(loading);
    std::string displayName;
    bool overwrite = false;
    ReadTail(params, 2, true, displayName, overwrite);

    const SafeSaveResult result = mSeams.packSaver->Save(kind, id, displayName, overwrite);
    if (!result.ok) return Fail(result.error);
    MarkCustom(&kind, false);
    return Saved(kPackKindTable[static_cast<size_t>(kind)].name, id, result);
}

Json::Value WorldBundleCommands::TerrainBake(const Json::Value& params)
{
    const std::string gate = SaveGate(mSeams.terrainSaver, "terrain.bake");
    if (!gate.empty()) return Fail(gate);
    const std::string id = Arg(params, "id", 0);
    if (id.empty()) return Fail("baked world id is required");
    const std::string loading = LoadRefusal();
    if (!loading.empty()) return Fail(loading);
    std::string displayName;
    bool overwrite = false;
    ReadTail(params, 1, false, displayName, overwrite);

    const SafeSaveResult result = mSeams.terrainSaver->Bake(id, overwrite);
    if (!result.ok) return Fail(result.error);
    return Saved("bake", id, result);
}

Json::Value WorldBundleCommands::StartStateSaveAs(const Json::Value& params)
{
    const std::string gate = SaveGate(mSeams.startStateSaver, "startstate.save_as");
    if (!gate.empty()) return Fail(gate);
    const std::string id = Arg(params, "id", 0);
    if (id.empty()) return Fail("start state id is required");
    const std::string loading = LoadRefusal();
    if (!loading.empty()) return Fail(loading);
    std::string displayName;
    bool overwrite = false;
    ReadTail(params, 1, false, displayName, overwrite);

    const SafeSaveResult result = mSeams.startStateSaver->Save(id, overwrite);
    if (!result.ok) return Fail(result.error);
    MarkCustom(nullptr, true);
    return Saved("startstate", id, result);
}

Json::Value WorldBundleCommands::BundleSaveAs(const Json::Value& params)
{
    const std::string gate = SaveGate(mSeams.bundleSaver, "bundle.save_as");
    if (!gate.empty()) return Fail(gate);
    const std::string id = Arg(params, "id", 0);
    if (id.empty()) return Fail("bundle id is required");
    const std::string loading = LoadRefusal();
    if (!loading.empty()) return Fail(loading);
    std::string displayName;
    bool overwrite = false;
    ReadTail(params, 1, true, displayName, overwrite);

    const SafeSaveResult result = mSeams.bundleSaver->Save(id, displayName, overwrite);
    if (!result.ok) return Fail(result.error);
    return Saved("bundle", id, result);
}

Json::Value WorldBundleCommands::BundleSetDefault(const Json::Value& params)
{
    const std::string gate = SaveGate(mSeams.defaultSetter, "bundle.set_default");
    if (!gate.empty()) return Fail(gate);
    const std::string id = Arg(params, "id", 0);
    if (id.empty()) return Fail("bundle id is required");
    const SetDefaultResult result = mSeams.defaultSetter->SetDefault(id);
    if (!result.ok) return Fail(result.error);
    Json::Value d(Json::objectValue);
    d["id"] = id;
    d["path"] = result.path;
    return d;
}

Json::Value WorldBundleCommands::SavePreviewCmd(const Json::Value& params)
{
    const std::string gate = SaveGate(mSeams.preview, "save.preview");
    if (!gate.empty()) return Fail(gate);

    // `what` is "pack <kind>" (two tokens when typed positionally) or one of bake | startstate | bundle.
    std::string what;
    std::string id;
    const Json::Value* args = ArgsArray(params);
    if (args)
    {
        std::vector<std::string> tokens;
        for (const Json::Value& v : *args)
            if (v.isString()) tokens.push_back(v.asString());
        if (tokens.empty()) return Fail("preview target is required: pack weather|pack ecology|pack hydro|bake|startstate|bundle");
        unsigned next = 1;
        what = tokens[0];
        if (what == "pack")
        {
            if (tokens.size() < 2) return Fail("pack kind is required: weather, ecology or hydro");
            what += " " + tokens[1];
            next = 2;
        }
        if (tokens.size() > next) id = tokens[next];
    }
    else if (params.isObject())
    {
        what = Arg(params, "what", 0);
        id = Arg(params, "id", 1);
    }
    if (what.empty()) return Fail("preview target is required: pack weather|pack ecology|pack hydro|bake|startstate|bundle");
    if (what != "pack weather" && what != "pack ecology" && what != "pack hydro" && what != "bake" && what != "startstate" && what != "bundle")
        return Fail("unknown preview target `" + what + "`: use pack weather|pack ecology|pack hydro|bake|startstate|bundle");
    if (id.empty()) return Fail("id is required");
    std::string displayName;
    bool overwrite = false;
    ReadTail(params, 99, false, displayName, overwrite);   // only the named flag: positional tokens are the target and id

    const SavePreviewResult r = mSeams.preview->Preview(what, id, overwrite);
    Json::Value d(Json::objectValue);
    d["path"] = r.path;
    d["exists"] = r.exists;
    d["ownedByGame"] = r.ownedByGame;
    if (r.blocked) d["blockedReason"] = r.blockedReason;
    if (r.hasOverrides) d["overrides"] = r.overrides;
    if (r.hasCellCount) d["cellCount"] = r.cellCount;
    if (r.hasParts)
    {
        Json::Value parts(Json::arrayValue);
        for (const std::string& p : r.parts) parts.append(p);
        d["parts"] = parts;
        Json::Value unsaved(Json::arrayValue);
        for (const std::string& u : r.unsaved) unsaved.append(u);
        d["unsaved"] = unsaved;
    }
    return d;
}

} // namespace CoW
