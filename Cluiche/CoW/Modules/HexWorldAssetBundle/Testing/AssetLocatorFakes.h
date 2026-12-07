#pragma once
#include <Modules/HexWorldAssetBundle/AssetLocator.h>

#include <algorithm>
#include <map>
#include <string>
#include <vector>

namespace CoW {

// In-memory IAssetFileSystem. Every Exists/Read/Size/List call is recorded in Opens() so tests can assert zero opens.
class FakeAssetFileSystem : public IAssetFileSystem
{
public:
    void AddFile(const std::string& fullPath, std::string text) { mFiles[fullPath] = std::move(text); }

    bool Exists(const std::string& fullPath) override { mOpens.push_back(fullPath); return mFiles.count(fullPath) != 0; }
    bool Read(const std::string& fullPath, std::string& text) override
    {
        mOpens.push_back(fullPath);
        auto it = mFiles.find(fullPath);
        if (it == mFiles.end()) return false;
        text = it->second;
        return true;
    }
    bool Size(const std::string& fullPath, std::uint64_t& bytes) override
    {
        mOpens.push_back(fullPath);
        auto it = mFiles.find(fullPath);
        if (it == mFiles.end()) return false;
        bytes = it->second.size();
        return true;
    }
    std::vector<std::string> List(const std::string& fullFolder) override
    {
        mOpens.push_back(fullFolder);
        std::vector<std::string> out;
        const std::string prefix = fullFolder + "/";
        for (const auto& kv : mFiles)
            if (kv.first.compare(0, prefix.size(), prefix) == 0 && kv.first.find('/', prefix.size()) == std::string::npos)
                out.push_back(kv.first.substr(prefix.size()));
        return out;
    }

    const std::vector<std::string>& Opens() const { return mOpens; }
    std::size_t OpenCount() const { return mOpens.size(); }
    std::size_t OpensUnder(const std::string& root) const
    {
        return std::count_if(mOpens.begin(), mOpens.end(), [&](const std::string& p) { return p.compare(0, root.size(), root) == 0; });
    }

private:
    std::map<std::string, std::string> mFiles;
    std::vector<std::string> mOpens;
};

} // namespace CoW
