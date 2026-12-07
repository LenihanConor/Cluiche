#include "SaveCoordinator.h"

#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Profile/DiaProfile.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <system_error>

namespace CoW {

namespace {

namespace fs = std::filesystem;

class RealFs : public ICatalogueFileSystem
{
public:
    CatalogueStamp Stat(const std::string& path) override
    {
        CatalogueStamp s;
        std::error_code ec;
        const fs::path p(path);
        if (!fs::is_regular_file(p, ec)) return s;
        s.exists = true;
        s.size = fs::file_size(p, ec);
        const auto t = fs::last_write_time(p, ec);
        s.modified = static_cast<std::int64_t>(t.time_since_epoch().count());
        return s;
    }

    bool Read(const std::string& path, std::string& outText, CatalogueStamp& outStamp) override
    {
        outStamp = Stat(path);
        outText.clear();
        if (!outStamp.exists) return true;
        std::ifstream f(path, std::ios::binary);
        if (!f) return false;
        std::stringstream ss;
        ss << f.rdbuf();
        outText = ss.str();
        return true;
    }

    bool Replace(const std::string& path, const std::string& text, std::string& outError) override
    {
        Draoi::HexWorld::SimRunner::AtomicWriteError err;
        if (!Draoi::HexWorld::SimRunner::AtomicWrite(path.c_str(), text.data(), text.size(), err))
        {
            outError = err.message.AsCStr();
            return false;
        }
        return true;
    }

    bool Remove(const std::string& path) override
    {
        std::error_code ec;
        fs::remove(fs::path(path), ec);
        return !ec;
    }
};

bool LoadCatalogue(ICatalogueFileSystem& fsys, const std::string& path, CatalogueFile& file, CatalogueStamp& stamp, std::string& error)
{
    std::string text;
    if (!fsys.Read(path, text, stamp))
    {
        error = "cannot read the catalogue `" + path + "`";
        return false;
    }
    if (stamp.exists && !file.Parse(text, &error))
    {
        error = "the catalogue `" + path + "` is not valid: " + error;
        return false;
    }
    return true;
}

void CountSaveKind(SaveAsCounters& c, const std::string& kind)
{
    if (kind == "weather") ++c.savesWeather;
    else if (kind == "ecology") ++c.savesEcology;
    else if (kind == "hydro") ++c.savesHydro;
    else if (kind == "bake") ++c.savesBake;
    else if (kind == "startstate") ++c.savesStartState;
    else if (kind == "bundle") ++c.savesBundle;
}

SafeSaveResult SafeSaveProducedImpl(const std::string& sourceRoot, const std::string& kind, const std::string& id,
                                    CatalogueRecordSpec record, bool overwrite, const AssetProducer& produce,
                                    ICatalogueFileSystem& fsys, const std::string* assetText);

} // namespace

void CountSaveRefusal(SaveAsCounters* counters)
{
    if (counters) ++counters->refusals;
}

void LogWas(BundleLogLevel level, const std::string& text)
{
    switch (level)
    {
    case BundleLogLevel::Info:    DIA_LOG_INFO("WAS", "WAS: %s", text.c_str()); break;
    case BundleLogLevel::Warning: DIA_LOG_WARNING("WAS", "WAS: %s", text.c_str()); break;
    case BundleLogLevel::Error:   DIA_LOG_ERROR("WAS", "WAS: %s", text.c_str()); break;
    }
}

ICatalogueFileSystem& RealCatalogueFileSystem()
{
    static RealFs sFs;
    return sFs;
}

std::string CataloguePathFor(const std::string& sourceRoot)
{
    std::string root = sourceRoot;
    while (!root.empty() && (root.back() == '/' || root.back() == '\\')) root.pop_back();
    return root + "/assets.catalogue.json";
}

SaveCheck PreflightSave(const std::string& sourceRoot, const std::string& kind, const std::string& id,
                        const std::string& recordId, bool overwrite, ICatalogueFileSystem& fsys)
{
    SaveCheck out;
    BuildSaveTargetPath(sourceRoot, kind, id, out.path);
    std::error_code ec;
    if (!out.path.empty()) out.exists = fs::exists(fs::path(out.path), ec);

    // Fresh read, to decide ownership.
    CatalogueFile file;
    CatalogueStamp stamp;
    std::string error;
    if (!sourceRoot.empty() && !LoadCatalogue(fsys, CataloguePathFor(sourceRoot), file, stamp, error))
    {
        out.error = error;
        return out;
    }
    const std::string invalid = file.Validate(recordId);
    if (!invalid.empty())
    {
        out.error = invalid;
        return out;
    }
    out.ownership = file.Ownership(recordId);
    if (out.ownership == CatalogueOwnership::HandAuthored)
    {
        out.error = "the catalogue record `" + recordId + "` is hand-authored and is never overwritten";
        return out;
    }
    const SaveResult w = SourceWriter(sourceRoot).Check(kind, id, overwrite, out.ownership);
    if (!w.ok) out.error = w.error;
    return out;
}

SafeSaveResult SafeSave(const std::string& sourceRoot, const std::string& kind, const std::string& id,
                        const std::string& assetText, const CatalogueRecordSpec& record, bool overwrite,
                        ICatalogueFileSystem& fsys, SaveAsCounters* counters)
{
    return SafeSaveProduced(sourceRoot, kind, id, record, overwrite, AssetProducer(), fsys, &assetText, counters);
}

SafeSaveResult SafeSaveProduced(const std::string& sourceRoot, const std::string& kind, const std::string& id,
                                CatalogueRecordSpec record, bool overwrite, const AssetProducer& produce,
                                ICatalogueFileSystem& fsys, const std::string* assetText, SaveAsCounters* counters)
{
    const auto start = std::chrono::steady_clock::now();
    SafeSaveResult out = SafeSaveProducedImpl(sourceRoot, kind, id, record, overwrite, produce, fsys, assetText);
    if (counters)
    {
        counters->lastSaveMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        counters->catalogueRetries += static_cast<std::uint32_t>(out.retries);
        if (out.ok) CountSaveKind(*counters, kind);
        else ++counters->refusals;
    }
    return out;
}

namespace {
SafeSaveResult SafeSaveProducedImpl(const std::string& sourceRoot, const std::string& kind, const std::string& id,
                                    CatalogueRecordSpec record, bool overwrite, const AssetProducer& produce,
                                    ICatalogueFileSystem& fsys, const std::string* assetText)
{
    SafeSaveResult out;
    SourceWriter writer(sourceRoot);
    const std::string cataloguePath = CataloguePathFor(sourceRoot);
    std::string error;
    CatalogueStamp stamp;

    const SaveCheck pre = PreflightSave(sourceRoot, kind, id, record.id, overwrite, fsys);
    if (pre.ownership != CatalogueOwnership::HandAuthored) out.path = pre.path;
    if (!pre.error.empty())
    {
        out.error = pre.error;
        return out;
    }
    SaveResult w;
    // Original bytes of an existing asset file, kept so a failed save can put them back.
    std::string oldBytes;
    bool haveOld = false;
    auto restoreOld = [&]() -> std::string {
        if (!haveOld) return std::string();
        Draoi::HexWorld::SimRunner::AtomicWriteError err;
        if (Draoi::HexWorld::SimRunner::AtomicWrite(out.path.c_str(), oldBytes.data(), oldBytes.size(), err)) return std::string();
        const std::string msg = std::string("the old asset file could not be restored: ") + err.message.AsCStr();
        LogWas(BundleLogLevel::Error, msg + " (" + out.path + ")");
        return msg;
    };
    {
        DIA_PROFILE_SCOPE("SaveCoordinator::AssetWrite", ::Dia::Observation::Profile::Category::kNone);
        // Back up before the writer runs: Write overwrites, and a producer writes in place.
        {
            std::error_code ec;
            const std::string target = pre.path;
            if (overwrite && !target.empty() && fs::is_regular_file(fs::path(target), ec))
            {
                std::ifstream f(target, std::ios::binary);
                if (!f)
                {
                    LogWas(BundleLogLevel::Warning, "cannot backup old asset file `" + target + "` before overwrite");
                }
                else
                {
                    std::stringstream ss;
                    ss << f.rdbuf();
                    oldBytes = ss.str();
                    haveOld = true;
                }
            }
        }
        if (assetText) w = writer.Write(kind, id, *assetText, overwrite, pre.ownership);
        else           w = writer.Prepare(kind, id, overwrite, pre.ownership);
        out.path = w.path;
        if (!w.ok)
        {
            out.error = w.error;
            return out;
        }
        out.createdNew = w.createdNew;
        out.overwritten = w.overwritten;
        if (!out.overwritten) haveOld = false;
        if (!assetText)
        {
            std::string produceError;
            if (!produce || !produce(out.path, record, produceError))
            {
                if (out.createdNew) fsys.Remove(out.path);
                out.error = produceError.empty() ? "the asset file could not be written" : produceError;
                const std::string restoreError = restoreOld();
                if (!restoreError.empty()) out.error += " (" + restoreError + ")";
                return out;
            }
        }
    }

    auto failCatalogue = [&](const std::string& why) {
        if (out.createdNew) fsys.Remove(out.path);
        out.ok = false;
        const bool exact = (why == kCatalogueChangedMessage);
        out.error = (out.createdNew || exact) ? why : why + " (the asset file was written but its catalogue record was not updated)";
        const std::string restoreError = restoreOld();
        if (!restoreError.empty()) out.error += " (" + restoreError + ")";
        else if (haveOld && !exact) out.error = why + " (the old asset file was restored; its catalogue record was not updated)";
        return out;
    };

    DIA_PROFILE_SCOPE("SaveCoordinator::CatalogueUpdate", ::Dia::Observation::Profile::Category::kNone);
    for (int attempt = 0; attempt < 2; ++attempt)
    {
        // Fresh read immediately before the catalogue write.
        CatalogueFile current;
        if (!LoadCatalogue(fsys, cataloguePath, current, stamp, error)) return failCatalogue(error);
        if (!current.Upsert(record, &error)) return failCatalogue(error);
        const std::string text = current.Write();

        if (!(fsys.Stat(cataloguePath) == stamp))
        {
            if (attempt == 0) { ++out.retries; continue; }
            return failCatalogue(kCatalogueChangedMessage);
        }
        if (!fsys.Replace(cataloguePath, text, error)) return failCatalogue(error);
        out.ok = true;
        return out;
    }
    return failCatalogue(kCatalogueChangedMessage);
}

} // namespace

namespace {
CatalogueEditResult SafeCatalogueEditImpl(const std::string& sourceRoot, const CatalogueEditFn& edit, ICatalogueFileSystem& fsys)
{
    DIA_PROFILE_SCOPE("SaveCoordinator::CatalogueEdit", ::Dia::Observation::Profile::Category::kNone);
    CatalogueEditResult out;
    if (sourceRoot.empty())
    {
        out.error = kMissingSourceMessage;
        return out;
    }
    const std::string cataloguePath = CataloguePathFor(sourceRoot);
    for (int attempt = 0; attempt < 2; ++attempt)
    {
        CatalogueFile current;
        CatalogueStamp stamp;
        std::string error;
        if (!LoadCatalogue(fsys, cataloguePath, current, stamp, error))
        {
            out.error = error;
            return out;
        }
        if (!stamp.exists)
        {
            out.error = "the catalogue `" + cataloguePath + "` does not exist";
            return out;
        }
        if (!edit(current, error))
        {
            out.error = error;
            return out;
        }
        const std::string text = current.Write();
        if (!(fsys.Stat(cataloguePath) == stamp))
        {
            if (attempt == 0) { ++out.retries; continue; }
            out.error = kCatalogueChangedMessage;
            return out;
        }
        if (!fsys.Replace(cataloguePath, text, error))
        {
            out.error = error;
            return out;
        }
        out.ok = true;
        return out;
    }
    out.error = kCatalogueChangedMessage;
    return out;
}
} // namespace

CatalogueEditResult SafeCatalogueEdit(const std::string& sourceRoot, const CatalogueEditFn& edit, ICatalogueFileSystem& fsys,
                                      SaveAsCounters* counters)
{
    CatalogueEditResult out = SafeCatalogueEditImpl(sourceRoot, edit, fsys);
    if (counters)
    {
        counters->catalogueRetries += static_cast<std::uint32_t>(out.retries);
        if (!out.ok) ++counters->refusals;
    }
    return out;
}

} // namespace CoW
