// CoW shipped hydrology data: the sidecar shipped with the game is byte-identical to the copy the Draoi tests read
// (Draoi/HexWorld/DraoiHexWorldHydrology/Testing/Data), so the Draoi suites exercise exactly what CoW ships.
#include <gtest/gtest.h>

#include <DiaCore/Json/external/json/json.h>
#include <DraoiHexWorldHydrology/HydrologyPreset.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestPresets.h>
#include <Shared/WorldSimNames.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace
{
    namespace fs = std::filesystem;

    fs::path FindRepoRoot()
    {
        std::error_code ec;
        fs::path dir = fs::absolute(fs::path(__FILE__), ec).parent_path();
        while (!dir.empty())
        {
            if (fs::exists(dir / "Cluiche/Assets/CoW/Global/Hydrology", ec)) { return dir; }
            if (dir == dir.parent_path()) { break; }
            dir = dir.parent_path();
        }
        return {};
    }

    std::string ReadText(const fs::path& p)
    {
        std::ifstream in(p, std::ios::binary);
        std::stringstream ss;
        ss << in.rdbuf();
        return ss.str();
    }
}

TEST(CoWHydrologyShipped, SidecarIsByteIdenticalToTheDraoiTestingCopy)
{
    const fs::path root = FindRepoRoot();
    ASSERT_FALSE(root.empty());
    const std::string shipped = ReadText(root / "Cluiche/Assets/CoW/Global/Hydrology/hydro_parameters.schema.json");
    const std::string copy    = ReadText(root / "Draoi/HexWorld/DraoiHexWorldHydrology/Testing/Data/hydro_parameters.schema.json");
    ASSERT_FALSE(shipped.empty());
    EXPECT_EQ(shipped, copy);
}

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

TEST(CoWHydrologyShipped, EachPresetLoadsWithMatchingNameAndFormat)
{
    for (const char* id : kShippedHydroPresets)
    {
        ShippedHydro h;
        LoadShippedHydro(std::string("Global/Hydrology/Presets/") + id + ".hydro_preset.json", h);
        EXPECT_TRUE(h.loaded) << id << ": " << h.error;
        EXPECT_EQ(h.format, "draoi.hydro_preset") << id;
        EXPECT_STREQ(h.preset.name.AsCStr(), id);
    }
}

TEST(CoWHydrologyShipped, PresetLengthsAreSane)
{
    ShippedHydro melt, fords, wet, ice;
    LoadShippedHydro("Global/Hydrology/Presets/melt_pulse.hydro_preset.json", melt);
    LoadShippedHydro("Global/Hydrology/Presets/flash_flood_fords.hydro_preset.json", fords);
    LoadShippedHydro("Global/Hydrology/Presets/wet_then_dry.hydro_preset.json", wet);
    LoadShippedHydro("Global/Hydrology/Presets/ice_age.hydro_preset.json", ice);
    ASSERT_TRUE(melt.loaded) << melt.error;
    ASSERT_TRUE(fords.loaded) << fords.error;
    ASSERT_TRUE(wet.loaded) << wet.error;
    ASSERT_TRUE(ice.loaded) << ice.error;
    EXPECT_GT(melt.preset.TotalWeeks(), 0u);
    EXPECT_LE(melt.preset.TotalWeeks(), 52u);
    EXPECT_EQ(fords.preset.TotalWeeks(), 22u);
    EXPECT_GT(wet.preset.TotalWeeks(), 52u);
    EXPECT_LE(wet.preset.TotalWeeks(), Draoi::HexWorld::Hydrology::kMaxPresetWeeks);
    EXPECT_GT(ice.preset.TotalWeeks(), 1040u);
    EXPECT_LE(ice.preset.TotalWeeks(), Draoi::HexWorld::Hydrology::kMaxPresetWeeks);
}

// The Draoi tests read inline copies of the shipped presets (Testing/HydrologyTestPresets.h); this keeps them from drifting.
TEST(CoWHydrologyShipped, InlineTestPresetsEqualShippedFiles)
{
    namespace H = Draoi::HexWorld::Hydrology;
    const fs::path root = FindRepoRoot();
    ASSERT_FALSE(root.empty());
    const struct { const char* id; const char* inlineJson; } cases[] = {
        { "melt_pulse", H::kMeltPulseJson }, { "wet_then_dry", H::kWetThenDryJson },
        { "ice_age", H::kIceAgeJson }, { "flash_flood_fords", H::kFlashFloodFordsJson } };
    for (const auto& c : cases)
    {
        const std::string text = ReadText(root / "Cluiche/Assets/CoW/Global/Hydrology/Presets" / (std::string(c.id) + ".hydro_preset.json"));
        ASSERT_FALSE(text.empty()) << c.id;
        Json::Value shipped, inlined;
        Json::Reader r1, r2;
        ASSERT_TRUE(r1.parse(text, shipped)) << c.id;
        ASSERT_TRUE(r2.parse(c.inlineJson, inlined)) << c.id;
        EXPECT_TRUE(shipped == inlined) << c.id << " inline constant drifted from the shipped file";
    }
}
