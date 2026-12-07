#include "StartStateSaver.h"

#include <DiaAttribute/AssetEnvelope.h>

#include <utility>

namespace CoW {

StartStateSaver::StartStateSaver(StartStateManager& manager, const StartStateSeams& seams, const TerrainState& terrain,
                                 std::string sourceRoot, ICatalogueFileSystem* fs)
    : mManager(manager), mSeams(seams), mTerrain(terrain), mSourceRoot(std::move(sourceRoot)), mFs(fs)
{
}

void StartStateSaver::Log(BundleLogLevel level, const std::string& text) const
{
    if (mSeams.log) mSeams.log(level, text);
}

SafeSaveResult StartStateSaver::Save(const std::string& id, bool overwrite)
{
    SafeSaveResult fail;
    auto refuse = [&](const std::string& reason, BundleLogLevel level)
    {
        fail.error = reason;
        Log(level, "start state save '" + id + "' refused: " + reason);
        return fail;
    };

    if (mSourceRoot.empty()) return refuse(kMissingSourceMessage, BundleLogLevel::Error);
    if (!mTerrain.IsBaked()) return refuse("bake the terrain first", BundleLogLevel::Error);

    Draoi::HexWorld::AssetBundle::IWorldAssetParticipant* participant =
        mSeams.registry ? mSeams.registry->Find(mSeams.kinds.startState) : nullptr;
    if (!participant) return refuse("no start-state participant", BundleLogLevel::Error);

    Json::Value capture;
    try
    {
        capture = participant->Capture();
    }
    catch (const std::exception& e)
    {
        return refuse(std::string("start state capture failed: ") + e.what(), BundleLogLevel::Error);
    }
    const Json::Value& cells = capture["cells"];
    if (!cells.isArray() || cells.empty()) return refuse("no edited cells", BundleLogLevel::Error);

    const HexWorldAssetBundle::AssetKind& row = StartStateKind();
    Json::Value doc(Json::objectValue);
    Dia::Attribute::WriteEnvelope(doc, row.formatId, mSeams.kinds.packVersion);
    doc["world"]["baked"] = mTerrain.BakedId();
    doc["world"]["hash"] = mTerrain.ContentHash();
    doc["cells"] = cells;

    CatalogueRecordSpec record;
    record.id = MakeRecordId(row.formatId, id);
    record.type = row.formatId;
    record.sourcePath = StartStatePath(id);

    const std::string text = Dia::Attribute::SerialiseStable(doc);
    ICatalogueFileSystem& fsys = mFs ? *mFs : RealCatalogueFileSystem();
    SafeSaveResult result = SafeSave(mSourceRoot, "startstate", id, text, record, overwrite, fsys);
    if (!result.ok)
    {
        Log(BundleLogLevel::Error, "start state save '" + id + "' refused: " + result.error);
        return result;
    }
    if (result.overwritten) Log(BundleLogLevel::Warning, "start state '" + id + "' overwritten: " + result.path);
    Log(BundleLogLevel::Info, "start state saved: " + result.path);

    mManager.MarkSaved(id, capture);
    return result;
}

} // namespace CoW
