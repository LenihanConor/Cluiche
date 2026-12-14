// A4 Weather Feature 6 (presets-and-regression.plan.md): weather regression detection.
#include <gtest/gtest.h>

#include <DiaCore/Json/external/json/json.h>
#include <DraoiHexWorld/BiomeRegistry.h>
#include <DiaCellLayers/Testing/CellLayerGolden.h>
#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorld/CellSelector.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestExecutors.h>
#include <DraoiHexWorldWeather/WeatherPreset.h>
#include <DraoiHexWorldWeather/WeatherPresetApply.h>
#include <DraoiHexWorldWeather/WeatherSimulation.h>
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
            const std::filesystem::path candidate = dir / "Draoi/HexWorld/DraoiHexWorldWeather/Testing/WeatherTestTerrains.cpp";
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

// ---- Regression scenarios and preset goldens (Rows 13 and 19) ----
namespace
{
    namespace Golden = Dia::CellLayers::Testing;

    const char* const kPresets[] = { "coastal_storm", "rain_shadow", "winter_snow", "spring_melt", "drought" };

    std::filesystem::path FindRepoRoot()
    {
        std::error_code ec;
        std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
        while (!dir.empty())
        {
            if (std::filesystem::exists(dir / "Draoi/HexWorld/DraoiHexWorldWeather/Testing/Data/Presets", ec)) { return dir; }
            if (dir == dir.parent_path()) { break; }
            dir = dir.parent_path();
        }
        return {};
    }

    bool ReadPreset(const char* name, const WorldCellFields& fields, WeatherPreset& out)
    {
        const std::filesystem::path root = FindRepoRoot();
        std::ifstream in(root / "Draoi/HexWorld/DraoiHexWorldWeather/Testing/Data/Presets" / (std::string(name) + ".weather_preset.json"), std::ios::binary);
        if (!in.good()) { return false; }
        std::stringstream ss;
        ss << in.rdbuf();
        Json::Value doc;
        Json::Reader reader;
        if (!reader.parse(ss.str(), doc)) { return false; }
        PresetError err;
        const bool ok = LoadWeatherPreset(doc, fields, out, err);
        EXPECT_TRUE(ok) << name << " " << err.key.AsCStr() << ": " << err.reason.AsCStr();
        return ok;
    }

    // One coast-range world with a simulation at the default parameters (the sidecar defaults, MakeTestParams).
    struct Rig
    {
        WT::CoastRange                  coast;
        WeatherParameters               params;
        WeatherSimulation               sim;
        Dia::Geometry2D::HexTopology    topo;
        Dia::ParallelExecutor::SerialExecutor serial;
        uint32_t                        n;

        Rig(uint32_t w, uint32_t h, SeasonCurve curve = SeasonCurve::Step) : coast(WT::MakeCoastRange(w, h)), params(WT::MakeTestParams()), topo(int(w), int(h)), n(w * h)
        {
            params.seasonCurve = curve;   // step keeps the golden and the executor test on the pre-Living-Weather curve; the GDD ratio scenarios pass Smooth (the shipped default)
            EXPECT_TRUE(sim.Initialise(coast.terrain, params, WT::TestRegistry()));
        }

        // Loads, resolves and applies the shipped preset; returns its season.
        bool Apply(const char* name, Season& season)
        {
            WeatherPreset p;
            if (!ReadPreset(name, *coast.fields, p)) { return false; }
            SelectorError se;
            if (!p.selectors.Resolve(*coast.fields, topo, se)) { ADD_FAILURE() << name << ": " << se.reason.AsCStr(); return false; }
            const PresetResult r = ApplyPreset(sim, p, params, WT::TestRegistry(), p.selectors);
            EXPECT_TRUE(r.ok) << name << ": " << r.error.reason.AsCStr();
            season = r.season;
            return r.ok;
        }

        void Step(Season season, uint32_t weekOfYear, Dia::ParallelExecutor::IParallelExecutor& exec)
        {
            HydrologyInputs hydro;
            InfluenceSnapshot influences;
            sim.Step(params, season, weekOfYear, WT::TestRegistry(), nullptr, hydro, influences, exec);
        }
        void Step(Season season, uint32_t weekOfYear) { Step(season, weekOfYear, serial); }
    };

    uint32_t FirstWeekOf(Season s) { return static_cast<uint32_t>(s) * 13u; }

    double SumOver(const std::vector<uint32_t>& cells, const Dia::Core::Containers::DynamicArray<float>& field)
    {
        double s = 0.0;
        for (uint32_t c : cells) { s += field[c]; }
        return s;
    }

    // Prints the measured value and warns when the margin over the threshold is under 10% (AC 16).
    void ReportMargin(const char* name, double value, double threshold, bool higherIsBetter)
    {
        const double margin = higherIsBetter ? (value - threshold) / threshold : (threshold - value) / threshold;
        std::printf("[WeatherRegression] %s: measured %.4f, threshold %s %.4f, margin %.1f%%\n", name, value,
                    higherIsBetter ? ">" : "<", threshold, margin * 100.0);
        if (margin < 0.10)
        {
            std::printf("[WeatherRegression] WARNING %s: margin under 10%%\n", name);
        }
    }

    bool AllFinite(const Dia::Core::Containers::DynamicArray<float>& a, float lo, float hi)
    {
        for (uint32_t i = 0; i < a.Size(); ++i)
        {
            if (!std::isfinite(a[i]) || a[i] < lo || a[i] > hi) { return false; }
        }
        return true;
    }

    constexpr float kTwoPi = 6.28318530717958647692f;
}

TEST(WeatherRegression, CoastalRainExceedsInlandByOnePointFive)
{
    Rig r(66, 42, SeasonCurve::Smooth);
    double coastal = 0.0, inland = 0.0;
    for (uint32_t w = 0; w < 52; ++w)
    {
        r.Step(static_cast<Season>((w / 13u) % 4u), w);
        coastal += SumOver(r.coast.coastal, r.sim.Fields().precipitation);
        inland += SumOver(r.coast.inland, r.sim.Fields().precipitation);
    }
    const double meanCoastal = coastal / (52.0 * r.coast.coastal.size());
    const double meanInland = inland / (52.0 * r.coast.inland.size());
    std::printf("[WeatherRegression] coastal_rain means: coastal %.6f inland %.6f\n", meanCoastal, meanInland);
    ASSERT_GT(meanInland, 0.0) << "inland mean precipitation is zero, ratio undefined (coastal mean " << meanCoastal << ")";
    const double ratio = meanCoastal / meanInland;
    ReportMargin("coastal_rain coastal/inland", ratio, 1.5, true);
    EXPECT_GT(ratio, 1.5);
}

TEST(WeatherRegression, RainShadowWindwardExceedsLeewardByTwo)
{
    Rig r(40, 24, SeasonCurve::Smooth);
    Season season;
    ASSERT_TRUE(r.Apply("rain_shadow", season));
    // The preset seeds the season's stepped table state; on the smooth curve the blend needs the previous season's weeks first so the measured window is not a spin-up transient.
    for (uint32_t w = 0; w < 13; ++w) { r.Step(season, FirstWeekOf(season) - 13u + w); }
    double windward = 0.0, leeward = 0.0;
    for (uint32_t w = 0; w < 13; ++w)
    {
        r.Step(season, FirstWeekOf(season) + w);
        windward += SumOver(r.coast.windward, r.sim.Fields().precipitation);
        leeward += SumOver(r.coast.leeward, r.sim.Fields().precipitation);
    }
    const double meanW = windward / (13.0 * r.coast.windward.size());
    const double meanL = leeward / (13.0 * r.coast.leeward.size());
    std::printf("[WeatherRegression] rain_shadow means: windward %.6f leeward %.6f\n", meanW, meanL);
    ASSERT_GT(meanL, 0.0) << "leeward mean precipitation is zero, ratio undefined (windward mean " << meanW << ")";
    const double ratio = meanW / meanL;
    ReportMargin("rain_shadow windward/leeward", ratio, 2.0, true);
    EXPECT_GT(ratio, 2.0);
}

// Winter snow cover (GDD 6.3). Deviation D-6.6 (2026-11-24, user decision): the per-cell bar is snowPack > 0.05, not 0.1.
// The leeward flank of the ridge is in a rain shadow and holds 0.07-0.08 snow, which is thin but real; 0.1 failed a
// correct rain shadow. The test also asserts the shadow itself: windward mean snow exceeds leeward mean snow.
TEST(WeatherRegression, WinterSnowCoversMostHighCells)
{
    Rig r(40, 24, SeasonCurve::Smooth);
    Season season;
    ASSERT_TRUE(r.Apply("winter_snow", season));
    ASSERT_EQ(Season::Winter, season);
    for (uint32_t w = 0; w < 13; ++w) { r.Step(Season::Winter, FirstWeekOf(Season::Winter) + w); }
    uint32_t high = 0, snowy = 0, windN = 0, leeN = 0;
    double windSum = 0.0, leeSum = 0.0;
    for (uint32_t c = 0; c < r.n; ++c)
    {
        if (r.coast.terrain.elevation[c] > 0.6f)
        {
            ++high;
            const float snow = r.sim.Fields().snowPack[c];
            if (snow > 0.05f) { ++snowy; }
            if ((c % 40u) <= r.coast.ridgeColumn) { windSum += snow; ++windN; } else { leeSum += snow; ++leeN; }
        }
    }
    ASSERT_GT(high, 0u);
    ASSERT_GT(windN, 0u);
    ASSERT_GT(leeN, 0u);
    const double fraction = double(snowy) / double(high);
    std::printf("[WeatherRegression] snow_accumulation: %u of %u cells; mean snow windward %.3f leeward %.3f\n", snowy, high,
                windSum / windN, leeSum / leeN);
    ReportMargin("snow_accumulation fraction of elev>0.6 cells with snowPack>0.05", fraction, 0.7, true);
    EXPECT_GT(fraction, 0.7);
    EXPECT_GT(windSum / windN, leeSum / leeN) << "windward snow should exceed leeward (rain shadow)";
}

// Spring melt, redefined 2026-11-24 (deviation D-6.5, user decision) and re-expressed 2026-12-11 for the smooth curve: snow
// below the mountain line (elevation < 0.6) is gone (< 0.10 of its winter total) by week 13 and before alpine snow clears;
// alpine snow still holds more than half at week 13 and is below 0.10 by week 20. Needs the rebalanced defaults
// (snow.melt_threshold 0.15, snow.melt_rate 3.0; see the spec Tuning log).
TEST(WeatherRegression, SpringMeltClearsLowSnowBeforeAlpineAndAlpineByWeekTwenty)
{
    Rig r(40, 24, SeasonCurve::Smooth);
    Season season;
    ASSERT_TRUE(r.Apply("winter_snow", season));
    for (uint32_t w = 0; w < 13; ++w) { r.Step(Season::Winter, FirstWeekOf(Season::Winter) + w); }

    auto snowOn = [&](bool alpine)
    {
        double sum = 0.0;
        for (uint32_t c = 0; c < r.n; ++c)
        {
            if ((r.coast.terrain.elevation[c] >= 0.6f) == alpine) { sum += r.sim.Fields().snowPack[c]; }
        }
        return sum;
    };
    const double lowBefore = snowOn(false), alpineBefore = snowOn(true);
    std::printf("[WeatherRegression] spring_melt winter snow: low %.4f alpine %.4f\n", lowBefore, alpineBefore);
    ASSERT_GT(lowBefore, 1.0) << "no snow below the mountain line to melt";
    ASSERT_GT(alpineBefore, 1.0) << "no alpine snow accumulated in Winter";

    // Bars re-expressed as ordering and dates for the smooth seasonal curve (user decision 2026-12-11).
    constexpr uint32_t kNever = 99u;
    uint32_t lowClearWeek = kNever, alpineClearWeek = kNever;
    double alpineAt13 = 0.0, alpineAt20 = 0.0;
    for (uint32_t w = 0; w < 20; ++w)
    {
        const Season s = w < 13 ? Season::Spring : Season::Summer;
        r.Step(s, FirstWeekOf(s) + (w % 13));
        const double low = snowOn(false) / lowBefore, alpine = snowOn(true) / alpineBefore;
        if (lowClearWeek == kNever && low < 0.10) { lowClearWeek = w + 1; }
        if (alpineClearWeek == kNever && alpine < 0.10) { alpineClearWeek = w + 1; }
        if (w == 12) { alpineAt13 = alpine; }
        if (w == 19) { alpineAt20 = alpine; }
    }
    std::printf("[WeatherRegression] spring_melt: low clears week %u, alpine clears week %u, alpine at 13 %.4f, at 20 %.4f\n",
                lowClearWeek, alpineClearWeek, alpineAt13, alpineAt20);
    ReportMargin("spring_melt low snow clear week (below 0.10)", double(lowClearWeek), 13.0, false);
    ReportMargin("spring_melt alpine snow retained at week 13", alpineAt13, 0.5, true);
    ReportMargin("spring_melt alpine snow remaining at week 20", alpineAt20, 0.10, false);
    EXPECT_LE(lowClearWeek, 13u) << "low snow should be below 0.10 by week 13";
    EXPECT_LT(lowClearWeek, alpineClearWeek) << "low snow should clear before alpine snow does";
    EXPECT_GT(alpineAt13, 0.5);
    EXPECT_LT(alpineAt20, 0.10);
}

TEST(WeatherRegression, AllPresetsRunThirteenWeeksHealthyAndExecutorIndependent)
{
    for (const char* name : kPresets)
    {
        SCOPED_TRACE(name);
        Rig serial(40, 24), ranged(40, 24);
        Season season, season2;
        ASSERT_TRUE(serial.Apply(name, season));
        ASSERT_TRUE(ranged.Apply(name, season2));
        WT::FixedRangeExecutor three(3);
        for (uint32_t w = 0; w < 13; ++w)
        {
            serial.Step(season, FirstWeekOf(season) + w);
            ranged.Step(season, FirstWeekOf(season) + w, three);
        }
        const WeatherFields& f = serial.sim.Fields();
        EXPECT_TRUE(AllFinite(f.moisture, 0.0f, 1.0f));
        EXPECT_TRUE(AllFinite(f.temperature, 0.0f, 1.0f));
        EXPECT_TRUE(AllFinite(f.pressure, 0.0f, 1.0f));
        EXPECT_TRUE(AllFinite(f.windDirection, 0.0f, kTwoPi));
        EXPECT_TRUE(AllFinite(f.windSpeed, 0.0f, 1.0f));
        EXPECT_TRUE(AllFinite(f.precipitation, 0.0f, 1.0f));
        EXPECT_TRUE(AllFinite(f.cloudCover, 0.0f, 1.0f));
        EXPECT_TRUE(AllFinite(f.waterToGround, 0.0f, 1.0f));
        EXPECT_TRUE(AllFinite(f.snowPack, 0.0f, 1.0f));
        EXPECT_TRUE(AllFinite(f.pressureAnomaly, -0.5f, 0.5f));
        EXPECT_TRUE(WT::SameFields(serial.sim.Fields(), ranged.sim.Fields())) << "serial and 3-range results differ";
    }
}

// ---- Row 19: layer goldens, 5 presets x 10 fields, MakeCoastRange(66, 42) after 13 weeks ----
// Re-baseline (single process, no --shards): $env:DIA_UPDATE_GOLDEN = "1"; dia run googletest --filter="WeatherPresetGolden*"
TEST(WeatherPresetGolden, FivePresetsTenFieldsMatchGolden)
{
    const std::filesystem::path root = FindRepoRoot();
    ASSERT_FALSE(root.empty());
    const Golden::GoldenStore store(root / "Draoi/Tests/DraoiTests/Golden/weather_layers.golden.json",
                                    root / "out/Draoi/golden-dumps", Golden::UpdateRequested());
    for (const char* name : kPresets)
    {
        SCOPED_TRACE(name);
        Rig r(66, 42);
        Season season;
        ASSERT_TRUE(r.Apply(name, season));
        for (uint32_t w = 0; w < 13; ++w) { r.Step(season, FirstWeekOf(season) + w); }
        const WeatherFields& f = r.sim.Fields();
        auto in = [](const char* layer, const Dia::Core::Containers::DynamicArray<float>& a)
        {
            return Golden::GoldenLayerInput{ layer, a.Size() > 0 ? &a[0u] : nullptr, a.Size() };
        };
        const std::vector<Golden::GoldenLayerInput> layers = {
            in("moisture", f.moisture), in("temperature", f.temperature), in("pressure", f.pressure),
            in("windDirection", f.windDirection), in("windSpeed", f.windSpeed), in("precipitation", f.precipitation),
            in("cloudCover", f.cloudCover), in("waterToGround", f.waterToGround), in("snowPack", f.snowPack),
            in("pressureAnomaly", f.pressureAnomaly) };
        // One case per preset holds its 10 layer hashes: 50 hashes in total (case presets/<preset>, layer name).
        const Golden::GoldenResult res = store.Check(std::string("presets/") + name, layers);
        std::string text;
        for (const std::string& line : res.report) { text += line + "\n"; }
        EXPECT_TRUE(res.outcome == Golden::GoldenOutcome::Match || res.outcome == Golden::GoldenOutcome::Updated) << text;
    }
}

TEST(WeatherPresetGolden, UpdateModeIsNotActiveDuringNormalRuns)
{
    EXPECT_FALSE(Golden::UpdateRequested()) << "DIA_UPDATE_GOLDEN is set; unset it after re-baselining";
}
