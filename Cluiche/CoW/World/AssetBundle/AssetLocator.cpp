#include "AssetLocator.h"

#include <DiaObservation/Log/DiaLog.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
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
    if (!in)
    {
        DIA_LOG_WARNING("WAS", "WAS: cannot open file for reading '%s'", fullPath.c_str());
        return false;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    if (in.bad())
    {
        DIA_LOG_WARNING("WAS", "WAS: error reading file '%s'", fullPath.c_str());
        return false;
    }
    text = ss.str();
    return true;
}

bool RealAssetFileSystem::Size(const std::string& fullPath, std::uint64_t& bytes)
{
    std::error_code ec;
    const auto size = std::filesystem::file_size(fullPath, ec);
    if (ec)
    {
        DIA_LOG_WARNING("WAS", "WAS: cannot query file size '%s': %s", fullPath.c_str(), ec.message().c_str());
        return false;
    }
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
    if (ec)
    {
        DIA_LOG_WARNING("WAS", "WAS: error listing directory '%s': %s", fullFolder.c_str(), ec.message().c_str());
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
    if (!r.found)
    {
        if (mCounters) ++mCounters->misses;
        return false;
    }
    const bool ok = mFs.Read(r.path, text);
    if (!ok)
    {
        DIA_LOG_WARNING("WAS", "WAS: found '%s' but failed to read it", r.path.c_str());
        if (mCounters) ++mCounters->misses;
    }
    else
    {
        if (mCounters)
        {
            if (r.origin == AssetOrigin::Source) ++mCounters->readsSource;
            else ++mCounters->readsDeployed;
        }
    }
    return ok;
}

void AssetLocator::List(const char* relFolder, const char* extension, AssetList& out) const
{
    out.clear();
    if (mCounters) ++mCounters->lists;
    if (relFolder == nullptr) return;
    // An empty or "." folder (any spelling that normalises to nothing) names the Global root itself.
    std::string folder;
    {
        std::string probe;
        if (!Contain((std::string(relFolder) + "/x").c_str() + (*relFolder == 0 ? 1 : 0), probe)) return;
        folder = (probe == "x") ? std::string() : probe.substr(0, probe.size() - 2);   // drop the "/x" probe
    }
    const std::string ext = extension ? extension : "";

    auto collect = [&](const std::string& root, AssetOrigin origin, std::map<std::string, AssetListEntry>& into)
    {
        const std::string dir = folder.empty() ? root : root + "/" + folder;
        for (const std::string& name : mFs.List(dir))
        {
            if (name.size() <= ext.size() || name.compare(name.size() - ext.size(), ext.size(), ext) != 0) continue;
            AssetListEntry e;
            e.id = name.substr(0, name.size() - ext.size());
            e.origin = origin;
            e.path = dir + "/" + name;
            into[e.id] = std::move(e);
        }
    };

    std::map<std::string, AssetListEntry> src, dep;
    if (HasSource()) collect(mSourceRoot + "/Global", AssetOrigin::Source, src);
    collect(mWorldRoot, AssetOrigin::Deployed, dep);

    for (auto& kv : src)
    {
        auto d = dep.find(kv.first);
        if (d != dep.end())
        {
            std::uint64_t a = 0, b = 0;
            if (mFs.Size(kv.second.path, a) && mFs.Size(d->second.path, b) && a != b)
            {
                const std::string line = "WAS: '" + (folder.empty() ? std::string() : folder + "/") + kv.second.path.substr(kv.second.path.find_last_of('/') + 1) +
                    "' differs between source and deployed trees; using the source copy";
                DIA_LOG_INFO("WAS", "%s", line.c_str());
                if (mInfoSink) mInfoSink(line);
            }
            dep.erase(d);
        }
    }
    for (auto& kv : src) out.push_back(std::move(kv.second));
    for (auto& kv : dep) out.push_back(std::move(kv.second));
    std::sort(out.begin(), out.end(), [](const AssetListEntry& l, const AssetListEntry& r) { return l.id < r.id; });
}

} // namespace CoW
