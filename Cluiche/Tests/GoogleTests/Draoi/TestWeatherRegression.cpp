// A4 Weather Feature 6 (presets-and-regression.plan.md): weather regression detection.
#include <gtest/gtest.h>

#include <DiaCore/Json/external/json/json.h>
#include <DraoiHexWorld/BiomeRegistry.h>
#include <DraoiHexWorld/CellSelector.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestTerrains.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace
{
    using namespace Draoi::HexWorld;
    using namespace Draoi::HexWorld::Weather;
    namespace WT = Draoi::HexWorld::Weather::Testing;

    bool SortedUniqueInRange(const std::vector<uint32_t>& v, uint32_t n)
    {
        for (size_t i = 0; i < v.size(); ++i)
        {
            if (v[i] >= n) { return false; }
            if (i > 0 && v[i - 1] >= v[i]) { return false; }
        }
        return true;
    }

    bool SameFloatArrays(const Dia::Core::Containers::DynamicArray<float>& a, const Dia::Core::Containers::DynamicArray<float>& b)
    {
        if (a.Size() != b.Size()) { return false; }
        for (uint32_t i = 0; i < a.Size(); ++i) { if (a[i] != b[i]) { return false; } }
        return true;
    }

    bool SameTerrain(const WeatherTerrain& a, const WeatherTerrain& b)
    {
        if (a.width != b.width || a.height != b.height || !SameFloatArrays(a.elevation, b.elevation)
            || !SameFloatArrays(a.latitude, b.latitude) || a.waterSource.Size() != b.waterSource.Size()
            || a.biome.Size() != b.biome.Size())
        {
            return false;
        }
        for (uint32_t i = 0; i < a.waterSource.Size(); ++i) { if (a.waterSource[i] != b.waterSource[i]) { return false; } }
        for (uint32_t i = 0; i < a.biome.Size(); ++i) { if (a.biome[i] != b.biome[i]) { return false; } }
        return true;
    }

    std::string ReadBuilderSource()
    {
        std::error_code ec;
        std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
        while (!dir.empty())
        {
            const std::filesystem::path candidate = dir / "Draoi/DraoiHexWorldWeather/Testing/WeatherTestTerrains.cpp";
            if (std::filesystem::is_regular_file(candidate, ec))
            {
                std::ifstream in(candidate, std::ios::binary);
                std::stringstream ss;
                ss << in.rdbuf();
                return ss.str();
            }
            const std::filesystem::path parent = dir.parent_path();
            if (parent == dir) { break; }
            dir = parent;
        }
        return {};
    }

    void CheckShape(uint32_t w, uint32_t h)
    {
        const WT::CoastRange r = WT::MakeCoastRange(w, h);
        const uint32_t n = w * h;
        EXPECT_TRUE(r.terrain.IsConsistent());
        EXPECT_EQ(r.terrain.width, w);
        EXPECT_EQ(r.terrain.height, h);
        EXPECT_EQ(r.terrain.elevation.Size(), n);

        // Ocean is about a third of the width.
        EXPECT_EQ(r.oceanColumns, w / 3);
        for (uint32_t i = 0; i < n; ++i)
        {
            EXPECT_EQ(r.terrain.waterSource[i] == WaterSource::Ocean, (i % w) < r.oceanColumns) << i;
        }

        // Ridge crest near 60% of the width and at elevation 1.0 on every row.
        EXPECT_NEAR(float(r.ridgeColumn) / float(w), 0.6f, 0.03f);
        for (uint32_t row = 0; row < h; ++row)
        {
            EXPECT_FLOAT_EQ(r.terrain.elevation[row * w + r.ridgeColumn], 1.0f);
        }

        // Lists.
        for (const std::vector<uint32_t>* l : { &r.coastal, &r.inland, &r.windward, &r.leeward, &r.mountain, &r.lowland })
        {
            EXPECT_TRUE(SortedUniqueInRange(*l, n));
            EXPECT_FALSE(l->empty());
        }
        for (uint32_t c : r.windward) { EXPECT_LT(c % w, r.ridgeColumn); EXPECT_GT(c % w, r.coastColumn); }
        for (uint32_t c : r.leeward)  { EXPECT_GT(c % w, r.ridgeColumn); }
        for (uint32_t c : r.mountain) { EXPECT_GE(r.terrain.elevation[c], 0.6f); }
        for (uint32_t c : r.lowland)  { EXPECT_LT(r.terrain.elevation[c], 0.4f); }

        // Latitude ramps with y.
        EXPECT_FLOAT_EQ(r.terrain.latitude[0], 0.0f);
        EXPECT_FLOAT_EQ(r.terrain.latitude[(h - 1) * w], 1.0f);

        // Every biome index is valid in the fixture registry.
        const BiomeRegistry& reg = WT::TestRegistry();
        for (uint32_t i = 0; i < n; ++i) { EXPECT_LT(r.terrain.biome[i], reg.Count()) << i; }
    }
}

TEST(WeatherTestTerrain, CoastRangeIsDeterministic)
{
    const WT::CoastRange a = WT::MakeCoastRange(40, 24);
    const WT::CoastRange b = WT::MakeCoastRange(40, 24);
    EXPECT_TRUE(SameTerrain(a.terrain, b.terrain));
    EXPECT_EQ(a.coastal, b.coastal);
    EXPECT_EQ(a.inland, b.inland);
    EXPECT_EQ(a.windward, b.windward);
    EXPECT_EQ(a.leeward, b.leeward);
    EXPECT_EQ(a.mountain, b.mountain);
    EXPECT_EQ(a.lowland, b.lowland);
}

TEST(WeatherTestTerrain, CoastRangeFastSizeIsValid) { CheckShape(40, 24); }
TEST(WeatherTestTerrain, CoastRangeGoldenSizeIsValid) { CheckShape(66, 42); }

TEST(WeatherTestTerrain, CoastRangeCoastIsOneCellWide)
{
    const WT::CoastRange r = WT::MakeCoastRange(40, 24);
    const uint32_t w = 40;
    EXPECT_EQ(r.coastColumn, r.oceanColumns);
    for (uint32_t row = 0; row < 24; ++row)
    {
        EXPECT_EQ(r.terrain.waterSource[row * w + r.coastColumn], WaterSource::None);
        EXPECT_EQ(r.terrain.waterSource[row * w + r.coastColumn - 1], WaterSource::Ocean);
    }
}

TEST(WeatherTestTerrain, CoastRangeWindwardAndLeewardAreOppositeSidesOfRidge)
{
    const WT::CoastRange r = WT::MakeCoastRange(66, 42);
    uint32_t maxWindward = 0, minLeeward = 0xFFFFFFFFu;
    for (uint32_t c : r.windward) { maxWindward = std::max(maxWindward, c % 66u); }
    for (uint32_t c : r.leeward)  { minLeeward = std::min(minLeeward, c % 66u); }
    EXPECT_LT(maxWindward, r.ridgeColumn);
    EXPECT_GT(minLeeward, r.ridgeColumn);
    for (uint32_t c : r.windward) { EXPECT_TRUE(std::find(r.leeward.begin(), r.leeward.end(), c) == r.leeward.end()); }
}

TEST(WeatherTestTerrain, CoastRangeInteriorIsLakeFreeAndLeewardIsLow)
{
    const WT::CoastRange r = WT::MakeCoastRange(66, 42);
    for (uint32_t i = 0; i < r.terrain.waterSource.Size(); ++i)
    {
        EXPECT_NE(r.terrain.waterSource[i], WaterSource::Lake);
        EXPECT_NE(r.terrain.waterSource[i], WaterSource::River);
    }
    const uint32_t last = 66 - 1;   // far east column: past the ridge ramp
    EXPECT_FLOAT_EQ(r.terrain.elevation[last], 0.3f);
}

TEST(WeatherTestTerrain, CoastRangeCoastalAndInlandAreDisjointAndSeparatedByOcean)
{
    const WT::CoastRange r = WT::MakeCoastRange(66, 42);
    for (uint32_t c : r.coastal)
    {
        EXPECT_TRUE(std::find(r.inland.begin(), r.inland.end(), c) == r.inland.end());
        EXPECT_LE(c % 66u, r.coastColumn + 2u);
    }
    for (uint32_t c : r.inland) { EXPECT_GE(c % 66u, r.oceanColumns + 5u); }
}

TEST(WeatherTestTerrain, CoastRangeBiomesChosenViaRolesAndTags)
{
    const BiomeRegistry& reg = WT::TestRegistry();
    const WT::CoastRange r = WT::MakeCoastRange(66, 42, reg);
    const TagId mountainTag = reg.FindTag(Dia::Core::StringCRC("mountain"));
    const TagId forestTag = reg.FindTag(Dia::Core::StringCRC("forest"));
    ASSERT_NE(mountainTag, kNoTag);
    ASSERT_NE(forestTag, kNoTag);
    for (uint32_t i = 0; i < r.terrain.biome.Size(); ++i)
    {
        const BiomeIndex b = r.terrain.biome[i];
        const float e = r.terrain.elevation[i];
        if (r.terrain.waterSource[i] == WaterSource::Ocean) { EXPECT_EQ(b, reg.Role(BiomeRole::Ocean)) << i; }
        else if (e >= 0.6f) { EXPECT_TRUE(reg.HasTag(b, mountainTag)) << i; }
        else if (e >= 0.3f) { EXPECT_TRUE(reg.HasTag(b, forestTag)) << i; }
        else { EXPECT_EQ(b, reg.Role(BiomeRole::Fallback)) << i; }
    }
}

TEST(WeatherTestTerrain, CoastRangeBuilderSourceHasNoBiomeLiterals)
{
    const std::string src = ReadBuilderSource();
    ASSERT_FALSE(src.empty());
    const BiomeRegistry& reg = WT::TestRegistry();
    for (uint32_t i = 0; i < reg.Count(); ++i)
    {
        const BiomeIndex b = static_cast<BiomeIndex>(i);
        EXPECT_EQ(src.find(std::string("\"") + reg.IdText(b) + "\""), std::string::npos) << reg.IdText(b);
        EXPECT_EQ(src.find(std::string("\"") + reg.Name(b) + "\""), std::string::npos) << reg.Name(b);
    }
    for (const char* lit : { "\"Ocean\"", "\"Forest\"", "\"Alpine\"", "\"Grassland\"", "\"Biome.", "\"Mountain\"" })
    {
        EXPECT_EQ(src.find(lit), std::string::npos) << lit;
    }
}

TEST(WeatherTestTerrain, CoastRangeFieldsSelectorMatchesMountainList)
{
    const WT::CoastRange r = WT::MakeCoastRange(66, 42);
    ASSERT_TRUE(r.fields != nullptr);

    Json::Value block;
    Json::Reader reader;
    ASSERT_TRUE(reader.parse(
        R"({"selectors":{"high":{"op":">=","slot":"terrain","field":"elevation","value":0.6},
                         "tall_biome":{"op":"==","slot":"biome","field":"tag.mountain","value":1}}})", block));
    CellSelectorSet set;
    SelectorError err;
    ASSERT_TRUE(set.Load(block, *r.fields, err)) << err.item.AsCStr() << ": " << err.reason.AsCStr();
    ASSERT_TRUE(set.Resolve(*r.fields, 66u * 42u, err)) << err.reason.AsCStr();

    const int high = set.FindSelector(Dia::Core::StringCRC("high"));
    ASSERT_GE(high, 0);
    const uint32_t* cells = set.ResolvedCells(static_cast<uint32_t>(high));
    const std::vector<uint32_t> got(cells, cells + set.ResolvedCount(static_cast<uint32_t>(high)));
    EXPECT_EQ(got, r.mountain);

    // The biome tag field agrees with the biome chosen for mountain cells.
    const int tall = set.FindSelector(Dia::Core::StringCRC("tall_biome"));
    ASSERT_GE(tall, 0);
    const uint32_t* tcells = set.ResolvedCells(static_cast<uint32_t>(tall));
    const std::vector<uint32_t> tgot(tcells, tcells + set.ResolvedCount(static_cast<uint32_t>(tall)));
    EXPECT_EQ(tgot, r.mountain);
}
