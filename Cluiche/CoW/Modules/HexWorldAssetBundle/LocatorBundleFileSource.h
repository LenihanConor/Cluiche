#pragma once
#include <DraoiHexWorldAssetBundle/CheckBundle.h>

#include <Modules/HexWorldAssetBundle/AssetLocator.h>

#include <string>
#include <vector>

namespace CoW {

// Bundle file source over the AssetLocator. Paths in and out are root-relative with forward slashes; a leading
// "Global/" is stripped before the locator is asked (the locator's paths are relative to Global/). List returns
// regular files directly inside the folder as `folder + "/" + file name`, sorted, from the union of the source and
// deployed trees (same shape as the old real file source). With no locator every read fails and every list is empty.
class LocatorBundleFileSource : public Draoi::HexWorld::AssetBundle::IBundleFileSource
{
public:
    LocatorBundleFileSource() = default;
    explicit LocatorBundleFileSource(AssetLocator* locator) : mLocator(locator) {}

    // Not owned. The module clears it before it destroys the locator.
    void SetLocator(AssetLocator* locator) { mLocator = locator; }

    bool Read(const std::string& path, std::string& text) override;
    std::vector<std::string> List(const std::string& folder) override;

private:
    AssetLocator* mLocator = nullptr;
};

} // namespace CoW
