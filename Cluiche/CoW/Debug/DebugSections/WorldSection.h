#pragma once

#ifdef DIA_DEBUG

#include <DiaVisualDebugger/Domain/ISection.h>

#include <functional>
#include <string>
#include <vector>

namespace CoW { class HexWorldAssetBundleModule; }

namespace CoW { namespace DebugSections {

// One loaded bundle part as the world section shows it.
struct WorldPartRow
{
    std::string name;      // "weather" | "ecology" | "hydro" | "startState"
    std::string path;      // as loaded; empty = no file for this part
    bool stale = false;
};

// Plain data the `world` section renders. Filled by a provider so the section is testable without a module.
struct WorldData
{
    std::string bundleId;              // empty = none loaded
    std::string size;                  // empty = unknown
    int cells = -1;                    // < 0 = unknown (written as null)
    std::string hash;                  // empty = unknown
    std::vector<WorldPartRow> parts;
    // Launched-with text (Stage Catalogue launch preset / scenario / watch) and mode. Empty when not launched with one.
    std::string preset;
    std::string scenario;
    std::string watch;
    std::string mode;
    // F-3 World Assets detail.
    std::string loadState;             // "idle", a step name, "done", "partial" or "failed"
    std::string lastError;
    bool partial = false;
    std::string terrainSource;
    unsigned worldRevision = 0;
    std::vector<std::string> skipped;
    // Stage-specific note shown with the world rows (WeatherTestbed: the table-baseline note). Empty = none.
    std::string baselineNote;
};

using WorldDataProvider = std::function<WorldData()>;
// A stage's overlay on the owner-derived rows (runs on the same PU as the section; no cross-thread reads).
using WorldDataAugment = std::function<void(WorldData&)>;

// The launch-time rows the owner module does not hold; the host supplies them (default: all empty).
struct WorldLaunchInfo
{
    std::string preset;
    std::string scenario;
    std::string watch;
    std::string mode;
};
using WorldLaunchProvider = std::function<WorldLaunchInfo()>;

// Builds a provider reading the real owner (Api()->Describe() + Loader()). `cellCount` and `launch` are optional
// (the owner exposes neither); absent = cells unknown / launch rows empty. The owner must outlive the provider.
WorldDataProvider MakeWorldDataProvider(HexWorldAssetBundleModule& owner, std::function<int()> cellCount = nullptr,
                                        WorldLaunchProvider launch = nullptr, WorldDataAugment augment = nullptr);

// Shared `world` section (cow-shared-debug-sections AC 7). Read-only: it has no commands (cow.world.* is the only way
// to change the world). JSON: { bundle_id, size, cells, hash, parts:[{name,path,stale}], preset, scenario, watch,
// mode, detail:{ load_state, last_error, partial, terrain_source, world_revision, skipped:[..], stale_parts:[..] } }.
class WorldSection : public Dia::VisualDebugger::ISection
{
public:
    static constexpr const char* kId = "world";

    explicit WorldSection(WorldDataProvider provider) : mProvider(std::move(provider)) {}
    // Real owner (tiny adapter over MakeWorldDataProvider).
    explicit WorldSection(HexWorldAssetBundleModule& owner, std::function<int()> cellCount = nullptr,
                          WorldLaunchProvider launch = nullptr, WorldDataAugment augment = nullptr)
        : mProvider(MakeWorldDataProvider(owner, std::move(cellCount), std::move(launch), std::move(augment))) {}

    Dia::Core::StringCRC GetId() const override { return Dia::Core::StringCRC(kId); }
    const char* GetDisplayName() const override { return "World"; }
    void GetJSONState(Json::Value& out) override;
    void OnCommand(Dia::Core::StringCRC cmd, const Json::Value& args) override;

private:
    WorldDataProvider mProvider;
};

} } // namespace CoW::DebugSections

#endif // DIA_DEBUG
