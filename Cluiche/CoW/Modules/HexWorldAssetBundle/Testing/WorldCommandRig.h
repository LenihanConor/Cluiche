#pragma once
#include <Modules/HexWorldAssetBundle/Testing/BundleLoaderFixture.h>
#include <Modules/HexWorldAssetBundle/Testing/ManagerFakes.h>
#include <Modules/HexWorldAssetBundle/WorldBundleCommands.h>

#include <DiaAPI/CommandRegistry/CommandRegistry.h>

#include <map>
#include <set>
#include <string>

namespace CoW::Testing {

// Bundle loader fixture + managers + the cow.world.* commands registered into the real DiaAPI registry.
struct WorldCommandRig
{
    BundleLoaderFixture f;
    FakeTerrainInfo terrainInfo;
    FakeSessionFiles sessionFiles;
    std::string stage = "WeatherTestbed";
    std::unique_ptr<BundleLoader> loader;
    std::unique_ptr<PackManager> packs;
    std::unique_ptr<StartStateManager> startState;
    std::unique_ptr<SessionHint> hint;
    std::unique_ptr<WorldBundleCommands> commands;
    // Read at call time by the isStale / defaultValues seams (set them any time before Run).
    std::set<std::string> stale;                       // part names reported stale
    std::map<std::string, Json::Value> defaults;       // part name -> sidecar defaults; absent = unknown

    explicit WorldCommandRig(const std::string& skipKinds = "")
        : f(skipKinds)
    {
        if (Dia::API::IsInitialized()) Dia::API::Shutdown();
        Dia::API::Initialize();
        terrainInfo.hash = BundleLoaderFixture::HashOfTerrain();
        f.files.Add("Global/Ecology/StartStates/s1.ecostate.json",
            std::string("{\"format\":\"cow.ecology_start\",\"version\":1,\"world\":{\"hash\":\"") + terrainInfo.hash + "\"},\"cells\":[]}");

        loader.reset(new BundleLoader(f.seams));
        PackManagerSeams ps;
        ps.files = &f.files; ps.registry = &f.registry; ps.kinds = f.seams.kinds; ps.log = f.seams.log;
        packs.reset(new PackManager(ps));
        StartStateSeams ss;
        ss.files = &f.files; ss.registry = &f.registry; ss.kinds = f.seams.kinds; ss.terrain = &terrainInfo; ss.log = f.seams.log;
        startState.reset(new StartStateManager(ss));
        hint.reset(new SessionHint(sessionFiles, f.clock.Fn()));

        WorldBundleCommandSeams cs;
        cs.loader = loader.get(); cs.packs = packs.get(); cs.startState = startState.get(); cs.hint = hint.get();
        cs.files = &f.files; cs.registry = &f.registry; cs.kinds = f.seams.kinds;
        cs.bundleFolder = "Worlds";
        cs.stageName = [this]() { return stage; };
        cs.log = f.seams.log;
        cs.isStale = [this](const char* part) { return stale.count(part) != 0; };
        cs.defaultValues = [this](const char* part, Json::Value& out) {
            const auto it = defaults.find(part);
            if (it == defaults.end()) return false;
            out = it->second;
            return true;
        };
        commands.reset(new WorldBundleCommands(cs));
        commands->Register();
    }

    ~WorldCommandRig()
    {
        commands.reset();
        if (Dia::API::IsInitialized()) Dia::API::Shutdown();
    }

    // Full registry envelope: {"success":..., "data"|"error":...}
    Json::Value Run(const char* name, const Json::Value& params = Json::Value(Json::objectValue))
    {
        return Dia::API::ExecuteCommandJson(Dia::Core::StringCRC(name), params);
    }
    // Positional (console-style) call: params = {"args":[...]}
    Json::Value RunArgs(const char* name, std::initializer_list<const char*> args)
    {
        Json::Value p(Json::objectValue);
        Json::Value a(Json::arrayValue);
        for (const char* s : args) a.append(s);
        p["args"] = a;
        return Run(name, p);
    }
    Json::Value RunNamed(const char* name, std::initializer_list<std::pair<const char*, const char*>> kv)
    {
        Json::Value p(Json::objectValue);
        for (const auto& e : kv) p[e.first] = e.second;
        return Run(name, p);
    }
    void Finish() { RunToEnd(*loader, f); }
};

} // namespace CoW::Testing
