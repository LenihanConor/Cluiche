#include "SourceWriter.h"
#include "WorldAssetKinds.h"

namespace CoW {

bool IsValidSaveId(const std::string& id)
{
    if (id.empty() || id.size() > 48) return false;
    for (const char c : id)
    {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
        if (!ok) return false;
    }
    return true;
}

bool BuildSaveTargetPath(const std::string& sourceRoot, const std::string& kind, const std::string& id, std::string& outPath)
{
    namespace Kinds = CoW::HexWorldAssetBundle;
    if (sourceRoot.empty() || !IsValidSaveId(id)) return false;

    const Kinds::AssetKind* row = nullptr;
    if (kind == "weather" || kind == "ecology" || kind == "hydro") row = Kinds::FindPackKindBySystem(kind.c_str());
    else if (kind == "bake")       row = Kinds::FindKindByName("baked world");
    else if (kind == "startstate") row = Kinds::FindKindByName("ecology start state");
    else if (kind == "bundle")     row = Kinds::FindKindByName("world bundle");
    if (!row) return false;

    std::string root = sourceRoot;
    while (!root.empty() && (root.back() == '/' || root.back() == '\\')) root.pop_back();
    if (root.empty()) return false;

    outPath = root + "/" + Kinds::kGlobalPrefix + row->folder + id + row->match;
    return true;
}

} // namespace CoW
