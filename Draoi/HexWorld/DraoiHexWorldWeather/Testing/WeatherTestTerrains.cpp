#include <DraoiHexWorldWeather/Testing/WeatherTestTerrains.h>

#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DiaPathfinding/GridSearch.h>
#include <DiaPathfinding/HexNeighbours.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace Draoi {
namespace HexWorld {
namespace Weather {
namespace Testing {

namespace
{
    constexpr float kPlainElevation = 0.15f;
    constexpr float kCoastElevation = 0.05f;
    constexpr float kLeewardElevation = 0.3f;
    constexpr uint32_t kUnreachedSteps = 0xFFFFFFFFu;

    struct Backing;

    struct TagCtx
    {
        const Backing* backing = nullptr;
        TagId          tag = kNoTag;
    };

    struct Backing
    {
        std::vector<float>    elevation, latitude, waterSource, biomeIndex;
        std::vector<uint8_t>  isOcean;
        std::vector<uint64_t> tagMask;
        std::vector<TagCtx>   tagCtx;   // sized once; readers point into it
    };

    float ReadElevation(const void* c, uint32_t i)   { return static_cast<const Backing*>(c)->elevation[i]; }
    float ReadLatitude(const void* c, uint32_t i)    { return static_cast<const Backing*>(c)->latitude[i]; }
    float ReadWaterSource(const void* c, uint32_t i) { return static_cast<const Backing*>(c)->waterSource[i]; }
    float ReadBiomeIndex(const void* c, uint32_t i)  { return static_cast<const Backing*>(c)->biomeIndex[i]; }
    bool  ReadIsOcean(const void* c, uint32_t i)     { return static_cast<const Backing*>(c)->isOcean[i] != 0; }
    bool  ReadTag(const void* c, uint32_t i)
    {
        const TagCtx* t = static_cast<const TagCtx*>(c);
        return ((t->backing->tagMask[i] >> t->tag) & 1u) != 0;
    }

    // First registry biome carrying `tagName` and not tagged water; the fallback role when none.
    BiomeIndex FirstLandWithTag(const BiomeRegistry& reg, const char* tagName)
    {
        const TagId tag = reg.FindTag(Dia::Core::StringCRC(tagName));
        const TagId water = reg.FindTag(Dia::Core::StringCRC("water"));
        if (tag != kNoTag)
        {
            for (uint32_t i = 0; i < reg.Count(); ++i)
            {
                const BiomeIndex b = static_cast<BiomeIndex>(i);
                if (reg.HasTag(b, tag) && (water == kNoTag || !reg.HasTag(b, water))) { return b; }
            }
        }
        return reg.Role(BiomeRole::Fallback);
    }

    float Lerp(float a, float b, float t) { return a + (b - a) * t; }
}

CoastRange MakeCoastRange(uint32_t width, uint32_t height)
{
    return MakeCoastRange(width, height, Draoi::HexWorld::Testing::ShippedBiomeRegistry());
}

CoastRange MakeCoastRange(uint32_t width, uint32_t height, const BiomeRegistry& reg)
{
    CoastRange out;
    WeatherTerrain& t = out.terrain;
    t.width = width;
    t.height = height;
    const uint32_t n = width * height;

    out.oceanColumns = width / 3;
    out.coastColumn = out.oceanColumns;
    out.ridgeColumn = static_cast<uint32_t>(std::lround(0.6 * static_cast<double>(width)));
    const uint32_t half = std::max(2u, width / 10);
    const uint32_t rampStart = out.ridgeColumn > half ? out.ridgeColumn - half : 0u;

    const BiomeIndex oceanBiome = reg.Role(BiomeRole::Ocean);
    const BiomeIndex fallbackBiome = reg.Role(BiomeRole::Fallback);
    const BiomeIndex forestBiome = FirstLandWithTag(reg, "forest");
    const BiomeIndex mountainBiome = FirstLandWithTag(reg, "mountain");

    t.elevation.Reserve(n); t.latitude.Reserve(n); t.waterSource.Reserve(n); t.biome.Reserve(n);
    for (uint32_t i = 0; i < n; ++i)
    {
        const uint32_t col = i % width, row = i / width;
        float e;
        if (col < out.oceanColumns)                { e = 0.0f; }
        else if (col == out.coastColumn)           { e = kCoastElevation; }
        else if (col < rampStart)                  { e = kPlainElevation; }
        else if (col <= out.ridgeColumn)
        {
            const float f = out.ridgeColumn == rampStart ? 1.0f : float(col - rampStart) / float(out.ridgeColumn - rampStart);
            e = Lerp(kPlainElevation, 1.0f, f);
        }
        else if (col <= out.ridgeColumn + half)
        {
            e = Lerp(1.0f, kLeewardElevation, float(col - out.ridgeColumn) / float(half));
        }
        else                                       { e = kLeewardElevation; }

        const bool ocean = col < out.oceanColumns;
        BiomeIndex b;
        if (ocean)             { b = oceanBiome; }
        else if (e >= 0.6f)    { b = mountainBiome; }
        else if (e >= 0.3f)    { b = forestBiome; }
        else                   { b = fallbackBiome; }

        t.elevation.Add(e);
        t.latitude.Add(float(row) / float(height > 1 ? height - 1 : 1));
        t.waterSource.Add(ocean ? WaterSource::Ocean : WaterSource::None);
        t.biome.Add(b);
    }

    // Hex-step distance from ocean for the coastal / inland lists.
    const Dia::Geometry2D::HexTopology topo(static_cast<int>(width), static_cast<int>(height));
    std::vector<Dia::Pathfinding::StepSeed> seeds;
    for (uint32_t i = 0; i < n; ++i)
    {
        if (t.waterSource[i] == WaterSource::Ocean) { seeds.push_back({ i, 0u, i }); }
    }
    std::vector<uint32_t> dist(n, kUnreachedSteps);
    const Dia::Pathfinding::HexNeighbours graph(topo);
    Dia::Pathfinding::GridSearchScratch scratch;
    Dia::Pathfinding::MultiSourceSteps(graph, seeds.data(), static_cast<uint32_t>(seeds.size()),
                                       [](uint32_t) { return true; }, n + 1u, dist.data(), nullptr, scratch);

    // Cells are visited in ascending index, so every list comes out sorted and unique.
    for (uint32_t i = 0; i < n; ++i)
    {
        const uint32_t col = i % width;
        const bool land = t.waterSource[i] != WaterSource::Ocean;
        const float e = t.elevation[i];
        if (e >= 0.6f) { out.mountain.push_back(i); }
        if (!land) { continue; }
        if (dist[i] >= 1u && dist[i] <= 2u) { out.coastal.push_back(i); }
        if (dist[i] != kUnreachedSteps && dist[i] >= 6u) { out.inland.push_back(i); }
        if (col > out.coastColumn && col < out.ridgeColumn) { out.windward.push_back(i); }
        if (col > out.ridgeColumn) { out.leeward.push_back(i); }
        if (e < 0.4f) { out.lowland.push_back(i); }
    }

    // Field readers over a heap copy of the terrain.
    std::shared_ptr<Backing> backing = std::make_shared<Backing>();
    backing->elevation.resize(n); backing->latitude.resize(n); backing->waterSource.resize(n);
    backing->biomeIndex.resize(n); backing->isOcean.resize(n); backing->tagMask.resize(n);
    for (uint32_t i = 0; i < n; ++i)
    {
        backing->elevation[i] = t.elevation[i];
        backing->latitude[i] = t.latitude[i];
        backing->waterSource[i] = static_cast<float>(static_cast<uint8_t>(t.waterSource[i]));
        backing->biomeIndex[i] = static_cast<float>(t.biome[i]);
        backing->isOcean[i] = t.waterSource[i] == WaterSource::Ocean ? 1 : 0;
        backing->tagMask[i] = reg.TagMask(t.biome[i]);
    }
    const uint32_t tagCount = BiomeRegistry::TagCount();
    backing->tagCtx.resize(tagCount);

    out.fields = std::make_shared<WorldCellFields>();
    const Dia::Core::StringCRC terrainSlot("terrain"), biomeSlot("biome");
    const Backing* raw = backing.get();
    FieldReader r{};
    r.ctx = raw;
    r.getFloat = &ReadElevation;   out.fields->Register(terrainSlot, Dia::Core::StringCRC("elevation"), r);
    r.getFloat = &ReadLatitude;    out.fields->Register(terrainSlot, Dia::Core::StringCRC("latitude"), r);
    r.getFloat = &ReadWaterSource; out.fields->Register(terrainSlot, Dia::Core::StringCRC("water_source"), r);
    r.getFloat = &ReadBiomeIndex;  out.fields->Register(biomeSlot, Dia::Core::StringCRC("index"), r);
    FieldReader ro{};
    ro.ctx = raw; ro.getBool = &ReadIsOcean;
    out.fields->Register(terrainSlot, Dia::Core::StringCRC("is_ocean"), ro);
    for (uint32_t tag = 0; tag < tagCount; ++tag)
    {
        backing->tagCtx[tag].backing = raw;
        backing->tagCtx[tag].tag = static_cast<TagId>(tag);
        FieldReader rt{};
        rt.ctx = &backing->tagCtx[tag];
        rt.getBool = &ReadTag;
        const std::string name = std::string("tag.") + BiomeRegistry::TagName(static_cast<TagId>(tag));
        out.fields->Register(biomeSlot, Dia::Core::StringCRC(name.c_str()), rt);
    }
    out.fieldBacking = backing;
    return out;
}

} // namespace Testing
} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
