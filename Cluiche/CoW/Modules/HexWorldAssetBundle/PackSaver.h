#pragma once
#include <Modules/HexWorldAssetBundle/PackManager.h>
#include <Modules/HexWorldAssetBundle/SaveCoordinator.h>

#include <string>

namespace CoW {

// pack.save_as for weather, ecology and hydro. Plain class: no bus, no module. The participant's Capture()
// (ParameterFile::ToJson(Diff): envelope + basedOn + only differing values) is written with SerialiseStable
// through SafeSave (asset first, then catalogue). displayName lives on the catalogue record only.
class PackSaver
{
public:
    // sourceRoot empty = the `source` alias is missing (every save then fails with kMissingSourceMessage).
    // fs null = the real catalogue file system.
    PackSaver(PackManager& packs, const PackManagerSeams& seams, std::string sourceRoot, ICatalogueFileSystem* fs = nullptr);

    // Read-only: every refusal Save would give (same text), plus path / exists / ownership and the override count.
    SaveCheck Check(PackKind kind, const std::string& id, bool overwrite) const;

    SafeSaveResult Save(PackKind kind, const std::string& id, const std::string& displayName, bool overwrite);

private:
    void Log(BundleLogLevel level, const std::string& text) const;

    PackManager& mPacks;
    PackManagerSeams mSeams;
    std::string mSourceRoot;
    ICatalogueFileSystem* mFs;
};

} // namespace CoW
