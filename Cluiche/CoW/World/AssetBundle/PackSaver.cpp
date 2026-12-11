#include "PackSaver.h"

#include <DiaAttribute/AssetEnvelope.h>

#include <utility>

namespace CoW {

namespace {
    // Only the envelope keys (and basedOn): no value differs from the sidecar defaults.
    bool IsEmptyDiff(const Json::Value& capture)
    {
        for (const std::string& key : capture.getMemberNames())
            if (key != "format" && key != "version" && key != "basedOn") return false;
        return true;
    }

    // Leaf values in a capture, not counting the envelope keys.
    int CountLeaves(const Json::Value& v)
    {
        int n = 0;
        if (v.isObject())
            for (const std::string& key : v.getMemberNames()) n += CountLeaves(v[key]);
        else if (v.isArray())
            for (const Json::Value& e : v) n += CountLeaves(e);
        else
            n = 1;
        return n;
    }

    int CountOverrides(const Json::Value& capture)
    {
        int n = 0;
        for (const std::string& key : capture.getMemberNames())
            if (key != "format" && key != "version" && key != "basedOn") n += CountLeaves(capture[key]);
        return n;
    }

    std::string BasedOnOf(const Json::Value& doc)
    {
        return doc.isObject() && doc["basedOn"].isString() ? doc["basedOn"].asString() : std::string();
    }
}

PackSaver::PackSaver(PackManager& packs, const PackManagerSeams& seams, std::string sourceRoot, ICatalogueFileSystem* fs)
    : mPacks(packs), mSeams(seams), mSourceRoot(std::move(sourceRoot)), mFs(fs)
{
}

void PackSaver::Log(BundleLogLevel level, const std::string& text) const
{
    if (mSeams.log) mSeams.log(level, text);
}

SaveCheck PackSaver::Check(PackKind kind, const std::string& id, bool overwrite) const
{
    const PackKindInfo& info = kPackKindTable[static_cast<size_t>(kind)];
    Json::Value capture;
    std::string error;
    if (!mPacks.Capture(kind, capture, error))
    {
        SaveCheck c;
        c.error = error;
        return c;
    }
    ICatalogueFileSystem& fsys = mFs ? *mFs : RealCatalogueFileSystem();
    SaveCheck c = PreflightSave(mSourceRoot, info.name, id, MakeRecordId(PackKindRow(kind).formatId, id), overwrite, fsys);
    c.overrides = CountOverrides(capture);
    return c;
}

SafeSaveResult PackSaver::Save(PackKind kind, const std::string& id, const std::string& displayName, bool overwrite)
{
    const PackKindInfo& info = kPackKindTable[static_cast<size_t>(kind)];
    const HexWorldAssetBundle::AssetKind& row = PackKindRow(kind);

    SafeSaveResult fail;
    Json::Value capture;
    std::string error;
    if (!mPacks.Capture(kind, capture, error))
    {
        fail.error = error;
        CountSaveRefusal(mCounters);
        Log(BundleLogLevel::Error, std::string(info.name) + " pack save refused: " + error);
        return fail;
    }

    CatalogueRecordSpec record;
    record.id = MakeRecordId(row.formatId, id);
    record.type = row.formatId;
    record.sourcePath = HexWorldAssetBundle::RootRelativeFolder(row) + "/" + id + row.match;
    record.displayName = displayName;

    const std::string text = Dia::Attribute::SerialiseStable(capture);
    // Stale when the pack loaded under this id was written against an older sidecar hash than the live one.
    const bool stale = mPacks.CurrentPack(kind) == id && !mPacks.LoadedBasedOn(kind).empty()
                    && mPacks.LoadedBasedOn(kind) != BasedOnOf(capture);

    ICatalogueFileSystem& fsys = mFs ? *mFs : RealCatalogueFileSystem();
    SafeSaveResult result = SafeSave(mSourceRoot, info.name, id, text, record, overwrite, fsys, mCounters);
    if (!result.ok)
    {
        Log(BundleLogLevel::Error, std::string(info.name) + " pack save '" + id + "' refused: " + result.error);
        return result;
    }

    if (result.overwritten)
        Log(BundleLogLevel::Warning, std::string(info.name) + " pack '" + id + "' overwritten: " + result.path);
    if (stale)
        Log(BundleLogLevel::Warning, std::string(info.name) + " pack '" + id + "' was stale (older sidecar): re-saved against the current one");
    if (IsEmptyDiff(capture))
        Log(BundleLogLevel::Info, std::string(info.name) + " pack '" + id + "': pack equals the defaults (envelope only)");
    Log(BundleLogLevel::Info, std::string(info.name) + " pack saved: " + result.path);

    mPacks.MarkSaved(kind, id, capture);
    return result;
}

} // namespace CoW
