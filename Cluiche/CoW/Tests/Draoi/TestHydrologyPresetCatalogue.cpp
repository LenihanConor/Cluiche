#include <gtest/gtest.h>

#include <DiaCore/Json/external/json/json.h>
#include <DraoiHexWorldHydrology/HydrologyPreset.h>
#include <Shared/WorldSimNames.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace
{
    struct ShippedHydro
    {
        bool loaded = false;
        std::string format;
        std::string error;
        Draoi::HexWorld::Hydrology::HydrologyPreset preset;
    };

    void LoadShippedHydro(const std::string& relativeUnderAssets, ShippedHydro& out)
    {
        namespace fs = std::filesystem;
        std::error_code ec;
        fs::path dir = fs::absolute(fs::path(__FILE__), ec).parent_path();
        fs::path file;
        while (!dir.empty())
        {
            const fs::path candidate = dir / "Cluiche/Assets/CoW" / relativeUnderAssets;
            if (fs::is_regular_file(candidate, ec)) { file = candidate; break; }
            if (dir == dir.parent_path()) { break; }
            dir = dir.parent_path();
        }
        if (file.empty()) { out.error = "file not found: " + relativeUnderAssets; return; }
        std::ifstream in(file, std::ios::binary);
        std::stringstream ss;
        ss << in.rdbuf();
        Json::Value doc;
        Json::Reader reader;
        if (!reader.parse(ss.str(), doc)) { out.error = "json parse failed"; return; }
        out.format = doc["format"].asString();
        Draoi::HexWorld::Hydrology::PresetError err;
        out.loaded = Draoi::HexWorld::Hydrology::LoadHydrologyPreset(doc, out.preset, err);
        if (!out.loaded) { out.error = std::string(err.key.AsCStr()) + ": " + err.reason.AsCStr(); }
    }

    const char* const kShippedHydroPresets[] = { "melt_pulse", "wet_then_dry", "ice_age", "flash_flood_fords" };
}

// AC 31: every shipped preset resolves through the shared name helpers and loads with the helper's format.
TEST(HydrologyPresetCatalogue, ShippedPresetsResolveThroughNameHelpersAndLoad)
{
    const CoW::World::Name format = CoW::World::PresetFormat(CoW::World::kHydro);
    ASSERT_STRNE(format.text, "");
    for (const char* id : kShippedHydroPresets)
    {
        const CoW::World::Name path = CoW::World::PresetPath(CoW::World::kHydro, id);
        ASSERT_STRNE(path.text, "") << id;
        ShippedHydro h;
        LoadShippedHydro(path.text, h);
        EXPECT_TRUE(h.loaded) << id << ": " << h.error;
        EXPECT_EQ(h.format, std::string(format.text)) << id;
        EXPECT_STREQ(h.preset.name.AsCStr(), id);
    }
}
