// CoW shipped weather data end to end (DraoiTestDatasets Feature 4): every CoW weather preset parses, resolves and applies
// over a world generated from the shipped terrain data, and one golden protects the result of 52 weeks from the shipped
// weather parameters plus one preset. Golden: Cluiche/CoW/Tests/Golden/weather_pipeline.golden.json.
// Re-baseline after an intended change (single process, NO --shards: shards race on the golden file):
//   $env:DIA_UPDATE_GOLDEN = "1"; dia run googletest --layer cow --filter="CoWWeatherGolden*"; Remove-Item Env:DIA_UPDATE_GOLDEN
#include <gtest/gtest.h>
#include <DiaMaths/Core/RandomStream.h>   // before module headers: windows.h defines min/max macros

#include <DiaCellLayers/Testing/CellLayerGolden.h>
#include <DiaCore/Json/external/json/json.h>
#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DraoiHexWorld/WorldCellFields.h>
#include <DraoiHexWorldTerrain/Testing/WorldJsonTestWorlds.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestTerrains.h>
#include <DraoiHexWorldWeather/WeatherPreset.h>
#include <DraoiHexWorldWeather/WeatherPresetApply.h>
#include <DraoiHexWorldWeather/WeatherSimulation.h>
#include <World/Weather/WeatherParameterStore.h>
#include <World/Weather/WeatherTerrainBuilder.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace
{
    using namespace Draoi::HexWorld;
    using namespace Draoi::HexWorld::Weather;
    namespace T = Draoi::HexWorld::Testing;
    namespace WT = Draoi::HexWorld::Weather::Testing;
    namespace Golden = Dia::CellLayers::Testing;
    namespace fs = std::filesystem;

    const char* const kPresets[] = { "coastal_storm", "rain_shadow", "winter_snow", "spring_melt", "drought" };

    fs::path FindRepoRoot()
    {
        std::error_code ec;
        fs::path dir = fs::absolute(fs::path(__FILE__), ec).parent_path();
        while (!dir.empty())
        {
            if (fs::exists(dir / "Cluiche/Assets/CoW/Global/Weather/Presets", ec)) { return dir; }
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

    std::string PresetText(const char* name)
    {
        return ReadText(FindRepoRoot() / "Cluiche/Assets/CoW/Global/Weather/Presets" / (std::string(name) + ".weather_preset.json"));
    }

    Json::Value Parse(const std::string& text)
    {
        Json::Value v;
        Json::Reader reader;
        EXPECT_TRUE(reader.parse(text, v));
        return v;
    }

    // The same terrain-slot readers the weather stage registers for preset selectors.
    float Elevation(const void* c, uint32_t i) { return static_cast<const WeatherTerrain*>(c)->elevation[i]; }
    float Latitude(const void* c, uint32_t i)  { return static_cast<const WeatherTerrain*>(c)->latitude[i]; }
    float Water(const void* c, uint32_t i)
    {
        return static_cast<float>(static_cast<uint8_t>(static_cast<const WeatherTerrain*>(c)->waterSource[i]));
    }

    struct ShippedWorld
    {
        WeatherTerrain  terrain;
        WeatherParameters params;
        WorldCellFields fields;
        CoW::Weather::FileSidecarSource source{ (FindRepoRoot() / "Cluiche/Assets/CoW/Global/Weather/weather_parameters.schema.json").string() };
        CoW::Weather::WeatherParameterStore store;

        bool Build()
        {
            const WorldStructure world = T::GenerateWorld(1);
            if (!CoW::Weather::BuildWeatherTerrain(world, terrain)) { return false; }
            CoW::Weather::ParamError err;
            if (!store.Load(source, T::ShippedBiomeRegistry(), err)) { ADD_FAILURE() << err.key << ": " << err.reason; return false; }
            store.Snapshot(params);
            FieldReader r{};
            r.ctx = &terrain;
            const Dia::Core::StringCRC slot("terrain");
            r.getFloat = &Elevation; fields.Register(slot, Dia::Core::StringCRC("elevation"), r);
            r.getFloat = &Latitude;  fields.Register(slot, Dia::Core::StringCRC("latitude"), r);
            r.getFloat = &Water;     fields.Register(slot, Dia::Core::StringCRC("water_source"), r);
            return true;
        }

        // Loads, resolves and applies one preset into `sim`; false (with a failure message) on any step.
        bool LoadResolveApply(const char* name, WeatherSimulation& sim, WeatherPreset& preset)
        {
            return LoadResolveApply(name, sim, preset, fields, terrain);
        }

        bool LoadResolveApply(const char* name, WeatherSimulation& sim, WeatherPreset& preset, WorldCellFields& cellFields,
                              const WeatherTerrain& onTerrain)
        {
            PresetError perr;
            if (!LoadWeatherPreset(Parse(PresetText(name)), cellFields, preset, perr))
            {
                ADD_FAILURE() << name << " load: " << perr.key.AsCStr() << ": " << perr.reason.AsCStr();
                return false;
            }
            SelectorError serr;
            const Dia::Geometry2D::HexTopology topo(static_cast<int>(onTerrain.width), static_cast<int>(onTerrain.height));
            if (!preset.selectors.Resolve(cellFields, topo, serr))
            {
                ADD_FAILURE() << name << " resolve: " << serr.reason.AsCStr();
                return false;
            }
            const Draoi::HexWorld::Weather::PresetResult r = ApplyPreset(sim, preset, params, T::ShippedBiomeRegistry(), preset.selectors, nullptr);
            if (!r.ok) { ADD_FAILURE() << name << " apply: " << r.error.key.AsCStr() << ": " << r.error.reason.AsCStr(); }
            return r.ok;
        }
    };

    std::vector<Golden::GoldenLayerInput> Inputs(const WeatherFields& f)
    {
        auto in = [](const char* name, const Dia::Core::Containers::DynamicArray<float>& a)
        {
            return Golden::GoldenLayerInput{ name, a.Size() > 0 ? &a[0u] : nullptr, a.Size() };
        };
        return {
            in("weather.moisture", f.moisture), in("weather.temperature", f.temperature), in("weather.pressure", f.pressure),
            in("weather.wind_direction", f.windDirection), in("weather.wind_speed", f.windSpeed),
            in("weather.precipitation", f.precipitation), in("weather.cloud_cover", f.cloudCover),
            in("weather.water_to_ground", f.waterToGround), in("weather.snow_pack", f.snowPack),
            in("weather.pressure_anomaly", f.pressureAnomaly) };
    }

    Season SeasonOf(uint32_t week) { return static_cast<Season>((week / 13u) % 4u); }
}

// Every shipped preset applies on the generated seed-1 world (an ocean-ringed island, where a wind direction resolved
// from selector geometry cancels out, so the shipped presets use fixed angles).
TEST(CoWWeatherPresets, EveryShippedPresetParsesResolvesAndApplies)
{
    ShippedWorld w;
    ASSERT_TRUE(w.Build());
    for (const char* name : kPresets)
    {
        SCOPED_TRACE(name);
        WeatherSimulation sim;
        ASSERT_TRUE(sim.Initialise(w.terrain, w.params, T::ShippedBiomeRegistry(), nullptr));
        WeatherPreset preset;
        EXPECT_TRUE(w.LoadResolveApply(name, sim, preset));
        EXPECT_STREQ(name, preset.name.AsCStr());
    }
}

TEST(CoWWeatherPresets, MalformedPresetCopiesFail)
{
    ShippedWorld w;
    ASSERT_TRUE(w.Build());
    PresetError err;
    WeatherPreset p;
    // Wrong format id.
    std::string text = PresetText("coastal_storm");
    size_t at = text.find("draoi.weather_preset");
    ASSERT_NE(std::string::npos, at);
    text.replace(at, 18, "cow.other_preset");
    EXPECT_FALSE(LoadWeatherPreset(Parse(text), w.fields, p, err));
    // A fill that names a selector the file never declares.
    text = PresetText("coastal_storm");
    at = text.find("\"where\": \"near_water\"");
    ASSERT_NE(std::string::npos, at);
    text.replace(at, 21, "\"where\": \"no_such_selector\"");
    WeatherPreset p2;
    EXPECT_FALSE(LoadWeatherPreset(Parse(text), w.fields, p2, err));
    // Not an object at all.
    WeatherPreset p3;
    EXPECT_FALSE(LoadWeatherPreset(Json::Value(Json::arrayValue), w.fields, p3, err));
}

TEST(CoWWeatherGolden, ShippedTerrainParametersAndPresetMatchTheGolden)
{
    const fs::path root = FindRepoRoot();
    ASSERT_FALSE(root.empty());
    ShippedWorld w;
    ASSERT_TRUE(w.Build());
    WeatherSimulation sim;
    ASSERT_TRUE(sim.Initialise(w.terrain, w.params, T::ShippedBiomeRegistry(), nullptr));
    WeatherPreset preset;
    ASSERT_TRUE(w.LoadResolveApply("rain_shadow", sim, preset));

    HydrologyInputs hydro;
    hydro.Resize(static_cast<uint32_t>(w.terrain.elevation.Size()));
    hydro.present = false;
    InfluenceSnapshot influences;
    Dia::ParallelExecutor::SerialExecutor serial;
    for (uint32_t week = 0; week < 52; ++week)
    {
        sim.Step(w.params, week == 0 ? preset.season : SeasonOf(week), week % 52, T::ShippedBiomeRegistry(), nullptr, hydro,
                 influences, serial);
    }

    const Golden::GoldenStore store(root / "Cluiche/CoW/Tests/Golden/weather_pipeline.golden.json",
                                    root / "Cluiche/out/CoW/golden-dumps", Golden::UpdateRequested());
    const Golden::GoldenResult r = store.Check("rain_shadow/seed1/default/52w", Inputs(sim.Fields()));
    std::string text;
    for (const std::string& line : r.report) { text += line + "\n"; }
    EXPECT_TRUE(r.outcome == Golden::GoldenOutcome::Match || r.outcome == Golden::GoldenOutcome::Updated) << text;
}

TEST(CoWWeatherGolden, UpdateModeIsNotActiveDuringNormalRuns)
{
    EXPECT_FALSE(Golden::UpdateRequested()) << "DIA_UPDATE_GOLDEN is set; unset it after re-baselining";
}

// Shipped weather packs (Living Weather row 8): each validates against the shipped sidecar, overrides only its own keys,
// and the testbed's WeatherModule config names the Wild pack.
namespace
{
    bool LoadPackedParams(const char* pack, WeatherParameters& plain, WeatherParameters& packed)
    {
        CoW::Weather::FileSidecarSource source{ (FindRepoRoot() / "Cluiche/Assets/CoW/Global/Weather/weather_parameters.schema.json").string() };
        CoW::Weather::WeatherParameterStore store;
        CoW::Weather::ParamError err;
        if (!store.Load(source, T::ShippedBiomeRegistry(), err)) { ADD_FAILURE() << err.key << ": " << err.reason; return false; }
        store.Snapshot(plain);
        std::vector<std::string> warnings;
        const Json::Value doc = Parse(ReadText(FindRepoRoot() / "Cluiche/Assets/CoW/Global/Weather/Packs" / (std::string(pack) + ".weather.json")));
        if (!store.ApplyPack(doc, &warnings, err)) { ADD_FAILURE() << pack << ": " << err.key << ": " << err.reason; return false; }
        // A hand-authored pack carries no schema hash, so the lenient "basedOn" staleness warning is expected; anything else is a bug.
        for (const std::string& w : warnings) { EXPECT_NE(std::string::npos, w.find("basedOn")) << pack << " pack warning: " << w; }
        store.Snapshot(packed);
        return true;
    }
}

TEST(CoWWeatherPacks, WildPackAppliesCleanlyAndOverridesOnlyItsKeys)
{
    WeatherParameters plain, wild;
    ASSERT_TRUE(LoadPackedParams("wild", plain, wild));
    EXPECT_FLOAT_EQ(wild.stormRateStormy, 1.0f);   // row 10: 1.2 saturated the cap of 6 active, flattening the seasons
    EXPECT_FLOAT_EQ(wild.stormRateCalm, 0.05f);
    EXPECT_EQ(wild.stormMaxActive, 6);
    EXPECT_FLOAT_EQ(wild.frontsAmplitude, 0.15f);
    EXPECT_EQ(wild.stormRadius, plain.stormRadius);
    EXPECT_EQ(wild.stormPeakDay, plain.stormPeakDay);
    EXPECT_FLOAT_EQ(wild.windAnomalyPull, plain.windAnomalyPull);
    EXPECT_FLOAT_EQ(wild.frontsRainShare, plain.frontsRainShare);
}

TEST(CoWWeatherPacks, CalmPackAppliesCleanlyAndIsQuieterThanTheDefaults)
{
    WeatherParameters plain, calm;
    ASSERT_TRUE(LoadPackedParams("calm", plain, calm));
    EXPECT_FLOAT_EQ(calm.stormRateStormy, 0.15f);
    EXPECT_EQ(calm.stormMaxActive, 1);
    EXPECT_LT(calm.stormRateStormy, plain.stormRateStormy);
    EXPECT_LT(calm.frontsAmplitude, plain.frontsAmplitude);
}

TEST(CoWWeatherPacks, TheWeatherTestbedConfigNamesTheWildPackAndTheCatalogueRegistersBoth)
{
    const std::string app = ReadText(FindRepoRoot() / "Cluiche/Assets/CoW/Stages/WeatherTestbed/misc/ApplicationFlow/weather_testbed.diaapp");
    EXPECT_NE(std::string::npos, app.find("\"packs\": [\"json.weather_pack_wild\"]"));
    const std::string cat = ReadText(FindRepoRoot() / "Cluiche/Assets/CoW/assets.catalogue.json");
    EXPECT_NE(std::string::npos, cat.find("\"json.weather_pack_wild\""));
    EXPECT_NE(std::string::npos, cat.find("\"json.weather_pack_calm\""));
}
