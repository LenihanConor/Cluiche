#pragma once
#include <Modules/HexWorldAssetBundle/StartStateManager.h>
#include <Modules/HexWorldAssetBundle/SessionHint.h>

#include <map>
#include <string>

namespace CoW::Testing {

struct FakeTerrainInfo : ITerrainInfo
{
    bool baked = true;
    std::string hash;
    uint32_t revision = 7;
    bool IsBaked() const override { return baked; }
    std::string ContentHash() const override { return hash; }
    uint32_t WorldRevision() const override { return revision; }
};

// In-memory session file system that records removals.
struct FakeSessionFiles : ISessionFiles
{
    std::map<std::string, std::string> files;
    std::vector<std::string> removed;
    bool failWrite = false;

    bool Read(const std::string& path, std::string& text) override
    {
        const auto it = files.find(path);
        if (it == files.end()) return false;
        text = it->second;
        return true;
    }
    bool Write(const std::string& path, const std::string& text) override
    {
        if (failWrite) return false;
        files[path] = text;
        return true;
    }
    bool Remove(const std::string& path) override
    {
        removed.push_back(path);
        return files.erase(path) > 0;
    }
};

} // namespace CoW::Testing
