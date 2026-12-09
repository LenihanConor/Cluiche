#pragma once
#include <DraoiHexWorldSimRunner/AtomicWrite.h>

#include <string>

namespace CoW {

// Save ids: 1-48 chars of a-z 0-9 _ only.
bool IsValidSaveId(const std::string& id);

// Builds "<sourceRoot>/Global/<folder>/<id><ext>" from WorldAssetKinds.
// kind: "weather" | "ecology" | "hydro" | "bake" | "startstate" | "bundle".
// Returns false (outPath untouched) for an invalid id, unknown kind or empty root.
bool BuildSaveTargetPath(const std::string& sourceRoot, const std::string& kind, const std::string& id, std::string& outPath);

// What the catalogue says about the record for an id (supplied by the caller; CatalogueFile arrives later).
enum class CatalogueOwnership
{
    NoRecord,      // no record for this id
    GameOwned,     // record has author "game"
    HandAuthored   // record exists with no author: never overwritten
};

struct SaveResult
{
    bool ok = false;
    std::string error;
    std::string path;        // target path (set once resolved)
    bool createdNew = false; // file did not exist before
    bool overwritten = false;
};

inline constexpr const char* kMissingSourceMessage = "saving needs a dev launch (`dia launch`): the `source` alias is missing";

// Writes world asset files under <source>/Global/. Every refusal writes nothing.
class SourceWriter
{
public:
    // sourceRoot empty = `source` alias missing. hooks (test-only failure injection) must outlive the writer.
    explicit SourceWriter(std::string sourceRoot, const Draoi::HexWorld::SimRunner::AtomicWriteHooks* hooks = nullptr);

    bool HasSource() const { return !mSourceRoot.empty(); }

    // Every refusal of Write (source, id, kind, ownership, existing file) with no side effects: creates no folder
    // and writes no file. ok = Prepare/Write would be allowed; path/createdNew/overwritten are set. Single source of
    // the refusal text, shared with the read-only save preview.
    SaveResult Check(const std::string& kind, const std::string& id, bool overwrite, CatalogueOwnership ownership) const;

    // Every pre-write check of Write (source, id, kind, ownership, existing file) plus folder creation.
    // ok = the caller may write `path`; createdNew/overwritten are set. Writes no file.
    SaveResult Prepare(const std::string& kind, const std::string& id, bool overwrite, CatalogueOwnership ownership);

    SaveResult Write(const std::string& kind, const std::string& id, const std::string& text, bool overwrite,
                     CatalogueOwnership ownership);

private:
    std::string mSourceRoot;
    const Draoi::HexWorld::SimRunner::AtomicWriteHooks* mHooks;
};

} // namespace CoW
