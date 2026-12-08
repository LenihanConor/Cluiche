// Hydrology Feature 1 task 3: HydrologyParameters struct and the temporary literal test-parameter builder (AC 3, struct half).
#include <gtest/gtest.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldHydrology/HydrologyParameters.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestParams.h>
#include <DiaCore/Json/external/json/json.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <type_traits>

using namespace Draoi::HexWorld;
using namespace Draoi::HexWorld::Hydrology;
namespace T = Draoi::HexWorld::Testing;

static_assert(HydrologyParameters::kScalarParameterCount == 43, "spec: 43 scalar rows");
static_assert(sizeof(HydrologyParameters) == 40 * sizeof(float) + 3 * sizeof(int32_t) + 3 * BiomeRegistry::kMaxBiomes * sizeof(float),
              "adding a member requires updating kScalarParameterCount and this check");
static_assert(std::is_standard_layout_v<HydrologyParameters>, "ParamBinding requires a standard-layout struct");

namespace
{
const BiomeRegistry& Reg() { return T::ShippedBiomeRegistry(); }

struct Row { const char* id; float soil, infil, veg; };
const Row kRows[] = {
    { "Biome.Ocean", 0.0f, 0.0f, 0.0f },          { "Biome.Lake", 0.0f, 0.0f, 0.0f },
    { "Biome.Grassland", 0.6f, 0.10f, 1.0f },     { "Biome.TemperateForest", 0.9f, 0.15f, 1.2f },
    { "Biome.Wetland", 1.0f, 0.05f, 1.1f },       { "Biome.Desert", 0.3f, 0.12f, 0.3f },
    { "Biome.Alpine", 0.3f, 0.05f, 0.4f },        { "Biome.Tundra", 0.4f, 0.04f, 0.5f },
    { "Biome.Rainforest", 1.0f, 0.15f, 1.4f },    { "Biome.Volcanic", 0.3f, 0.20f, 0.3f },
    { "Biome.Scrub", 0.5f, 0.10f, 0.7f },         { "Biome.BurnedAshland", 0.4f, 0.06f, 0.3f },
    { "Biome.DesertifiedPlain", 0.3f, 0.06f, 0.3f },
};
}

TEST(HydrologyParameters, ScalarCountIsFortyThree)
{
    EXPECT_EQ(HydrologyParameters::kScalarParameterCount, 43u);
    EXPECT_EQ(sizeof(kRows) / sizeof(kRows[0]), 13u);
}

TEST(HydrologyParameters, DefaultConstructedIsAllZero)
{
    const HydrologyParameters p;
    EXPECT_EQ(p.freezeThreshold, 0.0f);
    EXPECT_EQ(p.basinMinCells, 0);
    EXPECT_EQ(p.spinupGlacierSeedMax, 0.0f);
    for (uint32_t i = 0; i < BiomeRegistry::kMaxBiomes; ++i)
    {
        EXPECT_EQ(p.soilCapacity[i], 0.0f);
        EXPECT_EQ(p.infilRate[i], 0.0f);
        EXPECT_EQ(p.vegFactor[i], 0.0f);
    }
}

TEST(HydrologyParameters, BiomeRowsMatchSpecById)
{
    const HydrologyParameters p = MakeTestParameters(Reg());
    for (const Row& r : kRows)
    {
        const BiomeIndex b = T::B(Reg(), r.id);
        EXPECT_FLOAT_EQ(p.soilCapacity[b], r.soil) << r.id;
        EXPECT_FLOAT_EQ(p.infilRate[b], r.infil) << r.id;
        EXPECT_FLOAT_EQ(p.vegFactor[b], r.veg) << r.id;
    }
}

TEST(HydrologyParameters, OceanAndLakeRowsAreZero)
{
    const HydrologyParameters p = MakeTestParameters(Reg());
    for (const char* id : { "Biome.Ocean", "Biome.Lake" })
    {
        const BiomeIndex b = T::B(Reg(), id);
        EXPECT_EQ(p.soilCapacity[b], 0.0f) << id;
        EXPECT_EQ(p.infilRate[b], 0.0f) << id;
        EXPECT_EQ(p.vegFactor[b], 0.0f) << id;
    }
}

TEST(HydrologyParameters, EntriesBeyondRegistryCountAreZero)
{
    const HydrologyParameters p = MakeTestParameters(Reg());
    ASSERT_LT(Reg().Count(), BiomeRegistry::kMaxBiomes);
    for (uint32_t i = Reg().Count(); i < BiomeRegistry::kMaxBiomes; ++i)
    {
        EXPECT_EQ(p.soilCapacity[i], 0.0f);
        EXPECT_EQ(p.infilRate[i], 0.0f);
        EXPECT_EQ(p.vegFactor[i], 0.0f);
    }
}

TEST(HydrologyParameters, ScalarsSpotCheckAgainstSpecDefaults)
{
    const HydrologyParameters p = MakeTestParameters(Reg());
    EXPECT_FLOAT_EQ(p.freezeThreshold, 0.25f);
    EXPECT_FLOAT_EQ(p.freezeThawTemp, 0.32f);
    EXPECT_FLOAT_EQ(p.soilGwCapacity, 2.0f);
    EXPECT_FLOAT_EQ(p.routingReleaseSlope, 10.0f);
    EXPECT_FLOAT_EQ(p.basinDepthScale, 20.0f);
    EXPECT_FLOAT_EQ(p.floodMeanWeeks, 104.0f);
    EXPECT_FLOAT_EQ(p.riverLowFlowFraction, 0.1f);
    EXPECT_FLOAT_EQ(p.wetnessSoilWeight, 0.25f);
    EXPECT_FLOAT_EQ(p.initGroundFraction, 0.3f);
    EXPECT_FLOAT_EQ(p.spinupGlacierSeedMax, 1.0f);
    EXPECT_EQ(p.basinMinCells, 3);
    EXPECT_EQ(p.glacierOnsetYears, 3);
    EXPECT_EQ(p.glacierCheckWeek, 26);
}

TEST(HydrologyParameters, CrossRowRulesHoldOnDefaults)
{
    const HydrologyParameters p = MakeTestParameters(Reg());
    EXPECT_LE(p.routingReleaseFloor, p.routingReleaseCeil);
    EXPECT_LE(p.freezeThreshold, p.freezeThawTemp);
}

// ---- Task 15: the shipped sidecar (Testing/Data copy of Cluiche/Assets/CoW/Global/Hydrology/hydro_parameters.schema.json) ----
namespace
{
    const char* const kSidecarPath = "Draoi/DraoiHexWorldHydrology/Testing/Data/hydro_parameters.schema.json";

    Json::Value LoadSidecar()
    {
        std::error_code ec;
        std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
        while (!dir.empty())
        {
            const std::filesystem::path candidate = dir / kSidecarPath;
            if (std::filesystem::is_regular_file(candidate, ec))
            {
                std::ifstream in(candidate, std::ios::binary);
                std::stringstream ss;
                ss << in.rdbuf();
                Json::Value root;
                Json::Reader reader;
                EXPECT_TRUE(reader.parse(ss.str(), root)) << "sidecar does not parse";
                return root;
            }
            const std::filesystem::path parent = dir.parent_path();
            if (parent == dir) break;
            dir = parent;
        }
        ADD_FAILURE() << "sidecar not found: " << kSidecarPath;
        return Json::Value();
    }

    const Json::Value& Sidecar() { static const Json::Value v = LoadSidecar(); return v; }

    const Json::Value* Entry(const char* key)
    {
        const Json::Value& entries = Sidecar()["entries"];
        for (Json::ArrayIndex i = 0; i < entries.size(); ++i)
        {
            if (entries[i]["key"].asString() == key) return &entries[i];
        }
        return nullptr;
    }

    bool IsScalar(const Json::Value& e) { return e["kind"].asString() == "parameter" && e["type"].asString() != "map"; }
    bool IsMap(const Json::Value& e) { return e["kind"].asString() == "parameter" && e["type"].asString() == "map"; }
}

TEST(HydrologyParametersSidecar, EnvelopeIsHydroParams)
{
    EXPECT_EQ(Sidecar()["format"].asString(), "dia.value_schema");
    EXPECT_EQ(Sidecar()["for"].asString(), "draoi.hydro_params");
}

TEST(HydrologyParametersSidecar, ScalarParameterCountIsFortyThree)
{
    const Json::Value& entries = Sidecar()["entries"];
    uint32_t scalars = 0, ints = 0;
    for (Json::ArrayIndex i = 0; i < entries.size(); ++i)
    {
        if (!IsScalar(entries[i])) continue;
        ++scalars;
        if (entries[i]["type"].asString() == "int") ++ints;
    }
    EXPECT_EQ(scalars, HydrologyParameters::kScalarParameterCount);
    EXPECT_EQ(ints, 3u);
    for (const char* k : { "basin.min_cells", "glacier.onset_years", "glacier.check_week" })
    {
        const Json::Value* e = Entry(k);
        ASSERT_NE(e, nullptr) << k;
        EXPECT_EQ((*e)["type"].asString(), "int") << k;
    }
}

TEST(HydrologyParametersSidecar, EveryDefaultLiesInsideItsRange)
{
    const Json::Value& entries = Sidecar()["entries"];
    for (Json::ArrayIndex i = 0; i < entries.size(); ++i)
    {
        const Json::Value& e = entries[i];
        if (!IsScalar(e)) continue;
        const double d = e["default"].asDouble();
        EXPECT_LE(e["min"].asDouble(), d) << e["key"].asString();
        EXPECT_GE(e["max"].asDouble(), d) << e["key"].asString();
        EXPECT_FALSE(e["description"].asString().empty()) << e["key"].asString();
    }
}

TEST(HydrologyParametersSidecar, EveryBandLiesInsideTheHardRangeAndHoldsTheDefault)
{
    const Json::Value& entries = Sidecar()["entries"];
    uint32_t banded = 0;
    for (Json::ArrayIndex i = 0; i < entries.size(); ++i)
    {
        const Json::Value& e = entries[i];
        if (!IsScalar(e) || !e.isMember("bands")) continue;
        const Json::Value& bands = e["bands"];
        for (const std::string& name : bands.getMemberNames())
        {
            ++banded;
            const double lo = bands[name][0u].asDouble();
            const double hi = bands[name][1u].asDouble();
            EXPECT_LE(lo, hi) << e["key"].asString() << " " << name;
            EXPECT_LE(e["min"].asDouble(), lo) << e["key"].asString() << " " << name;
            EXPECT_GE(e["max"].asDouble(), hi) << e["key"].asString() << " " << name;
            EXPECT_LE(lo, e["default"].asDouble()) << e["key"].asString() << " " << name;
            EXPECT_GE(hi, e["default"].asDouble()) << e["key"].asString() << " " << name;
        }
    }
    EXPECT_GT(banded, 0u);
}

TEST(HydrologyParametersSidecar, BothCrossRowConstraintsAreDeclaredAndHoldOnDefaults)
{
    const Json::Value& cons = Sidecar()["constraints"];
    ASSERT_EQ(cons.size(), 2u);
    for (Json::ArrayIndex i = 0; i < cons.size(); ++i)
    {
        const Json::Value* a = Entry(cons[i]["a"].asString().c_str());
        const Json::Value* b = Entry(cons[i]["b"].asString().c_str());
        ASSERT_NE(a, nullptr);
        ASSERT_NE(b, nullptr);
        EXPECT_EQ(cons[i]["op"].asString(), "<=");
        EXPECT_LE((*a)["default"].asDouble(), (*b)["default"].asDouble()) << cons[i]["a"].asString();
    }
    EXPECT_EQ(cons[0]["a"].asString(), "routing.release_floor");
    EXPECT_EQ(cons[0]["b"].asString(), "routing.release_ceil");
    EXPECT_EQ(cons[1]["a"].asString(), "freeze.threshold");
    EXPECT_EQ(cons[1]["b"].asString(), "freeze.thaw_temp");
}

TEST(HydrologyParametersSidecar, BiomeMapsCoverEveryRegistryBiomeWithSpecValues)
{
    uint32_t maps = 0;
    const Json::Value& entries = Sidecar()["entries"];
    for (Json::ArrayIndex i = 0; i < entries.size(); ++i)
    {
        if (IsMap(entries[i])) ++maps;
    }
    EXPECT_EQ(maps, 3u);

    const char* const keys[3] = { "hydro.biome.soil_capacity", "hydro.biome.infil_rate", "hydro.biome.veg_factor" };
    for (uint32_t m = 0; m < 3; ++m)
    {
        const Json::Value* e = Entry(keys[m]);
        ASSERT_NE(e, nullptr) << keys[m];
        EXPECT_EQ((*e)["keyRef"].asString(), "draoi.biomes/biomes[].id");
        const Json::Value& def = (*e)["default"];
        EXPECT_EQ(def.getMemberNames().size(), Reg().Count()) << keys[m];
        for (uint32_t b = 0; b < Reg().Count(); ++b)
        {
            const char* id = Reg().IdText(b);
            ASSERT_TRUE(def.isMember(id)) << keys[m] << " lacks " << id;
            const double v = def[id].asDouble();
            EXPECT_LE((*e)["min"].asDouble(), v) << keys[m] << " " << id;
            EXPECT_GE((*e)["max"].asDouble(), v) << keys[m] << " " << id;
        }
        for (const Row& r : kRows)
        {
            const float expected = m == 0 ? r.soil : (m == 1 ? r.infil : r.veg);
            EXPECT_NEAR(def[r.id].asDouble(), expected, 1e-6) << keys[m] << " " << r.id;
        }
    }
}
