#include "DefaultWorldSetter.h"

#include <Modules/HexWorldAssetBundle/BakedWorlds.h>
#include <Modules/HexWorldAssetBundle/Pure/CatalogueFile.h>
#include <Modules/HexWorldAssetBundle/Pure/DiagameEditor.h>
#include <Modules/HexWorldAssetBundle/WorldBundleCommands.h>

#include <DiaObservation/Profile/DiaProfile.h>
#include <DraoiHexWorldAssetBundle/BundleResolver.h>

#include <utility>

namespace CoW {

namespace {
    // File name without the extension, or empty when the path does not end in it.
    std::string IdFromPath(const std::string& path, const std::string& ext)
    {
        const size_t slash = path.find_last_of("/\\");
        const std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
        if (name.size() <= ext.size() || name.compare(name.size() - ext.size(), ext.size(), ext) != 0) return std::string();
        return name.substr(0, name.size() - ext.size());
    }
}

DefaultWorldSetter::DefaultWorldSetter(Draoi::HexWorld::AssetBundle::IBundleFileSource& files, std::string sourceRoot,
                                       ICatalogueFileSystem* fs)
    : mFiles(files), mSourceRoot(std::move(sourceRoot)), mFs(fs)
{
}

SetDefaultResult DefaultWorldSetter::SetDefault(const std::string& bundleId)
{
    SetDefaultResult r = SetDefaultImpl(bundleId);
    if (r.ok)
    {
        LogWas(BundleLogLevel::Info, "default world set to '" + bundleId + "': " + r.path);
    }
    else
    {
        CountSaveRefusal(mCounters);
        LogWas(BundleLogLevel::Error, "set default '" + bundleId + "' refused: " + r.error);
    }
    return r;
}

SetDefaultResult DefaultWorldSetter::SetDefaultImpl(const std::string& bundleId)
{
    SetDefaultResult r;
    if (mSourceRoot.empty())
    {
        r.error = kMissingSourceMessage;
        return r;
    }

    // Unknown bundle: listed through the file source, the same way cow.world.bundle.list does.
    const std::string bundleExt = BundleKind().match;
    std::string bundlePath;
    for (const std::string& path : mFiles.List(BundleFolder()))
    {
        if (!bundleId.empty() && IdFromPath(path, bundleExt) == bundleId)
        {
            bundlePath = path;
            break;
        }
    }
    if (bundlePath.empty())
    {
        r.error = "unknown bundle `" + bundleId + "`";
        return r;
    }

    std::string bundleText;
    if (!mFiles.Read(bundlePath, bundleText))
    {
        r.error = "cannot read bundle `" + bundleId + "`";
        return r;
    }
    const Draoi::HexWorld::AssetBundle::BundleParseResult parsed = Draoi::HexWorld::AssetBundle::ParseWorldBundle(bundleText);
    if (!parsed.ok)
    {
        r.error = "bundle `" + bundleId + "` is not valid: " + parsed.error;
        return r;
    }

    ICatalogueFileSystem& fsys = mFs ? *mFs : RealCatalogueFileSystem();

    // A baked world whose catalogue record says "validated": false cannot be the default. No record or no flag = fine.
    if (!parsed.spec.terrain.isPreset)
    {
        const HexWorldAssetBundle::AssetKind& bakedRow = BakedWorldKind();
        const std::string worldId = IdFromPath(parsed.spec.terrain.baked, bakedRow.match);
        if (!worldId.empty())
        {
            std::string catText;
            CatalogueStamp stamp;
            CatalogueFile catalogue;
            std::string error;
            if (!fsys.Read(CataloguePathFor(mSourceRoot), catText, stamp))
            {
                LogWas(BundleLogLevel::Warning, "set default: cannot read catalogue to check validated flag for `" + worldId + "`");
            }
            else if (stamp.exists && !catalogue.Parse(catText, &error))
            {
                LogWas(BundleLogLevel::Warning, "set default: catalogue parse failed for validated flag check: " + error);
            }
            else if (stamp.exists)
            {
                const std::string recordId = MakeRecordId(bakedRow.formatId, worldId);
                const auto assets = catalogue.Root().members.find("assets");
                if (assets != catalogue.Root().members.end())
                {
                    for (const CatalogueValue& rec : assets->second.items)
                    {
                        if (rec.kind != CatalogueValue::Kind::Object) continue;
                        const auto idIt = rec.members.find("id");
                        if (idIt == rec.members.end() || idIt->second.text != recordId) continue;
                        const auto flag = rec.members.find("validated");
                        if (flag != rec.members.end() && flag->second.kind == CatalogueValue::Kind::Bool && !flag->second.boolValue)
                        {
                            r.error = "world `" + worldId + "` has not been validated (hand-edited): run `cow.worldgen.validate` on it first";
                            return r;
                        }
                        break;
                    }
                }
            }
        }
    }

    // Minimal text edit of cow.diagame, written atomically.
    std::string root = mSourceRoot;
    while (!root.empty() && (root.back() == '/' || root.back() == '\\')) root.pop_back();
    const std::string diagamePath = root + "/cow.diagame";
    std::string diagameText;
    CatalogueStamp diagameStamp;
    if (!fsys.Read(diagamePath, diagameText, diagameStamp) || !diagameStamp.exists)
    {
        r.error = "cannot read `" + diagamePath + "`";
        return r;
    }
    std::string edited, error;
    if (!DiagameEditor::SetDefaultWorld(diagameText, bundleId, edited, error))
    {
        r.error = error;
        return r;
    }
    DIA_PROFILE_SCOPE("DefaultWorldSetter::WriteDiagame", ::Dia::Observation::Profile::Category::kNone);
    if (!fsys.Replace(diagamePath, edited, error))
    {
        r.error = error;
        return r;
    }
    r.ok = true;
    r.path = diagamePath;
    return r;
}

} // namespace CoW
