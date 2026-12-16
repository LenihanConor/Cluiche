// F6 scenario goldens (plan task 24, ACs 28-29, D13): the four hydrology presets x seeds 1..3 on the default Small world.
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-presets-and-regression.md ("Goldens")
// Per case: generate the default Small world (real is_protected wiring), build the hydrology terrain, apply the preset, play
// 52 weeks with ScriptedWaterInput on the serial executor, hash the eight base hydro.* layers and compare with
// Draoi/Tests/DraoiTests/Golden/hydrology_layers.golden.json under case ids "scenario/<preset>/seed<N>".
// Feature 2 owns the "pipeline/" cases of the same file; GoldenStore only rewrites the case it checks, so they are never touched.
// A preset whose selector selects no cells on a world (ApplyHydrologyPreset "dry_basins" zero-cell rule) is NOT APPLICABLE there:
// it is printed and skipped, and has no golden.
// Re-baseline after an intended change:
//   $env:DIA_UPDATE_GOLDEN = "1"; dia run googletest --layer cow --filter="*HydrologyScenarioGolden*"; Remove-Item Env:DIA_UPDATE_GOLDEN
#include <gtest/gtest.h>

#include "GeneratedHydrologyWorld.h"

#include <DiaCellLayers/Testing/CellLayerGolden.h>
#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorld/WorldCellFields.h>
#include <DraoiHexWorldHydrology/HydrologyFieldContribution.h>
#include <DraoiHexWorldHydrology/HydrologyPresetApply.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <DraoiHexWorldHydrology/ScriptedWaterInput.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestParams.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestPresets.h>
#include <DraoiHexWorldTerrain/TerrainFieldContribution.h>

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace
{
namespace fs = std::filesystem;
namespace Golden = Dia::CellLayers::Testing;
using namespace Draoi::HexWorld;
using namespace Draoi::HexWorld::Hydrology;

constexpr uint32_t kWeeks = 52;

fs::path FindRepoRoot()
{
    std::error_code ec;
    fs::path dir = fs::absolute(fs::path(__FILE__), ec).parent_path();
    while (!dir.empty())
    {
        if (fs::exists(dir / "Draoi/Tests/DraoiTests/Golden", ec) && fs::exists(dir / "Cluiche/Assets/CoW/Global/WorldGen/Presets", ec)) { return dir; }
        if (dir == dir.parent_path()) { break; }
        dir = dir.parent_path();
    }
    return {};
}

const char* const kLayerNames[] = { "soil_moisture", "ground_water", "surface_water", "river_flow", "flooded", "ice", "glacier", "passability" };

struct Layers
{
    std::vector<std::string> ids;
    std::vector<std::vector<float>> storage;
    std::vector<Golden::GoldenLayerInput> inputs;

    void Build()
    {
        inputs.clear();
        for (size_t i = 0; i < storage.size(); ++i) { inputs.push_back({ ids[i].c_str(), storage[i].data(), static_cast<uint32_t>(storage[i].size()) }); }
    }
};

struct Shipped { const char* name; const char* json; };
const Shipped kShipped[] = { { "melt_pulse", kMeltPulseJson }, { "wet_then_dry", kWetThenDryJson },
                             { "ice_age", kIceAgeJson }, { "flash_flood_fords", kFlashFloodFordsJson } };

// One generated world kept alive with its field source (selectors read terrain.* from the session); real is_protected wiring.
struct ScenarioWorld
{
    CoW::WorldGeneration::TestSession session;
    std::unique_ptr<TerrainFieldSource> source;
    WorldCellFields fields;
    HydrologyTerrain terrain;
    std::string error;

    bool Build(uint64_t seed, const char* presetDir)
    {
        if (!CoW::Testing::GenerateIntoSession(session, seed, "Small", "default", presetDir, error)) { return false; }
        source = std::make_unique<TerrainFieldSource>(session);
        source->AddProtectedKindsFrom(session.GetGuaranteeSpec());
        RegisterTerrainFields(fields, *source);
        Dia::Core::Containers::String256 err;
        if (!CoW::Hydrology::BuildHydrologyTerrain(session.World(), fields, Draoi::HexWorld::Testing::ShippedBiomeRegistry(), nullptr, terrain, err))
        {
            error = err.AsCStr();
            return false;
        }
        return true;
    }
};

enum class RunStatus { Ok, NotApplicable, Failed };

RunStatus RunCase(ScenarioWorld& world, const Shipped& preset, Layers& out, std::string& note)
{
    const BiomeRegistry& reg = Draoi::HexWorld::Testing::ShippedBiomeRegistry();
    const HydrologyParameters params = MakeTestParameters(reg);
    HydrologySimulation sim;
    Dia::Core::Containers::String256 err;
    if (!sim.Initialise(world.terrain, params, reg, err)) { note = std::string("Initialise: ") + err.AsCStr(); return RunStatus::Failed; }

    // Local field set: terrain fields plus hydro.* over this simulation (hydro readers point into `sim`).
    WorldCellFields fields;
    RegisterTerrainFields(fields, *world.source);
    HydrologyFieldSource hydroSource(&sim);
    RegisterHydrologyFields(fields, hydroSource);

    HydrologyPreset loaded;
    std::string lerr;
    if (!LoadTestPreset(preset.json, loaded, &lerr)) { note = "LoadTestPreset: " + lerr; return RunStatus::Failed; }
    SelectorError serr;
    const Dia::Geometry2D::HexTopology topo(world.terrain.width, world.terrain.height);
    if (!loaded.selectors.Resolve(fields, topo, serr)) { note = std::string("resolve ") + serr.item.AsCStr(); return RunStatus::Failed; }
    const HydrologyPresetResult res = ApplyHydrologyPreset(sim, loaded, loaded.selectors, world.terrain, params);
    if (!res.ok)
    {
        note = std::string(res.error.key.AsCStr()) + ": " + res.error.reason.AsCStr();
        return std::string(res.error.key.AsCStr()) == "dry_basins" ? RunStatus::NotApplicable : RunStatus::Failed;
    }
    ScriptedWaterInput script;
    Dia::Core::Containers::String256 berr;
    if (!script.Build(loaded, loaded.selectors, fields, berr)) { note = std::string("script.Build: ") + berr.AsCStr(); return RunStatus::Failed; }

    Dia::ParallelExecutor::SerialExecutor ex;
    for (uint32_t w = 0; w < kWeeks; ++w) { sim.Step(params, script.ForWeek(w, sim), ex); }

    const uint32_t n = static_cast<uint32_t>(world.terrain.biome.Size());
    out.ids.clear(); out.storage.clear();
    for (const char* name : kLayerNames)
    {
        out.ids.push_back(std::string("hydro.") + name);
        std::vector<float> v(n);
        for (uint32_t c = 0; c < n; ++c)
        {
            fields.SetCell(c);
            v[c] = fields.GetFloat(Dia::Core::StringCRC("hydro"), Dia::Core::StringCRC(name));
        }
        out.storage.push_back(std::move(v));
    }
    out.Build();
    return RunStatus::Ok;
}

Golden::GoldenStore MakeStore(const fs::path& root, bool update = Golden::UpdateRequested())
{
    return Golden::GoldenStore(root / "Draoi/Tests/DraoiTests/Golden/hydrology_layers.golden.json", root / "out/CoW/hydrology-golden-dumps", update);
}

std::string Text(const Golden::GoldenResult& r)
{
    std::string t;
    for (const std::string& line : r.report) { t += line + "\n"; }
    return t;
}
}

TEST(HydrologyScenarioGoldens, EveryPresetOnEverySeedMatchesTheGolden)
{
    const fs::path root = FindRepoRoot();
    ASSERT_FALSE(root.empty()) << "repo root not found from " << __FILE__;
    const std::string presetDir = (root / "Cluiche/Assets/CoW/Global/WorldGen/Presets").string();
    const Golden::GoldenStore store = MakeStore(root);

    uint32_t checked = 0, notApplicable = 0;
    for (uint64_t seed = 1; seed <= 3; ++seed)
    {
        ScenarioWorld world;
        ASSERT_TRUE(world.Build(seed, presetDir.c_str())) << "seed " << seed << ": " << world.error;
        for (const Shipped& preset : kShipped)
        {
            const std::string caseId = std::string("scenario/") + preset.name + "/seed" + std::to_string(seed);
            SCOPED_TRACE(caseId);
            Layers layers;
            std::string note;
            const RunStatus st = RunCase(world, preset, layers, note);
            if (st == RunStatus::NotApplicable)
            {
                std::printf("[ScenarioGolden] %s: NOT APPLICABLE (%s)\n", caseId.c_str(), note.c_str());
                ++notApplicable;
                continue;
            }
            ASSERT_EQ(st, RunStatus::Ok) << note;
            ASSERT_EQ(layers.inputs.size(), sizeof(kLayerNames) / sizeof(kLayerNames[0]));
            const Golden::GoldenResult r = store.Check(caseId, layers.inputs);
            EXPECT_TRUE(r.outcome == Golden::GoldenOutcome::Match || r.outcome == Golden::GoldenOutcome::Updated) << Text(r);
            ++checked;
        }
    }
    std::printf("[ScenarioGolden] checked %u cases (%u layer hashes), not applicable %u\n", checked, checked * 8u, notApplicable);
}

// Guards the goldens themselves: the same case twice hashes identically, so a flaky layer can never be baselined.
TEST(HydrologyScenarioGoldens, SameCaseTwiceGivesIdenticalLayers)
{
    const fs::path root = FindRepoRoot();
    ASSERT_FALSE(root.empty());
    const std::string presetDir = (root / "Cluiche/Assets/CoW/Global/WorldGen/Presets").string();
    Layers a, b;
    std::string note;
    {
        ScenarioWorld w1;
        ASSERT_TRUE(w1.Build(2, presetDir.c_str())) << w1.error;
        ASSERT_EQ(RunCase(w1, kShipped[0], a, note), RunStatus::Ok) << note;
    }
    {
        ScenarioWorld w2;
        ASSERT_TRUE(w2.Build(2, presetDir.c_str())) << w2.error;
        ASSERT_EQ(RunCase(w2, kShipped[0], b, note), RunStatus::Ok) << note;
    }
    ASSERT_EQ(a.inputs.size(), b.inputs.size());
    for (size_t i = 0; i < a.inputs.size(); ++i)
    {
        EXPECT_EQ(Golden::HashLayer(a.inputs[i].values, a.inputs[i].count), Golden::HashLayer(b.inputs[i].values, b.inputs[i].count)) << a.ids[i];
    }
}
