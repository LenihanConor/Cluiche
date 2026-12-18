// Hydrology pipeline layer goldens on freshly generated worlds (water-pipeline plan row 25, AC 27).
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/water-pipeline.md
// Every shipped World Generation preset (the list TestWorldGenLayerGoldens uses) x seeds 1..3 at Small: generate, build the
// hydrology terrain, step 52 weeks with FixedWaterInput, hash every hydro.<field> layer and compare with
// Draoi/Tests/DraoiTests/Golden/hydrology_layers.golden.json under case ids "pipeline/<preset>/small/seed<N>".
// Feature 6 owns the "scenario/" cases of the same file; GoldenStore only rewrites the case it checks, so they are never touched.
// Re-baseline after an intended change:
//   $env:DIA_UPDATE_GOLDEN = "1"; dia run googletest --layer cow --filter="HydrologyLayerGoldens*"; Remove-Item Env:DIA_UPDATE_GOLDEN
#include <gtest/gtest.h>

#include "GeneratedHydrologyWorld.h"

#include <DiaCellLayers/Testing/CellLayerGolden.h>
#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorld/WorldCellFields.h>
#include <DraoiHexWorldHydrology/HydrologyFieldContribution.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestParams.h>
#include <DraoiHexWorldHydrology/WaterInput.h>

#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace
{
namespace fs = std::filesystem;
namespace Golden = Dia::CellLayers::Testing;
using namespace Draoi::HexWorld;
using namespace Draoi::HexWorld::Hydrology;

// Walks up from this file to the repo root (the directory that holds Draoi/Tests/DraoiTests/Golden).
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

const char* const kLayerNames[] = { "surface_water", "soil_moisture", "ground_water", "river_flow", "open_water",
                                    "ice", "glacier", "passability", "flooded", "basin_kind" };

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

// Generates, steps 52 weeks, and reads every hydro.<field> through the registered field contribution.
bool RunCase(const fs::path& root, const char* preset, uint64_t seed, Layers& out, std::string& error)
{
    const std::string presetDir = (root / "Cluiche/Assets/CoW/Global/WorldGen/Presets").string();
    const CoW::Testing::GeneratedHydrologyWorld g = CoW::Testing::GenerateHydrologyWorld(seed, "Small", preset, presetDir.c_str());
    if (!g.ok) { error = g.error; return false; }

    const BiomeRegistry& reg = Draoi::HexWorld::Testing::ShippedBiomeRegistry();
    const HydrologyParameters params = MakeTestParameters(reg);
    HydrologySimulation sim;
    Dia::Core::Containers::String256 err;
    if (!sim.Initialise(g.terrain, params, reg, err)) { error = err.AsCStr(); return false; }

    const uint32_t n = g.terrain.biome.Size();
    FixedWaterInput driver(n);
    if (!driver.SetConstant(0.25f, 0.5f)) { error = "FixedWaterInput::SetConstant refused"; return false; }
    Dia::ParallelExecutor::SerialExecutor ex;
    for (uint32_t w = 0; w < 52; ++w) { sim.Step(params, driver.ForWeek(w), ex); }

    HydrologyFieldSource source(&sim);
    WorldCellFields fields;
    RegisterHydrologyFields(fields, source);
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
    return true;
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

TEST(HydrologyLayerGoldens, EveryLayerOfEveryPresetMatchesTheGolden)
{
    const fs::path root = FindRepoRoot();
    ASSERT_FALSE(root.empty()) << "repo root not found from " << __FILE__;
    const Golden::GoldenStore store = MakeStore(root);
    const char* const presets[] = { "default", "continental", "archipelago", "highlands" };   // same list as TestWorldGenLayerGoldens
    for (const char* preset : presets)
    {
        for (uint64_t seed = 1; seed <= 3; ++seed)
        {
            const std::string caseId = std::string("pipeline/") + preset + "/small/seed" + std::to_string(seed);
            SCOPED_TRACE(caseId);
            Layers layers;
            std::string error;
            ASSERT_TRUE(RunCase(root, preset, seed, layers, error)) << error;
            ASSERT_EQ(layers.inputs.size(), sizeof(kLayerNames) / sizeof(kLayerNames[0]));
            const Golden::GoldenResult r = store.Check(caseId, layers.inputs);
            EXPECT_TRUE(r.outcome == Golden::GoldenOutcome::Match || r.outcome == Golden::GoldenOutcome::Updated) << Text(r);
        }
    }
}

// Guards the goldens themselves: the same run twice hashes identically, so a flaky layer can never be baselined.
TEST(HydrologyLayerGoldens, SameRunTwiceGivesIdenticalLayers)
{
    const fs::path root = FindRepoRoot();
    ASSERT_FALSE(root.empty());
    Layers a, b;
    std::string error;
    ASSERT_TRUE(RunCase(root, "default", 2, a, error)) << error;
    ASSERT_TRUE(RunCase(root, "default", 2, b, error)) << error;
    ASSERT_EQ(a.inputs.size(), b.inputs.size());
    for (size_t i = 0; i < a.inputs.size(); ++i)
    {
        EXPECT_EQ(Golden::HashLayer(a.inputs[i].values, a.inputs[i].count), Golden::HashLayer(b.inputs[i].values, b.inputs[i].count)) << a.ids[i];
    }
}

// Negative checks: the golden detects change. A one-bit flip of one hashed layer, and a different seed, both mismatch.
TEST(HydrologyLayerGoldens, OneBitPerturbationAndDifferentSeedMismatch)
{
    const fs::path root = FindRepoRoot();
    ASSERT_FALSE(root.empty());
    const Golden::GoldenStore store = MakeStore(root, false);   // never updates, even under DIA_UPDATE_GOLDEN
    const std::string caseId = "pipeline/default/small/seed1";

    Layers layers;
    std::string error;
    ASSERT_TRUE(RunCase(root, "default", 1, layers, error)) << error;
    ASSERT_EQ(store.Check(caseId, layers.inputs).outcome, Golden::GoldenOutcome::Match) << "baseline must match before perturbing";

    // Flip the lowest mantissa bit of one cell of one layer (surface_water, index 0; pick a cell so the value really changes).
    std::vector<float>& v = layers.storage[0];
    uint32_t bits;
    static_assert(sizeof(bits) == sizeof(float), "float is 32-bit");
    std::memcpy(&bits, &v[0], sizeof(bits));
    bits ^= 1u;
    std::memcpy(&v[0], &bits, sizeof(bits));
    layers.Build();
    EXPECT_EQ(store.Check(caseId, layers.inputs).outcome, Golden::GoldenOutcome::Mismatch) << "a one-bit change must be detected";

    Layers other;
    ASSERT_TRUE(RunCase(root, "default", 2, other, error)) << error;
    EXPECT_EQ(store.Check(caseId, other.inputs).outcome, Golden::GoldenOutcome::Mismatch) << "a different seed must be detected";
}
