#pragma once
#include <DraoiHexWorldAssetBundle/CheckBundle.h>

#include <string>
#include <vector>

namespace CoW {

// Real file-system source for bundle parts, rooted at the CoW asset folder. Paths in and out are root-relative with
// forward slashes. List returns regular files directly inside the folder, sorted.
class RealBundleFileSource : public Draoi::HexWorld::AssetBundle::IBundleFileSource
{
public:
    explicit RealBundleFileSource(std::string root = "Cluiche/Assets/CoW") : mRoot(std::move(root)) {}
    bool Read(const std::string& path, std::string& text) override;
    std::vector<std::string> List(const std::string& folder) override;

private:
    std::string mRoot;
};

} // namespace CoW
