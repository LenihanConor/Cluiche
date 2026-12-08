// Hydrology Feature 1 task 3: HydrologyParameters struct and the temporary literal test-parameter builder (AC 3, struct half).
#include <gtest/gtest.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldHydrology/HydrologyParameters.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestParams.h>

#include <cstdint>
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
