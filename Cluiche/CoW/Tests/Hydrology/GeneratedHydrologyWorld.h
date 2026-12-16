// Test helper: generate an S-1 world and assemble its HydrologyTerrain (generate -> BuildHydrologyTerrain), the way
// FreshWorldCarriesTheGeneratedBasinTable does. Everything the terrain needs is copied into it, so the result owns its data
// and the generation session can die when GenerateHydrologyWorld returns.
#pragma once

#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorld/WorldCellFields.h>
#include <DraoiHexWorldHydrology/HydrologyTypes.h>
#include <DraoiHexWorldTerrain/WorldGenSession.h>
#include <DraoiHexWorldTerrain/WorldLayerSource.h>
#include <World/Hydrology/HydrologyTerrainBuilder.h>
#include <World/WorldGen/CoWTesting/CoWTerrainRulesTestHelpers.h>

#include <cstdint>
#include <string>
#include <vector>

namespace CoW
{
namespace Testing
{

struct GeneratedHydrologyWorld
{
    bool ok = false;
    std::string error;                              // why `ok` is false
    uint64_t seed = 0;
    std::string size;                               // the size argument used ("" = generator default)
    Draoi::HexWorld::Hydrology::HydrologyTerrain terrain;
    uint32_t lakeBasins = 0;
    uint32_t nonLakeBasins = 0;
    bool basinsFromLakesOnly = true;                // false for a freshly generated world
};

// Terrain-slot fields read from the generator's own flow_direction / terrain_type / river_mask layers.
struct SessionTerrainFields
{
    std::vector<float> flow, type, river, prot;
    Draoi::HexWorld::WorldCellFields fields;

    static float Read(const void* ctx, uint32_t cell) { return (*static_cast<const std::vector<float>*>(ctx))[cell]; }
    void Reg(const char* name, const std::vector<float>& v)
    {
        Draoi::HexWorld::FieldReader r{};
        r.getFloat = &Read;
        r.ctx = &v;
        fields.Register(Dia::Core::StringCRC("terrain"), Dia::Core::StringCRC(name), r);
    }
    SessionTerrainFields(const Draoi::HexWorld::WorldStructure& w, const Draoi::HexWorld::WorldGenSession& session, std::string& error)
    {
        const uint32_t count = static_cast<uint32_t>(w.CellCount());
        flow.assign(count, 0.0f); type.assign(count, 0.0f); river.assign(count, 0.0f); prot.assign(count, 0.0f);
        const struct { const char* id; std::vector<float>* dst; } layers[] = {
            { "worldgen.flow_direction", &flow }, { "worldgen.terrain_type", &type }, { "worldgen.river_mask", &river } };
        for (const auto& l : layers)
        {
            const Draoi::HexWorld::WorldLayerDesc* d = Draoi::HexWorld::WorldLayerSource::Find(l.id);
            if (d == nullptr) { error = std::string("missing world layer ") + l.id; return; }
            d->read(session, l.dst->data(), count);
        }
        Reg("flow_direction", flow); Reg("terrain_type", type); Reg("is_river", river); Reg("is_protected", prot);
    }
};

// Generates a world for `seed` (size "" keeps the generator default, otherwise e.g. "Small") and builds its terrain.
// `preset` (optional, with `presetDir` = the WorldGen Presets directory) loads that shipped preset before generating, the way
// TestWorldGenLayerGoldens does; nullptr / "default" keeps the generator defaults.
// Generates the world for `seed` into `s` (see GenerateHydrologyWorld for the arguments). False with `error` filled on failure.
inline bool GenerateIntoSession(CoW::WorldGeneration::TestSession& s, uint64_t seed, const std::string& size, const char* preset,
                                const char* presetDir, std::string& error)
{
    Json::Value a(Json::objectValue);
    a["seed"] = static_cast<Json::UInt64>(seed);
    if (!size.empty()) { a["size"] = size; }
    const bool usePreset = preset != nullptr && std::string(preset) != "default";
    if (usePreset)
    {
        s.SetPresetDirectories(presetDir != nullptr ? presetDir : "", "");
        Json::Value sz(Json::objectValue);
        sz["size"] = size.empty() ? "Small" : size;
        if (!s.SetSize(sz)["success"].asBool()) { error = "SetSize failed"; return false; }
        Json::Value p(Json::objectValue);
        p["id"] = preset;
        if (!s.PresetLoad(p)["success"].asBool()) { error = std::string("PresetLoad failed: ") + preset; return false; }
        Json::Value r(Json::objectValue);
        r["seed"] = static_cast<Json::UInt64>(seed);
        if (!s.Regenerate(r)["success"].asBool()) { error = "Regenerate refused"; return false; }
    }
    else if (!s.Set(a)["success"].asBool()) { error = "TestSession::Set failed"; return false; }
    Dia::Maths::RandomStream rng{ 1 };
    for (int i = 0; i < 400 && (s.IsDirty() || s.IsGenerating() || s.Revision() == 0); ++i) { s.Tick(rng); }
    if (s.World().CellCount() <= 0) { error = "generation produced no cells"; return false; }
    return true;
}

inline GeneratedHydrologyWorld GenerateHydrologyWorld(uint64_t seed, const char* size = "Small", const char* preset = nullptr,
                                                      const char* presetDir = nullptr)
{
    GeneratedHydrologyWorld out;
    out.seed = seed;
    out.size = size != nullptr ? size : "";

    CoW::WorldGeneration::TestSession s;
    if (!GenerateIntoSession(s, seed, out.size, preset, presetDir, out.error)) { return out; }
    const Draoi::HexWorld::WorldStructure& w = s.World();

    SessionTerrainFields f(w, s, out.error);
    if (!out.error.empty()) { return out; }
    Dia::Core::Containers::String256 err;
    if (!CoW::Hydrology::BuildHydrologyTerrain(w, f.fields, Draoi::HexWorld::Testing::ShippedBiomeRegistry(), nullptr, out.terrain, err))
    {
        out.error = err.AsCStr();
        return out;
    }
    out.basinsFromLakesOnly = out.terrain.basinsFromLakesOnly;
    for (uint32_t b = 0; b < out.terrain.basins.Size(); ++b)
    {
        if (out.terrain.basins[b].isLake) { ++out.lakeBasins; } else { ++out.nonLakeBasins; }
    }
    out.ok = true;
    return out;
}

} // namespace Testing
} // namespace CoW
