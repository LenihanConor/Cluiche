#pragma once
// In-memory scenario folder for the loader tests.
#include <Shared/Scenarios/ScenarioLoader.h>

#include <algorithm>
#include <map>
#include <string>

namespace CoW {
namespace Scenarios {
namespace Testing {

class FakeFolderSource : public IFolderSource
{
public:
    void Add(const std::string& fileName, const std::string& contents) { mFiles[fileName] = contents; }
    void AddUnreadable(const std::string& fileName) { mUnreadable[fileName] = true; }

    std::vector<std::string> ListFiles() const override
    {
        std::vector<std::string> names;
        for (const auto& kv : mFiles) { names.push_back(kv.first); }
        for (const auto& kv : mUnreadable) { names.push_back(kv.first); }
        std::sort(names.begin(), names.end());
        return names;
    }
    bool Read(const std::string& fileName, std::string& contents) const override
    {
        if (mUnreadable.count(fileName) != 0) { return false; }
        auto it = mFiles.find(fileName);
        if (it == mFiles.end()) { return false; }
        contents = it->second;
        return true;
    }

private:
    std::map<std::string, std::string> mFiles;
    std::map<std::string, bool>        mUnreadable;
};

} // namespace Testing
} // namespace Scenarios
} // namespace CoW
