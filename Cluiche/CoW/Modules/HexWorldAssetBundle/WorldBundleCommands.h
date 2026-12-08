#pragma once
#include <Modules/HexWorldAssetBundle/BakedWorlds.h>
#include <Modules/HexWorldAssetBundle/BundleLoader.h>
#include <Modules/HexWorldAssetBundle/DefaultWorldSetter.h>
#include <Modules/HexWorldAssetBundle/PackManager.h>
#include <Modules/HexWorldAssetBundle/SavePreview.h>
#include <Modules/HexWorldAssetBundle/SessionHint.h>
#include <Modules/HexWorldAssetBundle/StartStateManager.h>

#include <DraoiHexWorldAssetBundle/BundleDescription.h>
#include <DiaCore/Json/external/json/json.h>

#include <functional>
#include <string>

namespace CoW {

// The "world bundle" row of the kind table.
inline const HexWorldAssetBundle::AssetKind& BundleKind() { return *HexWorldAssetBundle::FindKindByName("world bundle"); }
inline std::string BundleFolder() { return HexWorldAssetBundle::RootRelativeFolder(BundleKind()); }
inline constexpr const char* kSavingNeedsDevLaunch = "saving needs a dev launch";
inline constexpr const char* kBundleIsLoading = "a bundle is loading";

// Where a successful save is announced (the module maps it onto the WorldAssetSaved bus message).
// kind: weather | ecology | hydro | bake | startstate | bundle.
class ISaveEventSink
{
public:
    virtual ~ISaveEventSink() = default;
    virtual void OnSaved(const std::string& kind, const std::string& id) = 0;
};

struct WorldBundleCommandSeams
{
    // Save commands (cow.world.pack.save_as, terrain.bake, startstate.save_as, bundle.save_as, bundle.set_default,
    // save.preview). Empty sourceRoot = the `source` alias is missing: every save command then fails with
    // kMissingSourceMessage. A null saver = that command is unavailable (a clear error).
    std::string sourceRoot;
    PackSaver* packSaver = nullptr;
    TerrainSaver* terrainSaver = nullptr;
    StartStateSaver* startStateSaver = nullptr;
    BundleSaver* bundleSaver = nullptr;
    DefaultWorldSetter* defaultSetter = nullptr;
    SavePreview* preview = nullptr;
    ISaveEventSink* saveEvents = nullptr;

    BundleLoader* loader = nullptr;
    PackManager* packs = nullptr;
    StartStateManager* startState = nullptr;
    SessionHint* hint = nullptr;
    Draoi::HexWorld::AssetBundle::IBundleFileSource* files = nullptr;
    Draoi::HexWorld::AssetBundle::ParticipantRegistry* registry = nullptr;
    Draoi::HexWorld::AssetBundle::PartKinds kinds;
    std::string bundleFolder = BundleFolder();
    std::string bakedFolder = BakedWorldFolder();
    std::function<std::string()> stageName;                 // current stage, for the session hint
    std::function<bool(const char* part)> isStale;          // optional: "weather" | "ecology" | "hydro" | "startState"
    // Optional, for cow.world.bundle.describe: the sidecar defaults of a pack part ("weather" | "ecology" | "hydro") as a
    // flat or nested object of key to default value (ParameterFile::ToJson(Full) of a fresh load). False = unknown, then
    // override rows carry a null default and a pack key missing from the live values is not reported as dropped.
    std::function<bool(const char* part, Json::Value& defaults)> defaultValues;
    BundleLogSink log;
};

// The `cow.world.*` DiaAPI JSON commands. Plain class: registers into the global DiaAPI command registry, holds only
// references to the managers it drives. Arguments are read by name from the params object, or by position from an
// `args` array (or a bare array), so console use maps onto the same list. Refusals return {"error": reason}, which the
// registry wraps as {"success":false,"error":reason}. `cow.world.bundle.describe [page]` is read-only and paginated
// (BundleDescription from the Draoi library; 0-based pages of kDescribeRowsPerPage override rows).
class WorldBundleCommands
{
public:
    explicit WorldBundleCommands(const WorldBundleCommandSeams& seams);
    WorldBundleCommands(const WorldBundleCommands&) = delete;
    WorldBundleCommands& operator=(const WorldBundleCommands&) = delete;
    ~WorldBundleCommands();

    // Registers every command; false (and nothing left registered) if the registry refuses any.
    bool Register();
    void Unregister();
    bool IsRegistered() const { return mRegistered; }

private:
    Json::Value Status(const Json::Value& params);
    Json::Value BundleList(const Json::Value& params);
    Json::Value BundleLoad(const Json::Value& params);
    Json::Value SessionHintCmd(const Json::Value& params);
    Json::Value PackList(const Json::Value& params);
    Json::Value PackLoad(const Json::Value& params);
    Json::Value PackClear(const Json::Value& params);
    Json::Value StartStateLoad(const Json::Value& params);
    Json::Value StartStateClear(const Json::Value& params);
    Json::Value TerrainList(const Json::Value& params);
    Json::Value TerrainLoad(const Json::Value& params);
    Json::Value BundleDescribe(const Json::Value& params);
    // Save commands (SaveCommands.cpp).
    Json::Value PackSaveAs(const Json::Value& params);
    Json::Value TerrainBake(const Json::Value& params);
    Json::Value StartStateSaveAs(const Json::Value& params);
    Json::Value BundleSaveAs(const Json::Value& params);
    Json::Value BundleSetDefault(const Json::Value& params);
    Json::Value SavePreviewCmd(const Json::Value& params);
    Json::Value Saved(const char* eventKind, const std::string& id, const SafeSaveResult& result);
    // The `source` alias check every save command runs first; empty = fine.
    std::string SaveGate(const void* saver, const char* what) const;

    bool ParseKind(const Json::Value& params, unsigned index, PackKind& kind, std::string& error) const;
    Json::Value Action(bool enabled, const std::string& reason) const;
    std::string LoadRefusal() const;               // empty when loading is allowed
    void MarkCustom(const PackKind* kind, bool startState);
    bool IsCustom() const;
    void Log(BundleLogLevel level, const std::string& text) const;

    WorldBundleCommandSeams mSeams;
    bool mRegistered = false;
    // Parts changed by a live command since the last bundle load (the loader's loads counter tells when that was).
    bool mCustom = false;
    uint32_t mLoadsAtCustom = 0;
    bool mPackTouched[kPackKindCount] = {};
    bool mStartTouched = false;
    // The last successful save (shown in cow.world.status).
    std::string mSavedKind;
    std::string mSavedId;
};

} // namespace CoW
