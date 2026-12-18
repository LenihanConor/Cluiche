#pragma once
// cow.world.testworld.list / cow.world.testworld.bake: the sim-hosted commands over TestWorldBaker. They are AUTHORING
// commands (the bake writes source assets, PD-015): registered by HexWorldAssetBundleModule next to cow.world.terrain.bake
// and only when the `source` alias exists (a dev launch). Testbed stages do not list or call them.
#include <World/AssetBundle/TestWorldBaker.h>

#include <Shared/Debug/SimCommandSet.h>

#include <DiaCore/Json/external/json/json.h>

#include <functional>
#include <string>

namespace CoW {

class TestWorldCommands
{
public:
    // Fills the accepted world (and its provenance) or says why there is none yet ("generation is still running", ...).
    using AcceptedWorldFn = std::function<bool(AcceptedWorld& out, std::string& why)>;

    static constexpr const char* kListName = "cow.world.testworld.list";
    static constexpr const char* kBakeName = "cow.world.testworld.bake";
    // Help text (SimHelpInfo limits: description 256, parameter description 192). The bake help documents the sequence
    // that loads a recipe; the list reply and every refusal carry the exact commands for one recipe.
    static constexpr const char* kListDescription =
        "Shared test worlds (coast_range, dry_interior): recipe, declared prechecks, whether a baked world is catalogued and its terrain hash, "
        "and the worldgen commands that load each recipe";
    static constexpr const char* kBakeDescription =
        "Bake a shared test world from the ACCEPTED world: prechecks, then .wld.json and .cowworld. Load its recipe first: cow.worldgen.preset.load, "
        "set_size Small, regenerate seed (exact commands in list)";
    static constexpr const char* kBakeIdDescription = "test world id: coast_range or dry_interior (the accepted world must already be that recipe)";
    static constexpr const char* kBakeOverwriteDescription = "true to replace the existing baked world and bundle (default false: refused if they exist)";

    TestWorldCommands(TestWorldBaker& baker, AcceptedWorldFn accepted);
    TestWorldCommands(const TestWorldCommands&) = delete;
    TestWorldCommands& operator=(const TestWorldCommands&) = delete;

    // Both entries all-or-nothing (SimCommandSet). False: nothing is left registered.
    bool Register(Debug::ISimCommandHost& host);
    void Unregister() { mSet.UnregisterAll(); }
    bool IsRegistered() const { return mSet.Count() != 0; }

    // The handlers (also what the registered entries call).
    Json::Value HandleList(const Json::Value& args);
    Json::Value HandleBake(const Json::Value& args);

private:
    TestWorldBaker& mBaker;
    AcceptedWorldFn mAccepted;
    Debug::SimCommandSet mSet;
};

} // namespace CoW
