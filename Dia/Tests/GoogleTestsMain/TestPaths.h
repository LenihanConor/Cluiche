#pragma once

#include <filesystem>
#include <string_view>

// Test-only repo path helpers, shared by every per-layer test exe (GoogleTestsMain).
// Std types are fine here: this is test support, not a Dia public API.
namespace Dia::Testing
{
    // Repo root: the first ancestor of the running exe's folder that contains pipeline.toml.
    // Asserts (and returns the exe folder) if none is found.
    const std::filesystem::path& RepoRoot();

    // RepoRoot() / relative. Used for every committed fixture, golden or contract.
    std::filesystem::path RepoPath(std::string_view relative);

    // Per-process scratch root: <system temp>/dia_tests_<pid>. Sharded exes run in parallel, so tests that
    // write fixed-name scratch files must use this, never std::filesystem::temp_directory_path() directly.
    // Created on first use; each test still removes what it writes.
    const std::filesystem::path& TempDir();

    // Pure helper behind RepoRoot(): walks up from `start` looking for pipeline.toml.
    // Returns an empty path when there is none.
    std::filesystem::path FindRepoRootFrom(const std::filesystem::path& start);
}
