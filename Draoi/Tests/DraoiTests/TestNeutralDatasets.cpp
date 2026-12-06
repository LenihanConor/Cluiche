// Spec: docs/specs/applications/draoi/systems/draoitestdatasets/neutral-datasets-and-host.md
// The Draoi-owned neutral test data (Testing/Data) and the host file DraoiTestAssetPaths.cpp that injects it.
#include <gtest/gtest.h>

#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldTerrain/Testing/BiomeTestGrids.h>
#include <DraoiHexWorldTerrain/Testing/NeutralGuaranteeSpec.h>
#include <DraoiHexWorldTerrain/Testing/TerrainTestHost.h>
#include <DraoiHexWorldTerrain/Testing/TestNodeKinds.h>
#include <DraoiHexWorldTerrain/Testing/TestSeedNames.h>

#include <cmath>
#include <string>

using namespace Draoi::HexWorld;
using namespace Draoi::HexWorld::Testing;

TEST(NeutralDatasets, BiomeRegistryLoads)
{
    const char* ids[] = { "Biome.Grassland", "Biome.Scrub", "Biome.Ocean", "Biome.Lake", "Biome.Volcanic", "Biome.Tundra",
                          "Biome.TemperateForest", "Biome.Rainforest", "Biome.Wetland", "Biome.Alpine", "Biome.Desert" };
    const BiomeRegistry& reg = ShippedBiomeRegistry();
    for (const char* id : ids)
    {
        EXPECT_NE(reg.Find(Dia::Core::StringCRC(id)), kNoBiome) << id;
    }
}

TEST(NeutralDatasets, ExtraBiomeRegistryHasSavanna)
{
    EXPECT_EQ(ShippedBiomeRegistry().Find(Dia::Core::StringCRC("Biome.Savanna")), kNoBiome);
    EXPECT_NE(ExtraBiomeRegistry().Find(Dia::Core::StringCRC("Biome.Savanna")), kNoBiome);
}

TEST(NeutralDatasets, StrataLoad)
{
    const StratumTable& strata = ShippedStratumTable();
    ASSERT_EQ(strata.SetCount(), 1u);
    ASSERT_NE(strata.Depth(), nullptr);
    ASSERT_EQ(strata.Count(), 3u);
    EXPECT_STREQ(strata.Name(1), "Shore");
    EXPECT_STREQ(strata.Name(2), "Reach");
    EXPECT_STREQ(strata.Name(3), "Interior");
    float sum = 0.0f;
    for (uint32_t i = 0; i < strata.Depth()->count; ++i)
    {
        sum += strata.Depth()->strata[i].share;
    }
    EXPECT_NEAR(sum, 1.0f, 1e-4f);
}

TEST(NeutralDatasets, GuaranteeSpecLoads)
{
    const GuaranteeSpec& spec = NeutralGuaranteeSpec();
    EXPECT_EQ(spec.guarantees.size(), 3u);
    EXPECT_EQ(spec.siteKinds.size(), 4u);
    EXPECT_NE(spec.FindKind("Draoi.Site.A"), nullptr);
    EXPECT_NE(spec.FindKind("Draoi.Site.D"), nullptr);
    EXPECT_NE(spec.FindGuarantee("Draoi.Guarantee.AtoB"), nullptr);
}

TEST(NeutralDatasets, TestSessionConstructs)
{
    EXPECT_FALSE(TestSidecarText().empty());
    const TerrainRules rules = TestRules();
    (void)rules;
    TestSession session;
    (void)session;
}

TEST(NeutralDatasets, SmallGenerationRuns)
{
    TestSession session;
    (void)session;
    const BiomeRegistry& reg   = ShippedBiomeRegistry();
    const BiomeIndex     ocean = reg.Find(Dia::Core::StringCRC("Biome.Ocean"));
    ASSERT_NE(ocean, kNoBiome);

    BiomeGrid g(8, 8);
    for (int y = 0; y < 8; ++y)
    {
        g.SetWater(g.Index(0, y), WaterSource::Ocean);
    }
    const BiomeResult r = RunBiomes(g, TestRules());
    ASSERT_EQ(r.biome.size(), 64u);
    for (int y = 0; y < 8; ++y)
    {
        EXPECT_EQ(r.At(g.Index(0, y)), ocean) << "ocean row " << y;
        for (int x = 1; x < 8; ++x)
        {
            const BiomeIndex b = r.At(g.Index(x, y));
            EXPECT_NE(b, kNoBiome) << x << "," << y;
            EXPECT_NE(b, ocean) << x << "," << y;
            EXPECT_LT(static_cast<uint32_t>(b), 99u) << x << "," << y;   // overwritten from the 99 sentinel
        }
    }
}

TEST(NeutralDatasets, NodeKindsAndSeedsAreNeutral)
{
    const NodeKindIds expected = NeutralNodeKindIds();
    const NodeKindIds& actual  = TestNodeKinds();
    EXPECT_EQ(actual.corridor, expected.corridor);
    EXPECT_EQ(actual.river, expected.river);
    EXPECT_EQ(actual.hunting, expected.hunting);
    EXPECT_EQ(actual.resource, expected.resource);
    EXPECT_EQ(TestStepSeedNames().regions, NeutralStepSeedNames().regions);
}

TEST(NeutralDatasetsDeathTest, UnsetTerrainConfigAborts)
{
    EXPECT_DEATH(
        {
            ResetTerrainTestConfigForTest();
            (void)TestNodeKinds();
        },
        "terrain test config not set");
}

TEST(NeutralDatasetsDeathTest, MissingAssetAborts)
{
    EXPECT_DEATH({ (void)Detail::ResolveAsset("Draoi/does/not/exist.json"); }, "asset path not set or not found");
}
