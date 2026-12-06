// CoW shipped-data checks (DraoiTestDatasets Feature 4): the shipped biomes, strata (+ sidecar) and the node-kind and
// seed-name constants load and agree with the shipped guarantee spec. Each has a malformed copy as a negative case.
// Already covered elsewhere in CoWTests (not repeated here): guarantees.json load + malformed copies (TestGuaranteeSpec),
// terrain_rules.schema.json (TestTerrainRulesSidecar), world-gen presets (TestWorldShapePreset), influence kinds
// (TestWeatherInfluenceCatalogue), world-gen and biome schemas (TestWorldGenSchema).
#include <gtest/gtest.h>

#include <DraoiHexWorld/BiomeRegistry.h>
#include <DraoiHexWorld/StratumTable.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <Shared/CoWNodeKinds.h>
#include <Shared/CoWStepSeedNames.h>
#include <Shared/WorldGeneration/CoWTesting/GuaranteeSpecTestHelpers.h>

#include <set>
#include <string>

namespace
{
    using namespace Draoi::HexWorld;
    namespace T = Draoi::HexWorld::Testing;

    std::string Replace(std::string text, const std::string& from, const std::string& to)
    {
        const size_t at = text.find(from);
        EXPECT_NE(at, std::string::npos) << "fixture text '" << from << "' not found";
        if (at != std::string::npos) { text.replace(at, from.size(), to); }
        return text;
    }

    std::string BiomesText()  { return T::Detail::ReadFileText(T::ShippedBiomesPath()); }
    std::string StrataText()  { return T::Detail::ReadFileText(T::ShippedStrataPath()); }
    std::string StrataSide()  { return T::Detail::ReadFileText(T::ShippedStratumSidecarPath()); }

    bool LoadBiomes(const std::string& text, RegistryError* err = nullptr)
    {
        BiomeRegistry reg;
        RegistryError local;
        return reg.LoadFromText(text.c_str(), T::ShippedStratumTable(), err ? *err : local);
    }

    bool LoadStrata(const std::string& strata, const std::string& sidecar)
    {
        StratumTable table;
        StratumError err;
        return table.LoadFromText(strata.c_str(), sidecar.c_str(), err);
    }
}

TEST(CoWShippedBiomes, ShippedFileLoadsAgainstTheShippedStrata)
{
    ASSERT_FALSE(BiomesText().empty());
    RegistryError err;
    EXPECT_TRUE(LoadBiomes(BiomesText(), &err)) << err.field.AsCStr() << " " << err.id.AsCStr() << ": " << err.reason.AsCStr();
}

TEST(CoWShippedBiomes, ShippedSchemaIsTheBiomesSidecar)
{
    const std::string schema = T::Detail::ReadFileText(
        T::Detail::FindUpwards("Cluiche/Assets/CoW/Global/World/biomes.schema.json", false));
    EXPECT_NE(schema.find("\"for\": \"draoi.biomes\""), std::string::npos);
}

TEST(CoWShippedBiomes, WrongFormatFails)
{
    RegistryError err;
    EXPECT_FALSE(LoadBiomes(Replace(BiomesText(), "\"draoi.biomes\"", "\"cow.other\""), &err));
    EXPECT_STREQ("format", err.field.AsCStr());
}

TEST(CoWShippedBiomes, TruncatedDocumentFails)
{
    const std::string text = BiomesText();
    EXPECT_FALSE(LoadBiomes(text.substr(0, text.size() / 2)));
}

TEST(CoWShippedBiomes, DuplicateIdFails)
{
    EXPECT_FALSE(LoadBiomes(Replace(BiomesText(), "\"Biome.Lake\"", "\"Biome.Ocean\"")));
}

TEST(CoWShippedStrata, ShippedFileAndSidecarLoad)
{
    ASSERT_FALSE(StrataText().empty());
    ASSERT_FALSE(StrataSide().empty());
    EXPECT_TRUE(LoadStrata(StrataText(), StrataSide()));
}

TEST(CoWShippedStrata, ShippedStrataNamesAreTheCoWOnes)
{
    const StratumTable& t = T::ShippedStratumTable();
    EXPECT_EQ("FirstShores", std::string(t.Name(1)));
    EXPECT_EQ("WildReaches", std::string(t.Name(2)));
    EXPECT_EQ("AncientInteriors", std::string(t.Name(3)));
}

TEST(CoWShippedStrata, WrongFormatFails)
{
    EXPECT_FALSE(LoadStrata(Replace(StrataText(), "\"draoi.strata\"", "\"cow.other\""), StrataSide()));
}

TEST(CoWShippedStrata, TruncatedStrataFails)
{
    const std::string text = StrataText();
    EXPECT_FALSE(LoadStrata(text.substr(0, text.size() / 2), StrataSide()));
}

TEST(CoWShippedStrata, MalformedOrEmptySidecarFails)
{
    const std::string side = StrataSide();
    EXPECT_FALSE(LoadStrata(StrataText(), side.substr(0, side.size() / 2)));
    EXPECT_FALSE(LoadStrata(StrataText(), ""));
}

TEST(CoWNodeKindConstants, KindsAreDistinctAndNotSiteKinds)
{
    const NodeKindIds ids = CoW::WorldGeneration::CoWNodeKindIds();
    std::set<uint32_t> seen;
    for (const Dia::Core::StringCRC id : { ids.corridor, ids.river, ids.hunting, ids.resource })
    {
        EXPECT_TRUE(seen.insert(id.Value()).second);
    }
    namespace S = CoW::WorldGeneration::Testing::SiteKinds;
    for (const Dia::Core::StringCRC id : { S::Hearth(), S::Nexus(), S::DynastyStart(), S::WorldThrone() })
    {
        EXPECT_TRUE(seen.insert(id.Value()).second) << "a site kind id collides with a node kind id";
    }
}

TEST(CoWNodeKindConstants, ShippedGuaranteeSiteKindsMatchTheSiteKindConstants)
{
    namespace S = CoW::WorldGeneration::Testing::SiteKinds;
    const GuaranteeSpec& spec = CoW::WorldGeneration::Testing::ShippedGuaranteeSpec();
    ASSERT_EQ(4u, spec.siteKinds.size());
    EXPECT_TRUE(S::Hearth() == Dia::Core::StringCRC(spec.siteKinds[0].id.c_str()));
    EXPECT_TRUE(S::Nexus() == Dia::Core::StringCRC(spec.siteKinds[1].id.c_str()));
    EXPECT_TRUE(S::DynastyStart() == Dia::Core::StringCRC(spec.siteKinds[2].id.c_str()));
    EXPECT_TRUE(S::WorldThrone() == Dia::Core::StringCRC(spec.siteKinds[3].id.c_str()));
}

TEST(CoWSeedNameConstants, SeedNamesAreDistinctAndShareTheCorridorKindId)
{
    const StepSeedNames n = CoW::WorldGeneration::CoWStepSeedNames();
    EXPECT_TRUE(n.regions != n.nodeCorridor);
    EXPECT_TRUE(n.regions != n.nodeFill);
    EXPECT_TRUE(n.nodeCorridor != n.nodeFill);
    EXPECT_TRUE(n.nodeCorridor == CoW::WorldGeneration::CoWNodeKindIds().corridor);
}
