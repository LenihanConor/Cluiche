// Test helpers for the weather verdict until a baked bundle source serves coast_range and dry_interior: two hand-built
// worlds behind WeatherStubWorldSource, a preset resolver over the shipped preset files, and the shipped parameter sidecar
// loaded through the real parameter store (no compiled fallback). Replace StubWorlds with the bundle source when it exists.
#pragma once

#include <World/Weather/WeatherParameterStore.h>
#include <Testbeds/WeatherTestbed/WeatherTestbedRunTable.h>

#include <DiaCore/Json/external/json/json.h>
#include <DraoiHexWorld/BiomeRegistry.h>
#include <DraoiHexWorldSimRunner/Adapters/Weather/WeatherAdapter.h>
#include <DraoiHexWorldSimRunner/Testing/WeatherStubWorldSource.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>
#include <DraoiHexWorldWeather/InfluenceKindCatalogue.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestTerrains.h>
#include <DraoiHexWorldWeather/WeatherPreset.h>
#include <DiaGeometry2D/Grid/HexTopology.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace CoW {
namespace WeatherTestbed {
namespace Testing {

// A file under Cluiche/Assets/CoW, found by walking up from this header to the repo root. Empty when not found.
inline std::string FindShippedAsset(const char* relative)
{
    std::error_code ec;
    std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
    while (!dir.empty())
    {
        const std::filesystem::path candidate = dir / "Cluiche/Assets/CoW" / relative;
        if (std::filesystem::is_regular_file(candidate, ec)) { return candidate.string(); }
        const std::filesystem::path parent = dir.parent_path();
        if (parent == dir) { break; }
        dir = parent;
    }
    return std::string();
}

// The shipped weather sidecar bound to WeatherParameters. False with `error` set on any fault.
inline bool LoadShippedWeatherParameters(const Draoi::HexWorld::BiomeRegistry& registry,
                                         Draoi::HexWorld::Weather::WeatherParameters& out, std::string& error)
{
    const std::string path = FindShippedAsset("Global/Weather/weather_parameters.schema.json");
    if (path.empty())
    {
        error = "weather_parameters.schema.json not found under Cluiche/Assets/CoW";
        return false;
    }
    CoW::Weather::FileSidecarSource source(path);
    CoW::Weather::WeatherParameterStore store;
    CoW::Weather::ParamError perr;
    if (!store.Load(source, registry, perr))
    {
        error = std::string(perr.key) + ": " + perr.reason;
        return false;
    }
    store.Snapshot(out);
    return true;
}

// The shipped influence kind catalogue (Global/Weather/influence_kinds.json over its sidecar), for runs that drop a storm
// influence. False with `error` set on any fault.
inline bool LoadShippedInfluenceKinds(Draoi::HexWorld::Weather::InfluenceKindCatalogue& out, std::string& error)
{
    auto readJson = [&error](const char* relative, Json::Value& doc) {
        const std::string path = FindShippedAsset(relative);
        if (path.empty()) { error = std::string(relative) + " not found under Cluiche/Assets/CoW"; return false; }
        std::ifstream in(path, std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();
        Json::Reader reader;
        if (!reader.parse(text.str(), doc)) { error = std::string(relative) + " is not valid JSON"; return false; }
        return true;
    };
    Json::Value data, sidecar;
    if (!readJson("Global/Weather/influence_kinds.json", data) || !readJson("Global/Weather/influence_kinds.schema.json", sidecar)) { return false; }
    Draoi::HexWorld::Weather::InfluenceKindError kerr;
    if (!out.Load(data, sidecar, "influence_kinds.json", kerr))
    {
        error = kerr.Message().AsCStr();
        return false;
    }
    return true;
}

// Two hand-built worlds (the coast-and-ridge world at two sizes) and the shipped presets resolved over them. A world is told
// apart by its width, so the two sizes must differ.
class StubWorlds final : public Draoi::HexWorld::SimRunner::Weather::IWeatherPresetResolver
{
public:
    static constexpr uint32_t kCoastWidth = 40;
    static constexpr uint32_t kDryWidth = 48;
    static constexpr uint32_t kHeight = 24;

    StubWorlds()
        : mCoast(Draoi::HexWorld::Weather::Testing::MakeCoastRange(kCoastWidth, kHeight)),
          mDry(Draoi::HexWorld::Weather::Testing::MakeCoastRange(kDryWidth, kHeight))
    {
        SquashLatitudes(mCoast.terrain);
        SquashLatitudes(mDry.terrain);
        mSource.AddWorld(kWorldCoastRange, mCoast.terrain);
        mSource.AddWorld(kWorldDryInterior, mDry.terrain);
    }

    Draoi::HexWorld::SimRunner::Weather::Testing::WeatherStubWorldSource& Source() { return mSource; }
    const Draoi::HexWorld::Weather::WeatherTerrain& CoastTerrain() const { return mCoast.terrain; }

    bool Resolve(Dia::Core::StringCRC presetId, const Draoi::HexWorld::Weather::WeatherTerrain& terrain,
                 const Draoi::HexWorld::Weather::WeatherPreset*& preset, const Draoi::HexWorld::CellSelectorSet*& resolved,
                 Draoi::HexWorld::SimRunner::AdapterError& err) override
    {
        const auto& world = terrain.width == kDryWidth ? mDry : mCoast;
        const std::string relative = std::string("Global/Weather/Presets/") + presetId.AsChar() + ".weather_preset.json";
        const std::string path = FindShippedAsset(relative.c_str());
        if (path.empty()) { return Fail(err, "preset file not found: " + relative); }

        std::ifstream in(path, std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();
        Json::Value doc;
        Json::Reader reader;
        if (!reader.parse(text.str(), doc)) { return Fail(err, "preset file is not valid JSON: " + relative); }

        Draoi::HexWorld::Weather::PresetError perr;
        if (!Draoi::HexWorld::Weather::LoadWeatherPreset(doc, *world.fields, mPreset, perr))
        {
            return Fail(err, std::string("preset ") + presetId.AsChar() + ": " + perr.key.AsCStr() + ": " + perr.reason.AsCStr());
        }
        Draoi::HexWorld::SelectorError serr;
        const Dia::Geometry2D::HexTopology topology(static_cast<int>(terrain.width), static_cast<int>(terrain.height));
        if (!mPreset.selectors.Resolve(*world.fields, topology, serr))
        {
            return Fail(err, std::string("preset ") + presetId.AsChar() + ": " + serr.reason.AsCStr());
        }
        preset = &mPreset;
        resolved = &mPreset.selectors;
        return true;
    }

private:
    // The test terrain spans pole to pole, which puts the mountain band at a mean latitude too cold to melt in spring.
    // Squash it to a temperate-to-warm band so the seasonal checks have a plausible world to run on.
    static constexpr float kLatLow = 0.05f, kLatHigh = 0.45f;
    static void SquashLatitudes(Draoi::HexWorld::Weather::WeatherTerrain& t)
    {
        for (unsigned int i = 0; i < t.latitude.Size(); ++i) t.latitude[i] = kLatLow + (kLatHigh - kLatLow) * t.latitude[i];
    }
    static bool Fail(Draoi::HexWorld::SimRunner::AdapterError& err, const std::string& message)
    {
        err.message.SetText(message.c_str());
        return false;
    }

    Draoi::HexWorld::Weather::Testing::CoastRange                         mCoast;
    Draoi::HexWorld::Weather::Testing::CoastRange                         mDry;
    Draoi::HexWorld::SimRunner::Weather::Testing::WeatherStubWorldSource mSource;
    Draoi::HexWorld::Weather::WeatherPreset                              mPreset;
};

}  // namespace Testing
}  // namespace WeatherTestbed
}  // namespace CoW
