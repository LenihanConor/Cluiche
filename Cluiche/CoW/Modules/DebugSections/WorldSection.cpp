#include "Modules/DebugSections/WorldSection.h"

#ifdef DIA_DEBUG

#include <Modules/HexWorldAssetBundle/HexWorldAssetBundleModule.h>

namespace CoW { namespace DebugSections {

WorldDataProvider MakeWorldDataProvider(HexWorldAssetBundleModule& owner, std::function<int()> cellCount, WorldLaunchProvider launch, WorldDataAugment augment)
{
    return [&owner, cellCount = std::move(cellCount), launch = std::move(launch), augment = std::move(augment)]() {
        WorldData d;
        d.loadState = "idle";
        if (IHexWorldAssetBundleApi* api = owner.Api())
        {
            const WorldBundleStatus s = api->Describe();
            d.bundleId = s.bundleId;
            d.size = s.terrainSize;
            d.hash = s.contentHash;
            d.loadState = s.state;
            d.lastError = s.lastError;
            d.partial = s.partial;
            d.worldRevision = s.worldRevision;
            if (BundleLoader* loader = owner.Loader())
            {
                d.terrainSource = loader->TerrainSource();
                d.skipped = loader->SkippedLabels();
                const BundleLoader::LoadedParts& p = loader->Loaded();
                const struct { const char* name; const std::string& path; } parts[] = {
                    { "weather", p.weather }, { "ecology", p.ecology }, { "hydro", p.hydro }, { "startState", p.startState } };
                for (const auto& part : parts)
                {
                    WorldPartRow row;
                    row.name = part.name;
                    row.path = part.path;
                    for (const std::string& stale : s.staleParts) { if (stale == part.name) { row.stale = true; } }
                    d.parts.push_back(row);
                }
            }
        }
        if (cellCount) { d.cells = cellCount(); }
        if (launch)
        {
            const WorldLaunchInfo info = launch();
            d.preset = info.preset;
            d.scenario = info.scenario;
            d.watch = info.watch;
            d.mode = info.mode;
        }
        if (augment) { augment(d); }
        return d;
    };
}

void WorldSection::GetJSONState(Json::Value& out)
{
    out = Json::Value(Json::objectValue);
    const WorldData d = mProvider ? mProvider() : WorldData();

    out["bundle_id"] = d.bundleId;
    out["size"] = d.size;
    if (d.cells >= 0) { out["cells"] = d.cells; } else { out["cells"] = Json::Value(Json::nullValue); }
    out["hash"] = d.hash;

    Json::Value parts(Json::arrayValue);
    Json::Value staleParts(Json::arrayValue);
    for (const WorldPartRow& p : d.parts)
    {
        Json::Value row(Json::objectValue);
        row["name"] = p.name;
        row["path"] = p.path;
        row["stale"] = p.stale;
        parts.append(row);
        if (p.stale) { staleParts.append(p.name); }
    }
    out["parts"] = parts;

    out["preset"] = d.preset;
    out["scenario"] = d.scenario;
    out["watch"] = d.watch;
    out["mode"] = d.mode;

    Json::Value detail(Json::objectValue);
    detail["load_state"] = d.loadState;
    detail["last_error"] = d.lastError;
    detail["partial"] = d.partial;
    detail["terrain_source"] = d.terrainSource;
    detail["world_revision"] = d.worldRevision;
    detail["baseline_note"] = d.baselineNote;
    Json::Value skipped(Json::arrayValue);
    for (const std::string& s : d.skipped) { skipped.append(s); }
    detail["skipped"] = skipped;
    detail["stale_parts"] = staleParts;
    out["detail"] = detail;
}

void WorldSection::OnCommand(Dia::Core::StringCRC, const Json::Value&)
{
    // No commands: cow.world.* remain the only way to change the world.
}

} } // namespace CoW::DebugSections

#endif // DIA_DEBUG
