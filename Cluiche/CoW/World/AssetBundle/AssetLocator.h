#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace CoW {

// File-system seam for AssetLocator. Paths are full (root + relative), forward slashes. Tests use
// FakeAssetFileSystem (Testing/AssetLocatorFakes.h), which records every call.
class IAssetFileSystem
{
public:
    virtual ~IAssetFileSystem() = default;
    virtual bool Exists(const std::string& fullPath) = 0;
    virtual bool Read(const std::string& fullPath, std::string& text) = 0;
    virtual bool Size(const std::string& fullPath, std::uint64_t& bytes) = 0;
    // Regular file names (not paths) directly inside the folder, sorted.
    virtual std::vector<std::string> List(const std::string& fullFolder) = 0;
};

// Production implementation over std::filesystem.
class RealAssetFileSystem : public IAssetFileSystem
{
public:
    bool Exists(const std::string& fullPath) override;
    bool Read(const std::string& fullPath, std::string& text) override;
    bool Size(const std::string& fullPath, std::uint64_t& bytes) override;
    std::vector<std::string> List(const std::string& fullFolder) override;
};

// Plain counters the locator bumps when set (mirrored into metrics by HexWorldAssetBundleMetrics).
struct AssetLocatorCounters
{
    std::uint32_t readsSource = 0;
    std::uint32_t readsDeployed = 0;
    std::uint32_t lists = 0;
    std::uint32_t misses = 0;
};

enum class AssetOrigin { Source, Deployed };

struct ResolvedPath
{
    std::string path;                         // full path (root + "/Global/"-or-"/" + relative); empty when not found
    AssetOrigin origin = AssetOrigin::Deployed;
    bool found = false;
};

struct AssetListEntry
{
    std::string id;                           // file name minus the listed extension
    AssetOrigin origin = AssetOrigin::Deployed;
    std::string path;                         // full path of the winning copy
};
using AssetList = std::vector<AssetListEntry>;

// Resolves world asset paths (relative to Global/) across an optional dev `source` root and the required
// deployed `world` root. Every entry point first runs the containment check; a rejected path opens nothing.
// Resolve / Read / List (deploy-and-aliases rows 4-5) are added below the containment section.
class AssetLocator
{
public:
    // sourceRoot may be empty (no dev tree). worldRoot is required. The fs must outlive the locator.
    AssetLocator(IAssetFileSystem& fs, std::string sourceRoot, std::string worldRoot);

    bool HasSource() const { return !mSourceRoot.empty(); }
    const std::string& SourceRoot() const { return mSourceRoot; }
    const std::string& WorldRoot() const { return mWorldRoot; }

    // Containment. NormaliseRelPath turns a Global/-relative path into its canonical form (forward slashes,
    // "." segments and doubled separators dropped) and returns false, writing nothing, when it is unsafe or
    // not a file path: empty, a ".." segment, a drive letter ("C:"), a leading separator (covers UNC and
    // "\?\"), or a trailing separator (names a folder, not a file). Does not touch the file system.
    static bool NormaliseRelPath(const char* relPath, std::string& normalised);
    static bool IsContainedRelPath(const char* relPath);

    // Dev launch (source present): <source>/Global/<rel> first, then <world>/<rel>. Without a source root only the
    // world tree is touched. A path rejected by containment is not found and opens nothing.
    ResolvedPath Resolve(const char* relPath) const;
    bool Exists(const char* relPath) const { return Resolve(relPath).found; }
    bool Read(const char* relPath, std::string& text) const;

    // Union of <source>/Global/<relFolder> and <world>/<relFolder> by id (file name minus extension; the file
    // name must end with `extension` and leave a non-empty id). Source wins (origin Source); sorted by id.
    // Replaces `out`. When both trees hold the same file with different byte sizes, one Info line on channel
    // WAS says the source copy is used (also passed to the info sink, if set).
    void List(const char* relFolder, const char* extension, AssetList& out) const;

    // Optional; must outlive the locator. Read hit counts by origin, Read miss counts a miss, List counts a list.
    void SetCounters(AssetLocatorCounters* counters) { mCounters = counters; }

    // Test hook: receives every Info line this locator emits (in addition to DIA_LOG_INFO).
    void SetInfoSink(std::function<void(const std::string&)> sink) { mInfoSink = std::move(sink); }

private:
    // Normalises; on rejection logs a Warning on channel WAS and returns false.
    bool Contain(const char* relPath, std::string& normalised) const;

    IAssetFileSystem& mFs;
    std::string mSourceRoot;
    std::string mWorldRoot;
    std::function<void(const std::string&)> mInfoSink;
    AssetLocatorCounters* mCounters = nullptr;
};

} // namespace CoW
