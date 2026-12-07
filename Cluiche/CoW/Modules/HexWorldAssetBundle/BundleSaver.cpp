#include "BundleSaver.h"

#include <DiaAttribute/AssetEnvelope.h>
#include <DraoiHexWorldAssetBundle/BundleResolver.h>

#include <utility>

namespace CoW {

namespace {
    using Draoi::HexWorld::AssetBundle::WorldBundleSpec;

    // Only the envelope keys (and basedOn): nothing differs from the defaults.
    bool IsEmptyDiff(const Json::Value& capture)
    {
        if (!capture.isObject()) return true;
        for (const std::string& key : capture.getMemberNames())
            if (key != "format" && key != "version" && key != "basedOn") return false;
        return true;
    }

    // Global-relative path of an asset: "<folder>/<id><extension>" (the bundle file source accepts it).
    std::string GlobalPath(const HexWorldAssetBundle::AssetKind& row, const std::string& id)
    {
        return HexWorldAssetBundle::FolderNoSlash(row) + "/" + id + row.match;
    }

    // Asset id of a part path: the file name without the kind's extension. Empty when the path does not fit the kind.
    std::string IdFromPath(const HexWorldAssetBundle::AssetKind& row, const std::string& path)
    {
        const size_t slash = path.find_last_of("/\\");
        const std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
        const std::string ext = row.match;
        if (name.size() <= ext.size() || name.compare(name.size() - ext.size(), ext.size(), ext) != 0) return std::string();
        return name.substr(0, name.size() - ext.size());
    }

    std::string UnsavedPackMessage(const char* name)
    {
        const std::string n = name;
        return n + " has unsaved changes: `pack.save_as " + n + " <id>` first, or `pack.clear " + n + "`";
    }
}

BundleSaver::BundleSaver(const BundleLoader& loader, PackManager& packs, StartStateManager& startState,
                         const StartStateSeams& startSeams, const TerrainState& terrain, std::string sourceRoot,
                         ICatalogueFileSystem* fs)
    : mLoader(loader), mPacks(packs), mStartState(startState), mStartSeams(startSeams), mTerrain(terrain),
      mSourceRoot(std::move(sourceRoot)), mFs(fs)
{
}

void BundleSaver::Log(BundleLogLevel level, const std::string& text) const
{
    if (mStartSeams.log) mStartSeams.log(level, text);
}

bool BundleSaver::PackUnsaved(PackKind kind, bool loadedByBundle) const
{
    Json::Value current;
    std::string ignored;
    if (!mPacks.Capture(kind, current, ignored)) return false;   // no participant: nothing to lose
    const Json::Value& baseline = mPacks.AppliedCapture(kind);
    if (baseline.isNull())
        return !loadedByBundle && !IsEmptyDiff(current);   // no baseline recorded: compare against the defaults
    return current != baseline;
}

bool BundleSaver::StartStateUnsaved() const
{
    Draoi::HexWorld::AssetBundle::IWorldAssetParticipant* participant =
        mStartSeams.registry ? mStartSeams.registry->Find(mStartSeams.kinds.startState) : nullptr;
    if (!participant) return false;
    Json::Value current;
    try
    {
        current = participant->Capture();
    }
    catch (const std::exception&)
    {
        return false;
    }
    const Json::Value& baseline = mStartState.AppliedCapture();
    if (baseline.isNull())
        return mLoader.Loaded().startState.empty() && current["cells"].isArray() && !current["cells"].empty();
    return current["cells"] != baseline["cells"];
}

bool BundleSaver::PackLoadedAny(PackKind kind) const
{
    const BundleLoader::LoadedParts& loaded = mLoader.Loaded();
    const std::string* loadedPaths[kPackKindCount] = { &loaded.weather, &loaded.ecology, &loaded.hydro };
    return !loadedPaths[static_cast<size_t>(kind)]->empty() || !mPacks.CurrentPack(kind).empty();
}

std::vector<std::string> BundleSaver::UnsavedParts() const
{
    std::vector<std::string> out;
    for (size_t i = 0; i < kPackKindCount; ++i)
    {
        const PackKind kind = static_cast<PackKind>(i);
        if (PackUnsaved(kind, PackLoadedAny(kind))) out.push_back(kPackKindTable[i].name);
    }
    if (StartStateUnsaved()) out.push_back("startstate");
    return out;
}

std::string BundleSaver::BuildSpec(const std::string& displayName, WorldBundleSpec& spec, CatalogueRecordSpec& record) const
{
    if (mSourceRoot.empty()) return kMissingSourceMessage;

    spec.displayName = displayName;
    const HexWorldAssetBundle::AssetKind& bakedRow = BakedWorldKind();

    // Terrain: edited and un-baked worlds cannot be referenced; baked and unedited preset worlds can.
    if (mTerrain.IsEdited() && !mTerrain.IsBaked())
        return "the world has unbaked edits: bake first (`terrain.bake <id>`)";
    if (mTerrain.IsBaked())
    {
        spec.terrain.isPreset = false;
        spec.terrain.baked = GlobalPath(bakedRow, mTerrain.BakedId());
        record.contains.push_back(MakeRecordId(bakedRow.formatId, mTerrain.BakedId()));
    }
    else if (mTerrain.IsPreset())
    {
        spec.terrain.isPreset = true;
        spec.terrain.preset = mTerrain.PresetId();
        spec.terrain.seed = mTerrain.Seed();
        spec.terrain.size = mTerrain.Size();
    }
    else
    {
        return "no terrain is loaded: load a bundle or bake a world first";
    }

    // Parts: a pack loaded or saved on its own wins; otherwise the path the last bundle load recorded.
    const BundleLoader::LoadedParts& loaded = mLoader.Loaded();
    const std::string* loadedPaths[kPackKindCount] = { &loaded.weather, &loaded.ecology, &loaded.hydro };
    std::string* specPaths[kPackKindCount] = { &spec.weather, &spec.ecology, &spec.hydro };
    for (size_t i = 0; i < kPackKindCount; ++i)
    {
        const PackKind kind = static_cast<PackKind>(i);
        const std::string& current = mPacks.CurrentPack(kind);
        const HexWorldAssetBundle::AssetKind& row = PackKindRow(kind);
        if (PackUnsaved(kind, PackLoadedAny(kind)))
            return UnsavedPackMessage(kPackKindTable[i].name);
        if (!current.empty())
        {
            *specPaths[i] = GlobalPath(row, current);
            record.contains.push_back(MakeRecordId(row.formatId, current));
        }
        else if (!loadedPaths[i]->empty())
        {
            *specPaths[i] = *loadedPaths[i];
            const std::string packId = IdFromPath(row, *loadedPaths[i]);
            if (!packId.empty()) record.contains.push_back(MakeRecordId(row.formatId, packId));
        }
    }

    const HexWorldAssetBundle::AssetKind& startRow = StartStateKind();
    if (StartStateUnsaved()) return "start state has unsaved changes: `startstate.save_as <id>` first, or `startstate.clear`";
    if (!mStartState.CurrentStartState().empty())
    {
        spec.startState = GlobalPath(startRow, mStartState.CurrentStartState());
        record.contains.push_back(MakeRecordId(startRow.formatId, mStartState.CurrentStartState()));
    }
    else if (!loaded.startState.empty())
    {
        spec.startState = loaded.startState;
        const std::string stateId = IdFromPath(startRow, loaded.startState);
        if (!stateId.empty()) record.contains.push_back(MakeRecordId(startRow.formatId, stateId));
    }
    return std::string();
}

SaveCheck BundleSaver::Check(const std::string& id, const std::string& displayName, bool overwrite) const
{
    SaveCheck c;
    WorldBundleSpec spec;
    CatalogueRecordSpec record;
    const std::string why = BuildSpec(displayName.empty() ? id : displayName, spec, record);
    if (why.empty())
    {
        const HexWorldAssetBundle::AssetKind& row = *HexWorldAssetBundle::FindKindByName("world bundle");
        ICatalogueFileSystem& fsys = mFs ? *mFs : RealCatalogueFileSystem();
        c = PreflightSave(mSourceRoot, "bundle", id, MakeRecordId(row.formatId, id), overwrite, fsys);
        c.parts.push_back("terrain");
        if (!spec.weather.empty()) c.parts.push_back("weather");
        if (!spec.ecology.empty()) c.parts.push_back("ecology");
        if (!spec.hydro.empty()) c.parts.push_back("hydro");
        if (!spec.startState.empty()) c.parts.push_back("startstate");
    }
    else
    {
        c.error = why;
    }
    if (!mSourceRoot.empty()) c.unsaved = UnsavedParts();
    return c;
}

SafeSaveResult BundleSaver::Save(const std::string& id, const std::string& displayName, bool overwrite)
{
    SafeSaveResult fail;
    auto refuse = [&](const std::string& reason)
    {
        fail.error = reason;
        CountSaveRefusal(mCounters);
        Log(BundleLogLevel::Error, "bundle save '" + id + "' refused: " + reason);
        return fail;
    };

    WorldBundleSpec spec;
    CatalogueRecordSpec record;
    const std::string why = BuildSpec(displayName.empty() ? id : displayName, spec, record);
    if (!why.empty()) return refuse(why);

    const HexWorldAssetBundle::AssetKind& row = *HexWorldAssetBundle::FindKindByName("world bundle");
    record.id = MakeRecordId(row.formatId, id);
    record.type = row.formatId;
    record.sourcePath = HexWorldAssetBundle::RootRelativeFolder(row) + "/" + id + row.match;
    record.displayName = displayName;

    const std::string text = Dia::Attribute::SerialiseStable(Draoi::HexWorld::AssetBundle::ToJson(spec));
    ICatalogueFileSystem& fsys = mFs ? *mFs : RealCatalogueFileSystem();
    SafeSaveResult result = SafeSave(mSourceRoot, "bundle", id, text, record, overwrite, fsys, mCounters);
    if (!result.ok)
    {
        Log(BundleLogLevel::Error, "bundle save '" + id + "' refused: " + result.error);
        return result;
    }
    if (result.overwritten) Log(BundleLogLevel::Warning, "bundle '" + id + "' overwritten: " + result.path);
    Log(BundleLogLevel::Info, "bundle saved: " + result.path);
    return result;
}

} // namespace CoW
