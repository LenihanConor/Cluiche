// Spec: docs/specs/applications/draoi/systems/draoitestdatasets/neutral-datasets-and-host.md
// The Draoi-owned neutral test data (Testing/Data) and the host file DraoiTestAssetPaths.cpp that injects it.
#include <gtest/gtest.h>

#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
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
