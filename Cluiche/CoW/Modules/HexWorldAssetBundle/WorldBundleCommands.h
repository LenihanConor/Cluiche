#pragma once
#include <Modules/HexWorldAssetBundle/BakedWorlds.h>
#include <Modules/HexWorldAssetBundle/BundleLoader.h>
#include <Modules/HexWorldAssetBundle/PackManager.h>
#include <Modules/HexWorldAssetBundle/SessionHint.h>
#include <Modules/HexWorldAssetBundle/StartStateManager.h>

#include <DiaCore/Json/external/json/json.h>

#include <functional>
#include <string>

namespace CoW {

// The "world bundle" row of the kind table.
inline const HexWorldAssetBundle::AssetKind& BundleKind() { return *HexWorldAssetBundle::FindKindByName("world bundle"); }
inline std::string BundleFolder() { return HexWorldAssetBundle::RootRelativeFolder(BundleKind()); }
inline constexpr const char* kSavingNeedsDevLaunch = "saving needs a dev launch";
inline constexpr const char* kBundleIsLoading = "a bundle is loading";

struct WorldBundleCommandSeams
{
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
    BundleLogSink log;
};

// The `cow.world.*` DiaAPI JSON commands. Plain class: registers into the global DiaAPI command registry, holds only
// references to the managers it drives. Arguments are read by name from the params object, or by position from an
// `args` array (or a bare array), so console use maps onto the same list. Refusals return {"error": reason}, which the
// registry wraps as {"success":false,"error":reason}. `cow.world.bundle.describe` is deliberately not registered
// (plan row 7 is gated).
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
};

} // namespace CoW
