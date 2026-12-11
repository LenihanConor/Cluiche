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

std::string StartStateSaver::Gather(Json::Value& capture) const
{
    if (mSourceRoot.empty()) return kMissingSourceMessage;
    if (!mTerrain.IsBaked()) return "bake the terrain first";

    Draoi::HexWorld::AssetBundle::IWorldAssetParticipant* participant =
        mSeams.registry ? mSeams.registry->Find(mSeams.kinds.startState) : nullptr;
    if (!participant) return "no start-state participant";

    try
    {
        capture = participant->Capture();
    }
    catch (const std::exception& e)
    {
        return std::string("start state capture failed: ") + e.what();
    }
    const Json::Value& cells = capture["cells"];
    if (!cells.isArray() || cells.empty()) return "no edited cells";
    return std::string();
}

SaveCheck StartStateSaver::Check(const std::string& id, bool overwrite) const
{
    SaveCheck c;
    Json::Value capture;
    c.error = Gather(capture);
    if (!c.error.empty()) return c;
    ICatalogueFileSystem& fsys = mFs ? *mFs : RealCatalogueFileSystem();
    c = PreflightSave(mSourceRoot, "startstate", id, MakeRecordId(StartStateKind().formatId, id), overwrite, fsys);
    c.cellCount = static_cast<int>(capture["cells"].size());
    return c;
}

SafeSaveResult StartStateSaver::Save(const std::string& id, bool overwrite)
{
    SafeSaveResult fail;
    auto refuse = [&](const std::string& reason, BundleLogLevel level)
    {
        fail.error = reason;
        CountSaveRefusal(mCounters);
        Log(level, "start state save '" + id + "' refused: " + reason);
        return fail;
    };

    Json::Value capture;
    const std::string why = Gather(capture);
    if (!why.empty()) return refuse(why, BundleLogLevel::Error);
    const Json::Value& cells = capture["cells"];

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
    SafeSaveResult result = SafeSave(mSourceRoot, "startstate", id, text, record, overwrite, fsys, mCounters);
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
