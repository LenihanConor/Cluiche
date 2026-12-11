#include "TestPaths.h"

#include <cassert>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace Dia::Testing
{
    std::filesystem::path FindRepoRootFrom(const std::filesystem::path& start)
    {
        std::error_code ec;
        std::filesystem::path dir = std::filesystem::absolute(start, ec);
        while (!dir.empty())
        {
            if (std::filesystem::exists(dir / "pipeline.toml", ec))
            {
                return dir;
            }
            const std::filesystem::path parent = dir.parent_path();
            if (parent == dir)
            {
                break;
            }
            dir = parent;
        }
        return {};
    }

    const std::filesystem::path& RepoRoot()
    {
        static const std::filesystem::path sRoot = []
        {
            char exe[MAX_PATH] = {};
            const DWORD len = GetModuleFileNameA(nullptr, exe, MAX_PATH);
            const std::filesystem::path exeDir = std::filesystem::path(std::string(exe, len)).parent_path();
            std::filesystem::path root = FindRepoRootFrom(exeDir);
            assert(!root.empty() && "pipeline.toml not found above the test exe");
            return root.empty() ? exeDir : root;
        }();
        return sRoot;
    }

    std::filesystem::path RepoPath(std::string_view relative)
    {
        return RepoRoot() / std::filesystem::path(relative);
    }

    const std::filesystem::path& TempDir()
    {
        static const std::filesystem::path sDir = []
        {
            std::error_code ec;
            std::filesystem::path p = std::filesystem::temp_directory_path(ec) /
                ("dia_tests_" + std::to_string(static_cast<unsigned long>(GetCurrentProcessId())));
            std::filesystem::create_directories(p, ec);
            return p;
        }();
        return sDir;
    }
}
