#include <gtest/gtest.h>
#include <DraoiHexWorldAssetBundle/WorldContentHash.h>
#include <DiaCore/Json/external/json/json.h>

#include <string>

using Draoi::HexWorld::AssetBundle::WorldContentHash;

namespace
{
    Json::Value Parse(const std::string& text)
    {
        Json::Value v;
        Json::Reader reader;
        EXPECT_TRUE(reader.parse(text, v));
        return v;
    }
}

TEST(TestWorldContentHash, KnownAnswerSingleKey)
{
    EXPECT_EQ(WorldContentHash(Parse("{\"a\":1}")), "9c3e82dd6fcae8b1");
}

TEST(TestWorldContentHash, KnownAnswerEmptyObject)
{
    EXPECT_EQ(WorldContentHash(Parse("{}")), "08f44b07b5901a25");
}

TEST(TestWorldContentHash, KnownAnswerArray)
{
    EXPECT_EQ(WorldContentHash(Parse("[1, 2]")), "6a12f12d4705a9b6");
}

TEST(TestWorldContentHash, FormattingIndependent)
{
    const Json::Value a = Parse("{\"a\":1,\"b\":[1,2,{\"c\":\"x\"}]}");
    const Json::Value b = Parse("{\n  \"a\" : 1,\n\t\"b\" : [ 1 , 2 , { \"c\" : \"x\" } ]\n}\n");
    EXPECT_EQ(WorldContentHash(a), WorldContentHash(b));
}

TEST(TestWorldContentHash, KeyOrderIndependent)
{
    const Json::Value a = Parse("{\"a\":1,\"b\":{\"x\":1,\"y\":2}}");
    const Json::Value b = Parse("{\"b\":{\"y\":2,\"x\":1},\"a\":1}");
    EXPECT_EQ(WorldContentHash(a), WorldContentHash(b));

    Json::Value c(Json::objectValue);
    c["b"]["y"] = 2;
    c["b"]["x"] = 1;
    c["a"] = 1;
    EXPECT_EQ(WorldContentHash(a), WorldContentHash(c));
}

TEST(TestWorldContentHash, OneCellChangeChangesHash)
{
    const Json::Value a = Parse("{\"cells\":[1,2,3,4]}");
    const Json::Value b = Parse("{\"cells\":[1,2,3,5]}");
    EXPECT_NE(WorldContentHash(a), WorldContentHash(b));
}

TEST(TestWorldContentHash, ArrayOrderSensitive)
{
    EXPECT_NE(WorldContentHash(Parse("[1,2]")), WorldContentHash(Parse("[2,1]")));
}

TEST(TestWorldContentHash, OutputIsSixteenLowerHexDigits)
{
    const std::string h = WorldContentHash(Parse("{\"a\":\"quote\\\"d\",\"b\":1.5,\"c\":null,\"d\":true}"));
    ASSERT_EQ(h.size(), 16u);
    for (char ch : h)
    {
        EXPECT_TRUE((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'));
    }
}

TEST(TestWorldContentHash, IntegerAndDoubleDiffer)
{
    EXPECT_NE(WorldContentHash(Parse("{\"a\":1}")), WorldContentHash(Parse("{\"a\":1.5}")));
}
