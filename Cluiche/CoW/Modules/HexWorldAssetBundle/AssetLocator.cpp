#include "AssetLocator.h"

#include <DiaObservation/Log/DiaLog.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace CoW {

bool RealAssetFileSystem::Exists(const std::string& fullPath)
{
    std::error_code ec;
    return std::filesystem::is_regular_file(fullPath, ec);
}

bool RealAssetFileSystem::Read(const std::string& fullPath, std::string& text)
{
    std::ifstream in(fullPath, std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    text = ss.str();
    return true;
}

bool RealAssetFileSystem::Size(const std::string& fullPath, std::uint64_t& bytes)
{
    std::error_code ec;
    const auto size = std::filesystem::file_size(fullPath, ec);
    if (ec) return false;
    bytes = size;
    return true;
}

std::vector<std::string> RealAssetFileSystem::List(const std::string& fullFolder)
{
    std::vector<std::string> out;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(fullFolder, ec), end; !ec && it != end; it.increment(ec))
    {
        if (it->is_regular_file(ec)) out.push_back(it->path().filename().string());
    }
    std::sort(out.begin(), out.end());
    return out;
}

AssetLocator::AssetLocator(IAssetFileSystem& fs, std::string sourceRoot, std::string worldRoot)
    : mFs(fs), mSourceRoot(std::move(sourceRoot)), mWorldRoot(std::move(worldRoot))
{
}

bool AssetLocator::NormaliseRelPath(const char* relPath, std::string& normalised)
{
    if (relPath == nullptr || *relPath == '\0') return false;
    std::string p(relPath);
    std::replace(p.begin(), p.end(), '\\', '/');
    if (p.front() == '/') return false;                                      // leading separator, UNC, "\?\"
    if (p.size() >= 2 && p[1] == ':') return false;                          // drive letter
    if (p.back() == '/') return false;                                       // folder, not a file

    std::string out;
    std::size_t start = 0;
    while (start <= p.size())
    {
        std::size_t end = p.find('/', start);
        if (end == std::string::npos) end = p.size();
        const std::string seg = p.substr(start, end - start);
        if (seg == "..") return false;
        if (!seg.empty() && seg != ".")                                      // "." and doubled separators dropped
        {
            if (!out.empty()) out += '/';
            out += seg;
        }
        start = end + 1;
    }
    if (out.empty()) return false;
    normalised = std::move(out);
    return true;
}

bool AssetLocator::IsContainedRelPath(const char* relPath)
{
    std::string unused;
    return NormaliseRelPath(relPath, unused);
}

bool AssetLocator::Contain(const char* relPath, std::string& normalised) const
{
    if (NormaliseRelPath(relPath, normalised)) return true;
    DIA_LOG_WARNING("WAS", "WAS: asset path rejected by containment: '%s'", relPath ? relPath : "(null)");
    return false;
}

ResolvedPath AssetLocator::Resolve(const char* relPath) const
{
    ResolvedPath out;
    std::string rel;
    if (!Contain(relPath, rel)) return out;
    if (HasSource())
    {
        std::string full = mSourceRoot + "/Global/" + rel;
        if (mFs.Exists(full))
        {
            out.path = std::move(full);
            out.origin = AssetOrigin::Source;
            out.found = true;
            return out;
        }
    }
    std::string full = mWorldRoot + "/" + rel;
    if (mFs.Exists(full))
    {
        out.path = std::move(full);
        out.origin = AssetOrigin::Deployed;
        out.found = true;
    }
    return out;
}

bool AssetLocator::Read(const char* relPath, std::string& text) const
{
    const ResolvedPath r = Resolve(relPath);
    return r.found && mFs.Read(r.path, text);
}

} // namespace CoW
