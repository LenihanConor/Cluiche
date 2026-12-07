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

SafeSaveResult TerrainSaver::Bake(const std::string& id, bool overwrite)
{
    SafeSaveResult fail;
    if (mSourceRoot.empty())
    {
        fail.error = kMissingSourceMessage;
        return fail;
    }
    if (!mBaker.HasAcceptedWorld())
    {
        fail.error = "no world to bake: accept a world in World Generation first";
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
    SafeSaveResult result = SafeSaveProduced(mSourceRoot, "bake", id, record, overwrite, produce, fsys);
    if (result.ok) mTerrain.SetBaked(id, hash);
    return result;
}

} // namespace CoW
