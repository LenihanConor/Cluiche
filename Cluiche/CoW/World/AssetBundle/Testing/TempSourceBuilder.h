#pragma once

#include <TestPaths.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

namespace CoW::Testing {

// Creates a temp `source` tree with Global/ and a copy of the real assets.catalogue.json.
// The temp directory is cleaned up in the destructor.
class TempSourceBuilder
{
public:
    explicit TempSourceBuilder(const char* name = "SaveAsSourceTree")
    {
        mRoot = Dia::Testing::TempDir() / ("CoWSaveAs_" + std::string(name));
        std::error_code ec;
        std::filesystem::remove_all(mRoot, ec);
        std::filesystem::create_directories(mRoot / "Global");

        // Copy the real catalogue into the temp Global folder
        const std::string cataloguePath = Dia::Testing::RepoPath("Cluiche/Assets/CoW/assets.catalogue.json").generic_string();
        std::ifstream src(cataloguePath, std::ios::binary);
        const std::string destPath = (mRoot / "Global" / "assets.catalogue.json").generic_string();
        std::ofstream dst(destPath, std::ios::binary);
        dst << src.rdbuf();
    }

    ~TempSourceBuilder()
    {
        std::error_code ec;
        std::filesystem::remove_all(mRoot, ec);
    }

    TempSourceBuilder(const TempSourceBuilder&) = delete;
    TempSourceBuilder& operator=(const TempSourceBuilder&) = delete;

    // Full path of the source root (/  separators)
    std::string SourceRoot() const { return mRoot.generic_string(); }

    // Full path of <root>/<relPath> (/  separators); relPath may be empty
    std::string Path(const char* relPath = "") const
    {
        return (relPath && relPath[0]) ? (mRoot / relPath).generic_string() : mRoot.generic_string();
    }

private:
    std::filesystem::path mRoot;
};

} // namespace CoW::Testing
