#pragma once
// Test helpers for the shared test-world bake (TestWorldBaker, TestWorldCommands): a hand-built world that passes every
// precheck, a counting ITerrainBaker fake, and a temp `source` tree seeded with the REAL catalogue and the shipped
// bundle files (so the existing records and their ownership are the ones production sees).
#include <World/AssetBundle/SaveCoordinator.h>
#include <World/AssetBundle/TerrainBaker.h>
#include <World/AssetBundle/Testing/TempSourceBuilder.h>
#include <World/AssetBundle/TestWorldBaker.h>

#include <DraoiHexWorld/CellVocabulary.h>
#include <DraoiHexWorld/WorldStructure.h>

#include <TestPaths.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace CoW::Testing {

namespace TestWorldRig {

inline std::string ReadFile(const std::string& path)
{
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

inline void WriteFile(const std::string& path, const std::string& text)
{
    std::filesystem::create_directories(std::filesystem::path(path).parent_path());
    std::ofstream f(path, std::ios::binary);
    f << text;
}

// 30x20, ocean in columns 0..11 (240 cells), land elsewhere at elevation 0 (lowland), a ridge row at y = 10 from
// column 15 to 25 (elevation 0.7), every cell at `latitude`. At latitude 0.30 the prevailing wind is north (not a tie), so the
// row ridge is crossed with lowlands downwind; every one of the five prechecks passes. withOcean=false makes it all land
// (ocean_present and the coast band fail); withRidge=false removes the ridge.
inline Draoi::HexWorld::WorldStructure MakeBakeableWorld(float latitude = 0.30f, bool withOcean = true, bool withRidge = true)
{
    using namespace Draoi::HexWorld;
    WorldStructure ws;
    ws.Resize({30, 20});
    for (int y = 0; y < 20; ++y)
        for (int x = 0; x < 30; ++x)
        {
            Cell& c = ws.At(x, y);
            const bool ocean = withOcean && x < 12;
            c.waterSource = ocean ? WaterSource::Ocean : WaterSource::None;
            c.landmass = ocean ? 0 : 1;
            c.latitude = latitude;
            c.elevation = 0.0f;
        }
    if (withRidge)
        for (int x = 15; x <= 25; ++x)
        {
            Cell& c = ws.At(x, 10);
            c.terrainFlags = static_cast<uint8_t>(c.terrainFlags | TerrainFlag::Ridge);
            c.elevation = 0.7f;
        }
    return ws;
}

// Writes a tiny valid `.wld.json`; counts calls. accepted=false behaves as "no accepted world".
struct CountingTerrainBaker : ITerrainBaker
{
    bool accepted = true;
    std::string text = "{\"format\":\"cow.world\",\"version\":1,\"cells\":[1,2,3]}";
    int calls = 0;
    bool HasAcceptedWorld() const override { return accepted; }
    int CellCount() const override { return 600; }
    bool Bake(const std::string& path, std::string&) override
    {
        ++calls;
        WriteFile(path, text);
        return true;
    }
};

// Removes the catalogue record whose "id" is `recordId` (a flat object, no nested braces before its closing brace).
inline std::string StripRecord(std::string text, const std::string& recordId)
{
    const size_t idPos = text.find("\"id\": \"" + recordId + "\"");
    if (idPos == std::string::npos) return text;
    const size_t open = text.rfind('{', idPos);
    size_t close = text.find('}', idPos);
    if (open == std::string::npos || close == std::string::npos) return text;
    ++close;
    // swallow the separating comma: trailing one if present, else the leading one
    auto isWs = [](char c) { return c == ' ' || c == '\r' || c == '\n' || c == '\t'; };
    size_t after = close;
    while (after < text.size() && isWs(text[after])) ++after;
    if (after < text.size() && text[after] == ',')
    {
        text.erase(open, after + 1 - open);
        return text;
    }
    size_t before = open;
    while (before > 0 && isWs(text[before - 1])) --before;
    if (before > 0 && text[before - 1] == ',') --before; // the leading comma
    text.erase(before, close - before);
    return text;
}

// A temp source root with assets.catalogue.json = the real catalogue and Global/Worlds/{coast_range,dry_interior}.cowworld
// = the shipped bundle files (the committed, hand-authored recipe bundles with game-owned records).
// The shipped catalogue now carries the first bake's `cow.world_<id>` records; the seeded copy drops them so every test
// starts from the pre-bake state (no baked record, no baked file) and exercises the first-bake path.
struct SourceTree
{
    TempSourceBuilder tmp;

    explicit SourceTree(const char* name) : tmp(name)
    {
        std::string catalogue = ReadFile(Dia::Testing::RepoPath("Cluiche/Assets/CoW/assets.catalogue.json").generic_string());
        for (const char* id : { "coast_range", "dry_interior" })
            catalogue = StripRecord(catalogue, std::string("cow.world_") + id);
        WriteFile(tmp.Path("assets.catalogue.json"), catalogue);
        for (const char* id : { "coast_range", "dry_interior" })
        {
            const std::string rel = std::string("Global/Worlds/") + id + ".cowworld";
            WriteFile(tmp.Path(rel.c_str()), ReadFile(Dia::Testing::RepoPath((std::string("Cluiche/Assets/CoW/") + rel).c_str()).generic_string()));
        }
    }
    std::string Source() const { return tmp.SourceRoot(); }
    std::string Baked(const char* id) const { return tmp.Path((std::string("Global/WorldGen/Baked/") + id + ".wld.json").c_str()); }
    std::string Bundle(const char* id) const { return tmp.Path((std::string("Global/Worlds/") + id + ".cowworld").c_str()); }
    std::string Catalogue() const { return tmp.Path("assets.catalogue.json"); }
};

// The accepted-world description that matches a shipped recipe.
inline AcceptedWorld AcceptedFor(const Draoi::HexWorld::WorldStructure& world, const char* preset, uint64_t seed, uint32_t size = 0)
{
    AcceptedWorld a;
    a.world = &world;
    a.presetId = preset;
    a.seed = seed;
    a.size = size;
    return a;
}

} // namespace TestWorldRig

} // namespace CoW::Testing
