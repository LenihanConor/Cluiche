#pragma once

#include <map>
#include <string>
#include <vector>
#include <DraoiHexWorldAssetBundle/CheckBundle.h>

namespace Draoi::HexWorld::AssetBundle::Testing
{
    // In-memory file source keyed by exact path string.
    class FakeBundleFileSource : public IBundleFileSource
    {
    public:
        void Add(const std::string& path, const std::string& text) { mFiles[path] = text; }

        bool Read(const std::string& path, std::string& text) override
        {
            const auto it = mFiles.find(path);
            if (it == mFiles.end()) return false;
            text = it->second;
            return true;
        }

        std::vector<std::string> List(const std::string& folder) override
        {
            std::vector<std::string> out;
            const std::string prefix = folder + "/";
            for (const auto& kv : mFiles)
                if (kv.first.compare(0, prefix.size(), prefix) == 0) out.push_back(kv.first);
            return out;
        }

    private:
        std::map<std::string, std::string> mFiles;
    };
}
