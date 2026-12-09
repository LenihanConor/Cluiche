#pragma once
#include "SourceWriter.h"
#include "World/AssetBundle/Pure/CatalogueFile.h"
#include "BundleLoader.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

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

// Plain counters the save path bumps when set (mirrored into metrics by HexWorldAssetBundleMetrics, same pattern as
// AssetLocatorCounters). The pure savers carry no Dia metric dependency.
struct SaveAsCounters
{
    std::uint32_t savesWeather = 0;
    std::uint32_t savesEcology = 0;
    std::uint32_t savesHydro = 0;
    std::uint32_t savesBake = 0;
    std::uint32_t savesStartState = 0;
    std::uint32_t savesBundle = 0;
    std::uint32_t refusals = 0;            // any refused save, bake, set_default or validated-flag edit
    std::uint32_t catalogueRetries = 0;    // SafeSaveResult::retries, summed
    double lastSaveMs = 0.0;               // wall ms of the most recent SafeSave
};

// Counts one refusal (no-op for null).
void CountSaveRefusal(SaveAsCounters* counters);

// Writes one line on log channel WAS at the given level (DIA_LOG_*). The module and the savers use this one mechanism.
void LogWas(BundleLogLevel level, const std::string& text);

// "<sourceRoot>/assets.catalogue.json" (the `source` alias root holds the catalogue beside Global/).
std::string CataloguePathFor(const std::string& sourceRoot);

// Result of the read-only pre-write checks of one save (also the shape of the save preview). `error` is the exact
// refusal text the save returns (empty = the save is allowed); the other fields are filled as far as they are known.
struct SaveCheck
{
    std::string error;
    std::string path;
    bool exists = false;
    CatalogueOwnership ownership = CatalogueOwnership::NoRecord;
    bool OwnedByGame() const { return ownership == CatalogueOwnership::GameOwned; }
    int overrides = -1;                    // pack: differing values from Capture(); -1 = n/a
    int cellCount = -1;                    // bake / startstate; -1 = n/a
    std::vector<std::string> parts;        // bundle: parts it would include
    std::vector<std::string> unsaved;      // bundle: parts with unsaved changes
};

// The catalogue and file refusals every save shares, with no side effects: nothing is written, no folder is
// created, the catalogue is only read. SafeSaveProduced runs it first, so a save and its preview give identical text.
SaveCheck PreflightSave(const std::string& sourceRoot, const std::string& kind, const std::string& id,
                        const std::string& recordId, bool overwrite, ICatalogueFileSystem& fs = RealCatalogueFileSystem());

// Asset file first, then the catalogue (fresh read, upsert, stat check, replace; one retry on change).
// A catalogue failure removes a newly created asset file; an overwritten one is left.
SafeSaveResult SafeSave(const std::string& sourceRoot, const std::string& kind, const std::string& id,
                        const std::string& assetText, const CatalogueRecordSpec& record, bool overwrite,
                        ICatalogueFileSystem& fs = RealCatalogueFileSystem(), SaveAsCounters* counters = nullptr);

// Same ordering, retry and rollback as SafeSave, but the asset file is written by `produce` (for a
// writer that owns its file, e.g. the terrain baker). SourceWriter::Prepare runs first, so the refusals
// are identical. `produce` may fill record fields that depend on the written file (e.g. terrainHash).
using AssetProducer = std::function<bool(const std::string& absolutePath, CatalogueRecordSpec& record, std::string& error)>;
SafeSaveResult SafeSaveProduced(const std::string& sourceRoot, const std::string& kind, const std::string& id,
                                CatalogueRecordSpec record, bool overwrite, const AssetProducer& produce,
                                ICatalogueFileSystem& fs = RealCatalogueFileSystem(), const std::string* assetText = nullptr,
                                SaveAsCounters* counters = nullptr);

// Catalogue-only read-modify-write with the same freshness, stat check, one retry and atomic replace as SafeSave.
// `edit` mutates the freshly read catalogue; returning false aborts with `error` and nothing is written. A missing
// catalogue file fails ("cannot edit"), it is never created here. The edit runs again on a retry.
using CatalogueEditFn = std::function<bool(CatalogueFile& catalogue, std::string& error)>;
struct CatalogueEditResult
{
    bool ok = false;
    std::string error;
    int retries = 0;
};
CatalogueEditResult SafeCatalogueEdit(const std::string& sourceRoot, const CatalogueEditFn& edit,
                                      ICatalogueFileSystem& fs = RealCatalogueFileSystem(), SaveAsCounters* counters = nullptr);

} // namespace CoW
