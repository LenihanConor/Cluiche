// Test helper for the weather verdict on the SHIPPED baked test worlds (coast_range, dry_interior): each baked .wld.json is
// imported, turned into a WeatherTerrain and served by id behind WeatherStubWorldSource; presets resolve over the real terrain.
// Replaces StubWorlds for the verdict once HexWorldTestWorlds is baked. No latitude squash: the bake owns its latitudes.
#pragma once

#include <World/WorldGen/Testing/WorldJsonTestWorlds.h>   // first: pulls the test import context
#include <World/Weather/WeatherTerrainBuilder.h>
#include <Testbeds/WeatherTestbed/Testing/WeatherTestbedStubWorlds.h>

#include <DraoiHexWorld/WorldCellFields.h>
#include <DraoiHexWorldTerrain/WorldJson.h>

#include <fstream>
#include <memory>
#include <sstream>
#include <string>

namespace CoW {
namespace WeatherTestbed {
namespace Testing {

class RealWorlds final : public Draoi::HexWorld::SimRunner::Weather::IWeatherPresetResolver
{
public:
    // False with `error` set when a baked file is missing, fails to import or does not convert.
    bool Load(std::string& error)
    {
        return LoadOne(kWorldCoastRange, mCoast, error) && LoadOne(kWorldDryInterior, mDry, error);
    }

    Draoi::HexWorld::SimRunner::Weather::Testing::WeatherStubWorldSource& Source() { return mSource; }
    const Draoi::HexWorld::Weather::WeatherTerrain& CoastTerrain() const { return mCoast.terrain; }

    bool Resolve(Dia::Core::StringCRC presetId, const Draoi::HexWorld::Weather::WeatherTerrain& terrain,
                 const Draoi::HexWorld::Weather::WeatherPreset*& preset, const Draoi::HexWorld::CellSelectorSet*& resolved,
                 Draoi::HexWorld::SimRunner::AdapterError& err) override
    {
        // Both baked worlds are the same size; their generation seeds tell them apart.
        const World& world = terrain.worldSeed == mDry.terrain.worldSeed ? mDry : mCoast;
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
    struct World
    {
        Draoi::HexWorld::Weather::WeatherTerrain terrain;
        std::unique_ptr<Draoi::HexWorld::WorldCellFields> fields;
    };

    static float Elevation(const void* c, uint32_t i) { return static_cast<const Draoi::HexWorld::Weather::WeatherTerrain*>(c)->elevation[i]; }
    static float Latitude(const void* c, uint32_t i)  { return static_cast<const Draoi::HexWorld::Weather::WeatherTerrain*>(c)->latitude[i]; }
    static float Water(const void* c, uint32_t i)
    {
        return static_cast<float>(static_cast<uint8_t>(static_cast<const Draoi::HexWorld::Weather::WeatherTerrain*>(c)->waterSource[i]));
    }

    bool LoadOne(const char* id, World& out, std::string& error)
    {
        const std::string path = FindShippedAsset((std::string("Global/WorldGen/Baked/") + id + ".wld.json").c_str());
        if (path.empty()) { error = std::string("baked world not found: ") + id; return false; }
        std::ifstream in(path, std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();

        Draoi::HexWorld::WorldStructure world;
        const auto r = Draoi::HexWorld::ImportWorldText(text.str(), CoW::WorldGeneration::Testing::TestImportContext(), world);
        if (!r.ok) { error = std::string(id) + ": import failed: " + r.error.field + ": " + r.error.message; return false; }
        if (!CoW::Weather::BuildWeatherTerrain(world, out.terrain)) { error = std::string(id) + ": not convertible to weather terrain"; return false; }

        out.fields = std::make_unique<Draoi::HexWorld::WorldCellFields>();
        Draoi::HexWorld::FieldReader reader{};
        reader.ctx = &out.terrain;   // `out` is a member, so the address is stable for this object's life
        const Dia::Core::StringCRC slot("terrain");
        reader.getFloat = &Elevation; out.fields->Register(slot, Dia::Core::StringCRC("elevation"), reader);
        reader.getFloat = &Latitude;  out.fields->Register(slot, Dia::Core::StringCRC("latitude"), reader);
        reader.getFloat = &Water;     out.fields->Register(slot, Dia::Core::StringCRC("water_source"), reader);

        mSource.AddWorld(id, out.terrain);
        return true;
    }
    static bool Fail(Draoi::HexWorld::SimRunner::AdapterError& err, const std::string& message)
    {
        err.message.SetText(message.c_str());
        return false;
    }

    World mCoast;
    World mDry;
    Draoi::HexWorld::SimRunner::Weather::Testing::WeatherStubWorldSource mSource;
    Draoi::HexWorld::Weather::WeatherPreset                              mPreset;
};

}  // namespace Testing
}  // namespace WeatherTestbed
}  // namespace CoW
