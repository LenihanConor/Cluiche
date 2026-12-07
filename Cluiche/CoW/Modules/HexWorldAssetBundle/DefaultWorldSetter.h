#pragma once
#include <DraoiHexWorldAssetBundle/CheckBundle.h>
#include <Modules/HexWorldAssetBundle/SaveCoordinator.h>

#include <string>

namespace CoW {

struct SetDefaultResult
{
    bool ok = false;
    std::string error;
    std::string path;   // the cow.diagame that was written
};

// bundle.set_default. Plain class: no bus, no module. Sets `config.default_world` in `<source>/cow.diagame` by
// minimal text edit (DiagameEditor) and writes it atomically. Refuses a missing `source` alias, an unknown bundle,
// and a bundle whose baked terrain record has `"validated": false`. Never loads the bundle.
class DefaultWorldSetter
{
public:
    // sourceRoot empty = the `source` alias is missing. fs null = the real file system.
    DefaultWorldSetter(Draoi::HexWorld::AssetBundle::IBundleFileSource& files, std::string sourceRoot,
                       ICatalogueFileSystem* fs = nullptr);

    SetDefaultResult SetDefault(const std::string& bundleId);

private:
    Draoi::HexWorld::AssetBundle::IBundleFileSource& mFiles;
    std::string mSourceRoot;
    ICatalogueFileSystem* mFs;
};

} // namespace CoW
