#include "TerrainSaver.h"
#include "WorldAssetKinds.h"

#include <DraoiHexWorldAssetBundle/WorldContentHash.h>
#include <json/json.h>

#include <fstream>
#include <sstream>
#include <utility>

namespace CoW {

TerrainSaver::TerrainSaver(ITerrainBaker& baker, TerrainState& terrain, std::string sourceRoot, ICatalogueFileSystem* fs)
    : mBaker(baker), mTerrain(terrain), mSourceRoot(std::move(sourceRoot)), mFs(fs)
{
}

std::string TerrainSaver::PreCheck() const
{
    if (mSourceRoot.empty()) return kMissingSourceMessage;
    if (!mBaker.HasAcceptedWorld()) return "no world to bake: accept a world in World Generation first";
    return std::string();
}

SaveCheck TerrainSaver::Check(const std::string& id, bool overwrite) const
{
    SaveCheck c;
    c.error = PreCheck();
    if (!c.error.empty()) return c;
    const HexWorldAssetBundle::AssetKind* row = HexWorldAssetBundle::FindKindByName("baked world");
    ICatalogueFileSystem& fsys = mFs ? *mFs : RealCatalogueFileSystem();
    c = PreflightSave(mSourceRoot, "bake", id, MakeRecordId(row->formatId, id), overwrite, fsys);
    const int cells = mBaker.CellCount();
    if (cells >= 0) c.cellCount = cells;
    return c;
}

SafeSaveResult TerrainSaver::Bake(const std::string& id, bool overwrite)
{
    SafeSaveResult fail;
    fail.error = PreCheck();
    if (!fail.error.empty())
    {
        CountSaveRefusal(mCounters);
        LogWas(BundleLogLevel::Error, "terrain bake '" + id + "' refused: " + fail.error);
        return fail;
    }

    const HexWorldAssetBundle::AssetKind* row = HexWorldAssetBundle::FindKindByName("baked world");
    CatalogueRecordSpec record;
    record.id = MakeRecordId(row->formatId, id);
    record.type = row->formatId;
    record.sourcePath = HexWorldAssetBundle::RootRelativeFolder(*row) + "/" + id + row->match;
    record.hasValidated = true;
    record.validated = true;

    std::string hash;
    const AssetProducer produce = [&](const std::string& path, CatalogueRecordSpec& rec, std::string& error) {
        if (!mBaker.Bake(path, error)) return false;
        std::ifstream f(path, std::ios::binary);
        std::stringstream ss;
        ss << f.rdbuf();
        Json::Value doc;
        Json::Reader reader;
        if (!f || !reader.parse(ss.str(), doc))
        {
            error = "the baked world `" + path + "` could not be read back";
            return false;
        }
        hash = Draoi::HexWorld::AssetBundle::WorldContentHash(doc);
        rec.terrainHash = hash;
        return true;
    };

    ICatalogueFileSystem& fsys = mFs ? *mFs : RealCatalogueFileSystem();
    SafeSaveResult result = SafeSaveProduced(mSourceRoot, "bake", id, record, overwrite, produce, fsys, nullptr, mCounters);
    if (!result.ok)
    {
        LogWas(BundleLogLevel::Error, "terrain bake '" + id + "' refused: " + result.error);
        return result;
    }
    if (result.overwritten) LogWas(BundleLogLevel::Warning, "baked world '" + id + "' overwritten: " + result.path);
    LogWas(BundleLogLevel::Info, "baked world saved: " + result.path);
    mTerrain.SetBaked(id, hash);
    return result;
}

} // namespace CoW
