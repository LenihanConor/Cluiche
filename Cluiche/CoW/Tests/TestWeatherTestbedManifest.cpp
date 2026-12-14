// WeatherTestbed Feature 1 (stage and world), AC 1: the stage manifest lists the right modules in the right order,
// carries no ecology/succession/save module, and the WeatherModule / WorldStepModule config has the agreed shape.
// Spec: docs/specs/applications/cow/systems/weathertestbed/stage-and-world.md (Module list, AC 1).
//
// The stage's modules are declared across three .diaapp files that the composer concatenates onto SimPU:
//   cow_main.diaapp (HistoryDriverModule, which must precede GameSpeedControllerModule), world_gen_testbed.diaapp
//   (CellLayersModule, shared with WorldGenTestbed) and weather_testbed.diaapp (the rest).
#include <gtest/gtest.h>
#include <DiaCore/Json/external/json/json.h>
#include <algorithm>
#include <fstream>
#include <string>
#include <vector>

namespace
{
    struct Entry
    {
        std::string id;
        Json::Value config;
        std::vector<std::string> stages;
    };

    // SimPU modules of one .diaapp in file order. Located relative to this source file (Cluiche/CoW/Tests).
    bool LoadSimModules(const std::string& relPath, std::vector<Entry>& out, std::string& err)
    {
        const std::string path = std::string(__FILE__) + "/../../../Assets/CoW/" + relPath;
        std::ifstream in(path, std::ios::binary);
        if (!in.is_open()) { err = "cannot open " + path; return false; }
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        Json::Value root;
        Json::Reader reader;
        if (!reader.parse(text, root)) { err = "parse failed " + path; return false; }
        for (const Json::Value& pu : root["processing_units"])
        {
            if (pu["instance_id"].asString() != "SimPU") continue;
            for (const Json::Value& m : pu["modules"])
            {
                Entry e;
                e.id = m["instance_id"].asString();
                e.config = m["config"];
                for (const Json::Value& s : m["stages"]) e.stages.push_back(s.asString());
                out.push_back(e);
            }
        }
        return true;
    }

    int IndexOf(const std::vector<Entry>& v, const std::string& id)
    {
        for (size_t i = 0; i < v.size(); ++i) if (v[i].id == id) return static_cast<int>(i);
        return -1;
    }

    bool InStage(const Entry& e) { return std::find(e.stages.begin(), e.stages.end(), "WeatherTestbed") != e.stages.end(); }

    struct Manifests
    {
        std::vector<Entry> main, worldGen, weather;
        std::vector<Entry> stageModules;   // composed order, WeatherTestbed-scoped only
        std::string err;
        bool ok = false;
    };

    Manifests Load()
    {
        Manifests m;
        m.ok = LoadSimModules("cow_main.diaapp", m.main, m.err)
            && LoadSimModules("Stages/WorldGenTestbed/misc/ApplicationFlow/world_gen_testbed.diaapp", m.worldGen, m.err)
            && LoadSimModules("Stages/WeatherTestbed/misc/ApplicationFlow/weather_testbed.diaapp", m.weather, m.err);
        if (m.ok)
            for (const auto* v : { &m.main, &m.worldGen, &m.weather })
                for (const Entry& e : *v) if (InStage(e)) m.stageModules.push_back(e);
        return m;
    }
}

TEST(WeatherTestbedManifest, StageListsTheFourNewModules)
{
    const Manifests m = Load();
    ASSERT_TRUE(m.ok) << m.err;
    for (const char* id : { "WeatherTestbedModule", "CellLayersModule", "CellHistoryModule", "HistoryDriverModule" })
        EXPECT_GE(IndexOf(m.stageModules, id), 0) << id << " is not scoped to WeatherTestbed";
}

TEST(WeatherTestbedManifest, HistoryDriverPrecedesGameSpeedController)
{
    const Manifests m = Load();
    ASSERT_TRUE(m.ok) << m.err;
    const int driver = IndexOf(m.main, "HistoryDriverModule");
    const int speed = IndexOf(m.main, "GameSpeedControllerModule");
    ASSERT_GE(driver, 0);
    ASSERT_GE(speed, 0);
    EXPECT_LT(driver, speed);
}

TEST(WeatherTestbedManifest, StageOrderMatchesSpec)
{
    const Manifests m = Load();
    ASSERT_TRUE(m.ok) << m.err;
    // Spec order: CellLayers, CellHistory, (HistoryDriver, declared ahead of the tick publisher), WorldStep, Weather, WeatherTestbed.
    const std::vector<std::string> order = { "CellLayersModule", "CellHistoryModule", "WorldStepModule", "WeatherModule", "WeatherTestbedModule" };
    int prev = -1;
    for (const std::string& id : order)
    {
        const int idx = IndexOf(m.stageModules, id);
        ASSERT_GE(idx, 0) << id;
        EXPECT_GT(idx, prev) << id << " is out of order";
        prev = idx;
    }
}

TEST(WeatherTestbedManifest, NoEcologySuccessionOrSaveLoad)
{
    const Manifests m = Load();
    ASSERT_TRUE(m.ok) << m.err;
    for (const Entry& e : m.stageModules)
    {
        if (std::find(e.stages.begin(), e.stages.end(), "all") != e.stages.end()) continue;   // global plumbing (SaveLoadModule is "all")
        EXPECT_NE(e.id, "EcologyModule");
        EXPECT_NE(e.id, "SuccessionModule");
        EXPECT_NE(e.id, "SaveLoadModule");
    }
}

TEST(WeatherTestbedManifest, WeatherModuleConfigShape)
{
    const Manifests m = Load();
    ASSERT_TRUE(m.ok) << m.err;
    const int idx = IndexOf(m.weather, "WeatherModule");
    ASSERT_GE(idx, 0);
    const Json::Value& cfg = m.weather[idx].config;
    EXPECT_TRUE(cfg.isMember("spinup_weeks"));
    EXPECT_FALSE(cfg.isMember("history_weeks"));
    EXPECT_FALSE(cfg.isMember("parameters"));
    ASSERT_TRUE(cfg.isMember("history"));
    const std::string history = Json::FastWriter().write(cfg["history"]);
    EXPECT_LE(history.size(), 255u) << history;
    EXPECT_TRUE(cfg["climate"].isMember("file"));   // the sidecar alias
}

TEST(WeatherTestbedManifest, WorldStepModuleConfigShape)
{
    const Manifests m = Load();
    ASSERT_TRUE(m.ok) << m.err;
    const int idx = IndexOf(m.weather, "WorldStepModule");
    ASSERT_GE(idx, 0);
    const Json::Value& cfg = m.weather[idx].config;
    ASSERT_TRUE(cfg["order"].isArray());
    ASSERT_EQ(cfg["order"].size(), 1u);
    EXPECT_EQ(cfg["order"][0].asString(), "weather");
    EXPECT_EQ(cfg["apply_after_steps"].asInt(), 7);
    ASSERT_TRUE(cfg["deferred"].isBool());
    EXPECT_FALSE(cfg["deferred"].asBool());
}

namespace
{
    bool LoadJson(const std::string& relPath, Json::Value& root)
    {
        std::ifstream in(std::string(__FILE__) + "/../../../Assets/CoW/" + relPath, std::ios::binary);
        if (!in.is_open()) return false;
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        return Json::Reader().parse(text, root);
    }
    const char* kStageFile = "Stages/WeatherTestbed/weather_testbed.diastage";
}

// Plan row 34 (ACs 2 and 21): the stage carries world_bundle and two launch presets that override it.
TEST(WeatherTestbedManifest, DiastageCarriesWorldBundleDefault)
{
    Json::Value root;
    ASSERT_TRUE(LoadJson(kStageFile, root));
    EXPECT_EQ(root["config"]["world_bundle"].asString(), "coast_range");
}

TEST(WeatherTestbedManifest, DiastageHasCoastRangeAndDryInteriorPresets)
{
    Json::Value root;
    ASSERT_TRUE(LoadJson(kStageFile, root));
    ASSERT_TRUE(root["presets"].isArray());
    ASSERT_EQ(root["presets"].size(), 7u);   // 2 world bundles + 5 scenario presets
    const char* names[] = { "coast-range", "dry-interior" };
    const char* expected[] = { "coast_range", "dry_interior" };
    for (Json::ArrayIndex i = 0; i < 2; ++i)
    {
        const Json::Value& p = root["presets"][i];
        EXPECT_EQ(p["name"].asString(), names[i]);
        EXPECT_FALSE(p["description"].asString().empty());
        EXPECT_EQ(p["modules"]["WeatherTestbedModule"]["world_bundle"].asString(), expected[i]);
        EXPECT_EQ(p["modules"].size(), 1u);
    }
}

TEST(WeatherTestbedManifest, ModuleConfigDeclaresWorldBundle)
{
    const Manifests m = Load();
    ASSERT_TRUE(m.ok) << m.err;
    const int idx = IndexOf(m.weather, "WeatherTestbedModule");
    ASSERT_GE(idx, 0);
    EXPECT_EQ(m.weather[idx].config["world_bundle"].asString(), "coast_range");
}

// scenario=<id> launch parameter: each scenario preset names a shipped scenario file's id.
TEST(WeatherTestbedManifest, ScenarioPresetsNameShippedScenarios)
{
    Json::Value root;
    ASSERT_TRUE(LoadJson(kStageFile, root));
    int found = 0;
    for (Json::ArrayIndex i = 2; i < root["presets"].size(); ++i)
    {
        const Json::Value& p = root["presets"][i];
        const std::string id = p["modules"]["WeatherTestbedModule"]["scenario"].asString();
        ASSERT_FALSE(id.empty()) << p["name"].asString();
        Json::Value scenario;
        EXPECT_TRUE(LoadJson(("Stages/WeatherTestbed/scenarios/" + id + ".scenario.json").c_str(), scenario)) << id;
        EXPECT_EQ(scenario["id"].asString(), id);
        ++found;
    }
    EXPECT_EQ(found, 5);
}
