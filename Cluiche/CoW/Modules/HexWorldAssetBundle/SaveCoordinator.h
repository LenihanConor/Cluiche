#pragma once
#include "SourceWriter.h"
#include "Pure/CatalogueFile.h"

#include <cstdint>
#include <string>

namespace CoW {

// Size and modified time of the catalogue file; used to detect a concurrent change.
struct CatalogueStamp
{
    bool exists = false;
    std::uintmax_t size = 0;
    std::int64_t modified = 0;
    bool operator==(const CatalogueStamp& o) const { return exists == o.exists && size == o.size && modified == o.modified; }
};

// File-system seam for the catalogue and for removing a newly created asset file.
class ICatalogueFileSystem
{
public:
    virtual ~ICatalogueFileSystem() = default;
    // A missing file reads as exists == false and empty text (returns true).
    virtual bool Read(const std::string& path, std::string& outText, CatalogueStamp& outStamp) = 0;
    virtual CatalogueStamp Stat(const std::string& path) = 0;
    // Replaces the file via temp file + rename.
    virtual bool Replace(const std::string& path, const std::string& text, std::string& outError) = 0;
    virtual bool Remove(const std::string& path) = 0;
};

// Real implementation (std::filesystem + AtomicWrite).
ICatalogueFileSystem& RealCatalogueFileSystem();

inline constexpr const char* kCatalogueChangedMessage = "the catalogue changed while saving";

struct SafeSaveResult
{
    bool ok = false;
    std::string error;
    std::string path;
    int retries = 0;
    bool createdNew = false;
    bool overwritten = false;
};

// "<sourceRoot>/assets.catalogue.json" (the `source` alias root holds the catalogue beside Global/).
std::string CataloguePathFor(const std::string& sourceRoot);

// Asset file first, then the catalogue (fresh read, upsert, stat check, replace; one retry on change).
// A catalogue failure removes a newly created asset file; an overwritten one is left.
SafeSaveResult SafeSave(const std::string& sourceRoot, const std::string& kind, const std::string& id,
                        const std::string& assetText, const CatalogueRecordSpec& record, bool overwrite,
                        ICatalogueFileSystem& fs = RealCatalogueFileSystem());

} // namespace CoW
