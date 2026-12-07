#pragma once
#include <gtest/gtest.h>

#include <DraoiHexWorldAssetBundle/BundleResolver.h>
#include <Modules/HexWorldAssetBundle/AssetLocator.h>
#include <Modules/HexWorldAssetBundle/BundleSaver.h>
#include <Modules/HexWorldAssetBundle/DefaultWorldSetter.h>
#include <Modules/HexWorldAssetBundle/LocatorBundleFileSource.h>
#include <Modules/HexWorldAssetBundle/PackSaver.h>
#include <Modules/HexWorldAssetBundle/SaveCommands.h>
#include <Modules/HexWorldAssetBundle/SavePreview.h>
#include <Modules/HexWorldAssetBundle/StartStateSaver.h>
#include <Modules/HexWorldAssetBundle/TerrainBaker.h>
#include <Modules/HexWorldAssetBundle/TerrainSaver.h>
#include <Modules/HexWorldAssetBundle/Testing/BundleLoaderFixture.h>
#include <Modules/HexWorldAssetBundle/Testing/ManagerFakes.h>
#include <Modules/HexWorldAssetBundle/Testing/TempSourceBuilder.h>
#include <Modules/HexWorldAssetBundle/WorldBundleCommands.h>
#include <TestPaths.h>

#include <DiaAPI/CommandRegistry/CommandRegistry.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace CoW::Testing {

inline std::string ReadAll(const std::string& p)
{
    std::ifstream f(p, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

inline void WriteAll(const std::string& p, const std::string& text)
{
    std::filesystem::create_directories(std::filesystem::path(p).parent_path());
    std::ofstream f(p, std::ios::binary);
    f << text;
}

// Bundle file source over the temp source tree (set_default lists bundles through it).
class DiskSource : public Draoi::HexWorld::AssetBundle::IBundleFileSource
{
public:
    explicit DiskSource(std::string root) : mRoot(std::move(root)) {}
    bool Read(const std::string& path, std::string& text) override
    {
        const std::filesystem::path p = std::filesystem::path(mRoot) / path;
        if (!std::filesystem::is_regular_file(p)) return false;
        text = ReadAll(p.generic_string());
        return true;
    }
    std::vector<std::string> List(const std::string& folder) override
    {
        std::vector<std::string> out;
        std::error_code ec;
        for (const auto& e : std::filesystem::directory_iterator(std::filesystem::path(mRoot) / folder, ec))
            if (e.is_regular_file()) out.push_back(folder + "/" + e.path().filename().string());
        std::sort(out.begin(), out.end());
        return out;
    }

private:
    std::string mRoot;
};

// Writes a tiny valid `.wld.json` (accepted by WorldContentHash).
struct FakeBaker : ITerrainBaker
{
    bool accepted = true;
    bool HasAcceptedWorld() const override { return accepted; }
    int CellCount() const override { return 7; }
    bool Bake(const std::string& path, std::string&) override
    {
        WriteAll(path, "{\"format\":\"cow.world\",\"version\":1,\"cells\":[1,2,3]}");
        return true;
    }
};

struct RecordingSaveEvents : ISaveEventSink
{
    std::vector<std::pair<std::string, std::string>> saved;
    void OnSaved(const std::string& kind, const std::string& id) override { saved.emplace_back(kind, id); }
};

// Bundle loader fixture + managers + savers + the cow.world.* commands registered in the real DiaAPI registry.
// loadThroughLocator: the loader, packs and start state read through an AssetLocator over the temp `source` tree
// (the production wiring) instead of the fixture's in-memory files, so a saved bundle can be loaded back.
struct SaveRig
{
    BundleLoaderFixture f;
    TempSourceBuilder tmp;
    FakeSessionFiles sessionFiles;
    TerrainState terrain;
    FakeBaker baker;
    DiskSource disk;
    RealAssetFileSystem realFs;
    AssetLocator locator;
    LocatorBundleFileSource locatorFiles;
    RecordingSaveEvents events;
    std::unique_ptr<BundleLoader> loader;
    std::unique_ptr<PackManager> packs;
    std::unique_ptr<StartStateManager> startState;
    std::unique_ptr<SessionHint> hint;
    std::unique_ptr<PackSaver> packSaver;
    std::unique_ptr<TerrainSaver> terrainSaver;
    std::unique_ptr<StartStateSaver> startSaver;
    std::unique_ptr<BundleSaver> bundleSaver;
    std::unique_ptr<DefaultWorldSetter> setter;
    std::unique_ptr<SavePreview> preview;
    std::unique_ptr<WorldBundleCommands> commands;
    std::unique_ptr<LoadBaselineSync> sync;
    std::string source;

    explicit SaveRig(const char* name, bool withSource = true, bool withSavers = true, bool loadThroughLocator = false)
        : tmp(name), disk(tmp.SourceRoot()), locator(realFs, tmp.SourceRoot(), tmp.Path("NoDeployedWorld")),
          locatorFiles(&locator), source(withSource ? tmp.SourceRoot() : std::string())
    {
        if (Dia::API::IsInitialized()) Dia::API::Shutdown();
        Dia::API::Initialize();
        WriteAll(tmp.Path("cow.diagame"), ReadAll(Dia::Testing::RepoPath("Cluiche/Assets/CoW/cow.diagame").generic_string()));

        Draoi::HexWorld::AssetBundle::IBundleFileSource* files = &f.files;
        if (loadThroughLocator)
        {
            files = &locatorFiles;
            f.seams.files = files;
            f.seams.bundleFolder = BundleFolder();
        }
        loader.reset(new BundleLoader(f.seams));
        PackManagerSeams ps;
        ps.files = files; ps.registry = &f.registry; ps.kinds = f.seams.kinds; ps.log = f.seams.log;
        packs.reset(new PackManager(ps));
        StartStateSeams ss;
        ss.files = files; ss.registry = &f.registry; ss.kinds = f.seams.kinds; ss.terrain = &terrain; ss.log = f.seams.log;
        startState.reset(new StartStateManager(ss));
        hint.reset(new SessionHint(sessionFiles, f.clock.Fn()));
        terrain.SetBaked("isle", "h1");

        packSaver.reset(new PackSaver(*packs, ps, source));
        terrainSaver.reset(new TerrainSaver(baker, terrain, source));
        startSaver.reset(new StartStateSaver(*startState, ss, terrain, source));
        bundleSaver.reset(new BundleSaver(*loader, *packs, *startState, ss, terrain, source));
        setter.reset(new DefaultWorldSetter(disk, source));
        preview.reset(new SavePreview(*packSaver, *terrainSaver, *startSaver, *bundleSaver, source));
        sync.reset(new LoadBaselineSync(*loader, *packs, *startState, terrain, *files, f.seams.log));

        WorldBundleCommandSeams cs;
        cs.loader = loader.get(); cs.packs = packs.get(); cs.startState = startState.get(); cs.hint = hint.get();
        cs.files = files; cs.registry = &f.registry; cs.kinds = f.seams.kinds;
        if (!loadThroughLocator) cs.bundleFolder = "Worlds";
        cs.stageName = []() { return std::string("WeatherTestbed"); };
        cs.log = f.seams.log;
        cs.sourceRoot = source;
        if (withSavers)
        {
            cs.packSaver = packSaver.get(); cs.terrainSaver = terrainSaver.get(); cs.startStateSaver = startSaver.get();
            cs.bundleSaver = bundleSaver.get(); cs.defaultSetter = setter.get(); cs.preview = preview.get();
        }
        cs.saveEvents = &events;
        commands.reset(new WorldBundleCommands(cs));
        commands->Register();
    }

    ~SaveRig()
    {
        commands.reset();
        if (Dia::API::IsInitialized()) Dia::API::Shutdown();
    }

    Json::Value Run(const char* name, const Json::Value& params) { return Dia::API::ExecuteCommandJson(Dia::Core::StringCRC(name), params); }
    Json::Value RunArgs(const char* name, std::initializer_list<const char*> args)
    {
        Json::Value p(Json::objectValue);
        Json::Value a(Json::arrayValue);
        for (const char* s : args) a.append(s);
        p["args"] = a;
        return Run(name, p);
    }
    Json::Value Status() { return Run("cow.world.status", Json::Value(Json::objectValue))["data"]; }

    void LoadFixtureBundle(const char* id = "isle")
    {
        ASSERT_TRUE(RunArgs("cow.world.bundle.load", { id })["success"].asBool());
        sync->Update();   // sees the load in flight
        RunToEnd(*loader, f);
        sync->Update();   // sees it finish
        ASSERT_EQ(loader->State(), BundleLoadState::Done) << loader->LastError();
    }

    std::string Global(const char* rel) const { return tmp.Path((std::string("Global/") + rel).c_str()); }
};

} // namespace CoW::Testing
