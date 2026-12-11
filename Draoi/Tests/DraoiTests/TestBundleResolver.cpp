#include <gtest/gtest.h>
#include <DraoiHexWorldAssetBundle/BundleResolver.h>
#include <DraoiHexWorldAssetBundle/WorldBundleSpec.h>
#include <DiaAttribute/AssetEnvelope.h>
#include <DiaCore/Json/external/json/json.h>

#include <algorithm>
#include <cstdint>
#include <string>

using namespace Draoi::HexWorld::AssetBundle;

namespace
{
    const char* kHead = "\"format\":\"cow.world_bundle\",\"version\":1,\"displayName\":\"Isle\"";

    BundleParseResult P(const std::string& body)
    {
        return ParseWorldBundle("{" + std::string(kHead) + (body.empty() ? "" : "," + body) + "}");
    }
}

TEST(TestBundleResolver, AcceptsBaked)
{
    const auto r = P("\"terrain\":{\"baked\":\"a/b.terrain\"}");
    ASSERT_TRUE(r.ok) << r.error;
    EXPECT_EQ(r.spec.displayName, "Isle");
    EXPECT_FALSE(r.spec.terrain.isPreset);
    EXPECT_EQ(r.spec.terrain.baked, "a/b.terrain");
    EXPECT_TRUE(r.warnings.empty());
}

TEST(TestBundleResolver, AcceptsPresetEachSize)
{
    const char* names[] = { "Small", "Standard", "Large" };
    const WorldSize sizes[] = { WorldSize::Small, WorldSize::Standard, WorldSize::Large };
    for (int i = 0; i < 3; ++i)
    {
        const auto r = P(std::string("\"terrain\":{\"preset\":\"p1\",\"seed\":42,\"size\":\"") + names[i] + "\"}");
        ASSERT_TRUE(r.ok) << r.error;
        EXPECT_TRUE(r.spec.terrain.isPreset);
        EXPECT_EQ(r.spec.terrain.preset, "p1");
        EXPECT_EQ(r.spec.terrain.seed, 42u);
        EXPECT_EQ(r.spec.terrain.size, sizes[i]);
    }
}

TEST(TestBundleResolver, AcceptsWithOptionalParts)
{
    const auto r = P("\"terrain\":{\"baked\":\"t\"},\"weather\":\"w\",\"ecology\":\"e\",\"hydro\":\"h\",\"startState\":\"s\"");
    ASSERT_TRUE(r.ok) << r.error;
    EXPECT_EQ(r.spec.weather, "w");
    EXPECT_EQ(r.spec.ecology, "e");
    EXPECT_EQ(r.spec.hydro, "h");
    EXPECT_EQ(r.spec.startState, "s");
}

TEST(TestBundleResolver, AcceptsWithoutOptionalParts)
{
    const auto r = P("\"terrain\":{\"baked\":\"t\"}");
    ASSERT_TRUE(r.ok) << r.error;
    EXPECT_TRUE(r.spec.weather.empty());
    EXPECT_TRUE(r.spec.ecology.empty());
    EXPECT_TRUE(r.spec.hydro.empty());
    EXPECT_TRUE(r.spec.startState.empty());
}

TEST(TestBundleResolver, AcceptsOlderVersion)
{
    // Current version is 1; a version-0 file is Older and must load.
    const auto r = ParseWorldBundle("{\"format\":\"cow.world_bundle\",\"version\":0,\"displayName\":\"x\",\"terrain\":{\"baked\":\"t\"}}");
    ASSERT_TRUE(r.ok) << r.error;
}

TEST(TestBundleResolver, RejectsTooNew)
{
    const auto r = ParseWorldBundle("{\"format\":\"cow.world_bundle\",\"version\":2,\"displayName\":\"x\",\"terrain\":{\"baked\":\"t\"}}");
    EXPECT_FALSE(r.ok);
    EXPECT_FALSE(r.error.empty());
}

TEST(TestBundleResolver, RejectsWrongFormat)
{
    const auto r = ParseWorldBundle("{\"format\":\"other\",\"version\":1,\"displayName\":\"x\",\"terrain\":{\"baked\":\"t\"}}");
    EXPECT_FALSE(r.ok);
}

TEST(TestBundleResolver, RejectsMissingFormatAndVersion)
{
    EXPECT_FALSE(ParseWorldBundle("{\"version\":1,\"displayName\":\"x\",\"terrain\":{\"baked\":\"t\"}}").ok);
    EXPECT_FALSE(ParseWorldBundle("{\"format\":\"cow.world_bundle\",\"displayName\":\"x\",\"terrain\":{\"baked\":\"t\"}}").ok);
}

TEST(TestBundleResolver, RejectsMissingTerrain)
{
    EXPECT_FALSE(P("").ok);
}

TEST(TestBundleResolver, RejectsUnknownTerrainShape)
{
    EXPECT_FALSE(P("\"terrain\":{}").ok);
    EXPECT_FALSE(P("\"terrain\":{\"mesh\":\"x\"}").ok);
}

TEST(TestBundleResolver, RejectsBothTerrainShapes)
{
    EXPECT_FALSE(P("\"terrain\":{\"baked\":\"t\",\"preset\":\"p\",\"seed\":1,\"size\":\"Small\"}").ok);
}

TEST(TestBundleResolver, RejectsBadSize)
{
    EXPECT_FALSE(P("\"terrain\":{\"preset\":\"p\",\"seed\":1,\"size\":\"Huge\"}").ok);
    EXPECT_FALSE(P("\"terrain\":{\"preset\":\"p\",\"seed\":1,\"size\":3}").ok);
}

TEST(TestBundleResolver, RejectsPresetMissingSeedOrSize)
{
    EXPECT_FALSE(P("\"terrain\":{\"preset\":\"p\",\"size\":\"Small\"}").ok);
    EXPECT_FALSE(P("\"terrain\":{\"preset\":\"p\",\"seed\":1}").ok);
}

TEST(TestBundleResolver, RejectsBadSeedType)
{
    EXPECT_FALSE(P("\"terrain\":{\"preset\":\"p\",\"seed\":\"7\",\"size\":\"Small\"}").ok);
    EXPECT_FALSE(P("\"terrain\":{\"preset\":\"p\",\"seed\":-1,\"size\":\"Small\"}").ok);
    EXPECT_FALSE(P("\"terrain\":{\"preset\":\"p\",\"seed\":1.5,\"size\":\"Small\"}").ok);
}

TEST(TestBundleResolver, RejectsNonStringPath)
{
    EXPECT_FALSE(P("\"terrain\":{\"baked\":\"t\"},\"weather\":5").ok);
    EXPECT_FALSE(P("\"terrain\":{\"baked\":5}").ok);
    EXPECT_FALSE(P("\"terrain\":{\"baked\":\"t\"},\"hydro\":[\"a\"]").ok);
}

TEST(TestBundleResolver, RejectsWrongTypedDisplayName)
{
    const auto r = ParseWorldBundle("{\"format\":\"cow.world_bundle\",\"version\":1,\"displayName\":7,\"terrain\":{\"baked\":\"t\"}}");
    EXPECT_FALSE(r.ok);
}

TEST(TestBundleResolver, RejectsNonObjectRootAndBadText)
{
    EXPECT_FALSE(ParseWorldBundle("[1,2]").ok);
    EXPECT_FALSE(ParseWorldBundle("not json").ok);
    EXPECT_FALSE(ParseWorldBundle("").ok);
}

TEST(TestBundleResolver, UnknownKeyIsWarningNotError)
{
    const auto r = P("\"terrain\":{\"baked\":\"t\"},\"mystery\":1");
    ASSERT_TRUE(r.ok) << r.error;
    ASSERT_EQ(r.warnings.size(), 1u);
    EXPECT_NE(r.warnings[0].find("mystery"), std::string::npos);
}

TEST(TestBundleResolver, SeedAbove2Pow53RoundTrips)
{
    const uint64_t seed = 18446744073709551557ull;
    const auto r = P("\"terrain\":{\"preset\":\"p\",\"seed\":" + std::to_string(seed) + ",\"size\":\"Large\"}");
    ASSERT_TRUE(r.ok) << r.error;
    EXPECT_EQ(r.spec.terrain.seed, seed);

    const std::string text = Dia::Attribute::SerialiseStable(ToJson(r.spec));
    const auto again = ParseWorldBundle(text);
    ASSERT_TRUE(again.ok) << again.error;
    EXPECT_EQ(again.spec.terrain.seed, seed);
}

TEST(TestBundleResolver, SerialiseStableRoundTripEqualSpec)
{
    const auto r = P("\"terrain\":{\"preset\":\"p\",\"seed\":9007199254740993,\"size\":\"Standard\"},\"weather\":\"w\",\"startState\":\"s\"");
    ASSERT_TRUE(r.ok) << r.error;
    const std::string text = Dia::Attribute::SerialiseStable(ToJson(r.spec));
    const auto again = ParseWorldBundle(text);
    ASSERT_TRUE(again.ok) << again.error;
    EXPECT_TRUE(again.spec == r.spec);
    EXPECT_EQ(Dia::Attribute::SerialiseStable(ToJson(again.spec)), text);
}

TEST(TestBundleResolver, RoundTripBaked)
{
    const auto r = P("\"terrain\":{\"baked\":\"t\"},\"ecology\":\"e\"");
    ASSERT_TRUE(r.ok) << r.error;
    const auto again = ParseWorldBundle(Dia::Attribute::SerialiseStable(ToJson(r.spec)));
    ASSERT_TRUE(again.ok) << again.error;
    EXPECT_TRUE(again.spec == r.spec);
}
