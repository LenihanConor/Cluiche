#include "SourceWriter.h"
#include "WorldAssetKinds.h"

#include <filesystem>
#include <utility>
#include <system_error>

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

SourceWriter::SourceWriter(std::string sourceRoot, const Draoi::HexWorld::SimRunner::AtomicWriteHooks* hooks)
    : mSourceRoot(std::move(sourceRoot)), mHooks(hooks)
{
}

SaveResult SourceWriter::Check(const std::string& kind, const std::string& id, bool overwrite, CatalogueOwnership ownership) const
{
    namespace fs = std::filesystem;
    SaveResult r;
    if (mSourceRoot.empty())
    {
        r.error = kMissingSourceMessage;
        return r;
    }
    if (!IsValidSaveId(id))
    {
        r.error = "invalid id `" + id + "`: use 1 to 48 characters of a-z 0-9 _";
        return r;
    }
    std::string path;
    if (!BuildSaveTargetPath(mSourceRoot, kind, id, path))
    {
        r.error = "unknown save kind `" + kind + "`";
        return r;
    }
    r.path = path;

    if (ownership == CatalogueOwnership::HandAuthored)
    {
        r.error = "the catalogue record for `" + id + "` is hand-authored and is never overwritten";
        return r;
    }

    std::error_code ec;
    const bool existed = fs::exists(fs::path(path), ec);
    if (existed && !overwrite)
    {
        r.error = "`" + path + "` already exists (pass overwrite to replace it)";
        return r;
    }

    r.ok = true;
    r.createdNew = !existed;
    r.overwritten = existed;
    return r;
}

SaveResult SourceWriter::Prepare(const std::string& kind, const std::string& id, bool overwrite, CatalogueOwnership ownership)
{
    namespace fs = std::filesystem;
    SaveResult r = Check(kind, id, overwrite, ownership);
    if (!r.ok) return r;
    const std::string path = r.path;
    std::error_code ec;
    fs::create_directories(fs::path(path).parent_path(), ec);
    if (ec)
    {
        r.ok = false;
        r.error = "cannot create folder for `" + path + "`: " + ec.message();
        return r;
    }
    return r;
}

SaveResult SourceWriter::Write(const std::string& kind, const std::string& id, const std::string& text, bool overwrite,
                               CatalogueOwnership ownership)
{
    SaveResult r = Prepare(kind, id, overwrite, ownership);
    if (!r.ok) return r;
    const std::string path = r.path;
    r.ok = false;

    Draoi::HexWorld::SimRunner::AtomicWriteError err;
    if (!Draoi::HexWorld::SimRunner::AtomicWrite(path.c_str(), text.data(), text.size(), err, mHooks))
    {
        r.error = err.message.AsCStr();
        return r;
    }
    r.ok = true;
    return r;
}

} // namespace CoW
