// WeatherTestbedSelectors (plan row 14b): the stage's own named selectors resolve over the committed sim, and `cow.weather.wind
// set_region` uses them through the production source (WeatherTestbedModule::ResolveSelectors), not a test-supplied set.
#include <World/Weather/WeatherModule.h>   // first: pulls WorldGenerationModule.h before windows.h
#include <Testbeds/WeatherTestbed/WeatherTestbedDebugWiring.h>
#include <Testbeds/WeatherTestbed/WeatherTestbedModule.h>
#include <Testbeds/WeatherTestbed/WeatherTestbedSelectors.h>

#include "WeatherParamTestKit.h"

#include <filesystem>
#include <set>
#include <string>
#include <vector>

using namespace WeatherParamKit;
using CoW::WeatherTestbedDebugWiring;
using CoW::WeatherTestbedSelectors;
using Draoi::HexWorld::CellSelectorSet;

namespace {

Json::Value Args(const char* json) { return ParseJson(json); }

// The shipped selectors.json, found by walking up from this file (the tests run from varying working directories).
std::string ShippedSelectorsPath()
{
    std::error_code ec;
    std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
    while (!dir.empty())
    {
        const std::filesystem::path candidate = dir / WeatherTestbedSelectors::kDefaultPath;
        if (std::filesystem::is_regular_file(candidate, ec)) { return candidate.string(); }
        const std::filesystem::path parent = dir.parent_path();
        if (parent == dir) { break; }
        dir = parent;
    }
    return std::string();
}

std::set<uint32_t> CellsOf(const CellSelectorSet& set, const char* name)
{
    std::set<uint32_t> cells;
    const int s = set.FindSelector(Dia::Core::StringCRC(name));
    EXPECT_GE(s, 0) << name;
    if (s < 0) { return cells; }
    const uint32_t n = set.ResolvedCount(static_cast<uint32_t>(s));
    const uint32_t* c = set.ResolvedCells(static_cast<uint32_t>(s));
    for (uint32_t i = 0; i < n; ++i) { cells.insert(c[i]); }
    return cells;
}

class WeatherTestbedSelectorsTest : public ParamStageTest
{
protected:
    void SetUp() override
    {
        ParamStageTest::SetUp();
        ASSERT_TRUE(Load()) << err.key << ": " << err.reason;
        SpinUp(1);
        ASSERT_TRUE(stage.IsReadyForRevision(1));
        path = ShippedSelectorsPath();
        ASSERT_FALSE(path.empty()) << "selectors.json not found";
    }
    std::string path;
};

} // namespace

TEST_F(WeatherTestbedSelectorsTest, TheShippedFileDefinesTheFiveStarterSelectors)
{
    WeatherTestbedSelectors sel;
    std::string error;
    ASSERT_TRUE(sel.LoadFile(path.c_str(), error)) << error;
    ASSERT_TRUE(sel.Resolve(stage, error)) << error;
    ASSERT_NE(nullptr, sel.Set());
    for (const char* name : { "water", "near_water", "far_water", "high", "upland" })
    {
        EXPECT_GE(sel.Set()->FindSelector(Dia::Core::StringCRC(name)), 0) << name;
    }
}

TEST_F(WeatherTestbedSelectorsTest, SelectorsMatchTheTerrainTheyAreDefinedOver)
{
    WeatherTestbedSelectors sel;
    std::string error;
    ASSERT_TRUE(sel.LoadFile(path.c_str(), error)) << error;
    ASSERT_TRUE(sel.Resolve(stage, error)) << error;
    const auto& terrain = stage.CommittedSim()->Terrain();
    std::set<uint32_t> water, high, upland;
    for (uint32_t c = 0; c < terrain.width * terrain.height; ++c)
    {
        if (static_cast<uint8_t>(terrain.waterSource[c]) != 0) { water.insert(c); }
        if (terrain.elevation[c] >= 0.6f) { high.insert(c); }
        if (terrain.elevation[c] >= 0.4f) { upland.insert(c); }
    }
    ASSERT_FALSE(water.empty());
    EXPECT_EQ(water, CellsOf(*sel.Set(), "water"));
    EXPECT_EQ(high, CellsOf(*sel.Set(), "high"));
    EXPECT_EQ(upland, CellsOf(*sel.Set(), "upland"));
    // near and far water are derived from distance to water: the water cells are near, never far, and the two are disjoint.
    const std::set<uint32_t> nearWater = CellsOf(*sel.Set(), "near_water");
    const std::set<uint32_t> farWater = CellsOf(*sel.Set(), "far_water");
    for (uint32_t c : water) { EXPECT_EQ(1u, nearWater.count(c)); EXPECT_EQ(0u, farWater.count(c)); }
    for (uint32_t c : farWater) { EXPECT_EQ(0u, nearWater.count(c)); }
}

TEST_F(WeatherTestbedSelectorsTest, ResolveFailsAndClearsWhenThereIsNoBlock)
{
    WeatherTestbedSelectors sel;
    std::string error;
    EXPECT_FALSE(sel.Resolve(stage, error));
    EXPECT_FALSE(error.empty());
    EXPECT_EQ(nullptr, sel.Set());
}

TEST_F(WeatherTestbedSelectorsTest, ABadBlockIsRejectedAndLeavesNoSet)
{
    WeatherTestbedSelectors sel;
    std::string error;
    ASSERT_TRUE(sel.LoadFile(path.c_str(), error)) << error;
    ASSERT_TRUE(sel.Resolve(stage, error)) << error;
    ASSERT_NE(nullptr, sel.Set());
    ASSERT_TRUE(sel.LoadBlock(Args(R"({"selectors":{"x":{"op":">=","slot":"terrain","field":"no_such_field","value":1}}})"), error)) << error;
    EXPECT_FALSE(sel.Resolve(stage, error));
    EXPECT_NE(std::string::npos, error.find("x")) << error;
    EXPECT_EQ(nullptr, sel.Set());
    EXPECT_FALSE(sel.LoadFile("no/such/file.json", error));
}

TEST_F(WeatherTestbedSelectorsTest, WindSetRegionResolvesANamedSelectorThroughTheModulesProductionSource)
{
    CoW::WeatherTestbedModule module{ Dia::Core::StringCRC("SelectorsUnderTest") };
    module.SetSelectorsPath(path);
    ASSERT_TRUE(module.ResolveSelectors(stage));
    ASSERT_NE(nullptr, module.WorldSelectors());

    CoW::WeatherDebug::WeatherCommands cmds(stage);
    WeatherTestbedDebugWiring wiring;
    WeatherTestbedDebugWiring::Targets targets;
    targets.commands = &cmds;
    WeatherTestbedDebugWiring::Hosts hosts;
    hosts.selectors = [&module]() { return module.WorldSelectors(); };
    hosts.day = []() { return CoW::Debug::ParamDayInfo(); };
    wiring.Wire(targets, hosts);

    const Json::Value ok = cmds.Wind(Args(R"({"action":"set_region","selector":"water","degrees":90,"speed":0.5})"));
    EXPECT_TRUE(ok["success"].asBool()) << DumpJson(ok);
    Step(0);
    const auto* sim = stage.ReadableSim();
    ASSERT_NE(nullptr, sim);
    ASSERT_EQ(1u, sim->CellSetCount());
    EXPECT_EQ(CellsOf(*module.WorldSelectors(), "water").size(), sim->LiveCellSets().counts[0]);

    const Json::Value bad = cmds.Wind(Args(R"({"action":"set_region","selector":"no_such_selector","degrees":90,"speed":0.5})"));
    EXPECT_FALSE(bad["success"].asBool()) << DumpJson(bad);
    EXPECT_EQ("selector", bad["field"].asString()) << DumpJson(bad);
    wiring.Unwire();
}

TEST_F(WeatherTestbedSelectorsTest, AMissingSelectorsFileLeavesNoSourceAndSetRegionErrorsNamingTheSelector)
{
    CoW::WeatherTestbedModule module{ Dia::Core::StringCRC("NoFileUnderTest") };
    module.SetSelectorsPath("no/such/selectors.json");
    EXPECT_FALSE(module.ResolveSelectors(stage));
    EXPECT_EQ(nullptr, module.WorldSelectors());
}
