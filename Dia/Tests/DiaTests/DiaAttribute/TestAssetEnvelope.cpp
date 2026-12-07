#include <gtest/gtest.h>

#include <DiaAttribute/AssetEnvelope.h>
#include <DiaAttribute/Testing/EnvelopeTestHelpers.h>

using namespace Dia::Attribute;

namespace
{
    EnvelopeSpec Spec() { return EnvelopeSpec{ Dia::Core::StringCRC("test.format"), 2 }; }
    EnvelopeResult Check(const char* json) { return CheckEnvelope(ParseJsonLiteral(json), Spec()); }
}

TEST(AssetEnvelope, CurrentVersionIsOk)
{
    const EnvelopeResult r = Check(R"({"format":"test.format","version":2})");
    EXPECT_EQ(r.status, EnvelopeStatus::Ok);
    EXPECT_EQ(r.fileVersion, 2);
    EXPECT_TRUE(EnvelopeLoads(r.status));
    EXPECT_NE(r.message, nullptr);
}

TEST(AssetEnvelope, OlderVersionLoads)
{
    const EnvelopeResult r = Check(R"({"format":"test.format","version":1})");
    EXPECT_EQ(r.status, EnvelopeStatus::Older);
    EXPECT_EQ(r.fileVersion, 1);
    EXPECT_TRUE(EnvelopeLoads(r.status));
}

TEST(AssetEnvelope, NewerVersionIsTooNew)
{
    const EnvelopeResult r = Check(R"({"format":"test.format","version":3})");
    EXPECT_EQ(r.status, EnvelopeStatus::TooNew);
    EXPECT_EQ(r.fileVersion, 3);
    EXPECT_FALSE(EnvelopeLoads(r.status));
}

TEST(AssetEnvelope, MissingFormat)
{
    EXPECT_EQ(Check(R"({"version":2})").status, EnvelopeStatus::MissingFormat);
    EXPECT_EQ(Check(R"({"format":5,"version":2})").status, EnvelopeStatus::MissingFormat);
    EXPECT_EQ(Check(R"([1,2])").status, EnvelopeStatus::MissingFormat);
    EXPECT_EQ(Check(R"("text")").status, EnvelopeStatus::MissingFormat);
    EXPECT_EQ(Check("null").status, EnvelopeStatus::MissingFormat);
    EXPECT_FALSE(EnvelopeLoads(EnvelopeStatus::MissingFormat));
}

TEST(AssetEnvelope, WrongFormat)
{
    const EnvelopeResult r = Check(R"({"format":"other.format","version":2})");
    EXPECT_EQ(r.status, EnvelopeStatus::WrongFormat);
    EXPECT_FALSE(EnvelopeLoads(r.status));
}

TEST(AssetEnvelope, MissingVersion)
{
    const EnvelopeResult r = Check(R"({"format":"test.format"})");
    EXPECT_EQ(r.status, EnvelopeStatus::MissingVersion);
    EXPECT_FALSE(EnvelopeLoads(r.status));
}

TEST(AssetEnvelope, VersionAsRealIsBad)
{
    EXPECT_EQ(Check(R"({"format":"test.format","version":2.5})").status, EnvelopeStatus::BadVersion);
}

TEST(AssetEnvelope, VersionAsStringIsBad)
{
    EXPECT_EQ(Check(R"({"format":"test.format","version":"2"})").status, EnvelopeStatus::BadVersion);
}

TEST(AssetEnvelope, VersionAsBoolIsBad)
{
    EXPECT_EQ(Check(R"({"format":"test.format","version":true})").status, EnvelopeStatus::BadVersion);
}

TEST(AssetEnvelope, VersionAsNullIsBad)
{
    EXPECT_EQ(Check(R"({"format":"test.format","version":null})").status, EnvelopeStatus::BadVersion);
}

TEST(AssetEnvelope, VersionOutsideInt32IsBad)
{
    EXPECT_EQ(Check(R"({"format":"test.format","version":4294967296})").status, EnvelopeStatus::BadVersion);
    EXPECT_EQ(Check(R"({"format":"test.format","version":-4294967296})").status, EnvelopeStatus::BadVersion);
}

TEST(AssetEnvelope, OnlyOkAndOlderLoad)
{
    EXPECT_TRUE(EnvelopeLoads(EnvelopeStatus::Ok));
    EXPECT_TRUE(EnvelopeLoads(EnvelopeStatus::Older));
    EXPECT_FALSE(EnvelopeLoads(EnvelopeStatus::TooNew));
    EXPECT_FALSE(EnvelopeLoads(EnvelopeStatus::MissingFormat));
    EXPECT_FALSE(EnvelopeLoads(EnvelopeStatus::WrongFormat));
    EXPECT_FALSE(EnvelopeLoads(EnvelopeStatus::MissingVersion));
    EXPECT_FALSE(EnvelopeLoads(EnvelopeStatus::BadVersion));
}

// ---- WriteEnvelope / SerialiseStable (AC 2). No golden-file convention exists in DiaTests
// (goldens are built in code), so the golden text below is an inline expected string.

TEST(AssetEnvelopeWrite, SetsFormatAndVersionOnNullRoot)
{
    Json::Value root;
    WriteEnvelope(root, "test.format", 3);
    ASSERT_TRUE(root.isObject());
    EXPECT_EQ(root["format"].asString(), "test.format");
    EXPECT_EQ(root["version"].asInt(), 3);
}

TEST(AssetEnvelopeWrite, OverwritesExistingEnvelopeKeys)
{
    Json::Value root = ParseJsonLiteral(R"({"format":"old","version":1,"x":5})");
    WriteEnvelope(root, "new", 2);
    EXPECT_EQ(root["format"].asString(), "new");
    EXPECT_EQ(root["version"].asInt(), 2);
    EXPECT_EQ(root["x"].asInt(), 5);
}

TEST(AssetEnvelopeWrite, WrittenEnvelopeChecksOk)
{
    Json::Value root;
    WriteEnvelope(root, "test.format", 2);
    EXPECT_EQ(CheckEnvelope(root, Spec()).status, EnvelopeStatus::Ok);
}

TEST(AssetEnvelopeStable, FormatThenVersionThenSortedEvenWithEarlierKeys)
{
    Json::Value root = ParseJsonLiteral(R"({"zeta":1,"a":2,"Alpha":3,"m":4})");
    WriteEnvelope(root, "f.id", 1);
    const std::string expected =
        "{\n"
        "  \"format\": \"f.id\",\n"
        "  \"version\": 1,\n"
        "  \"Alpha\": 3,\n"
        "  \"a\": 2,\n"
        "  \"m\": 4,\n"
        "  \"zeta\": 1\n"
        "}\n";
    EXPECT_EQ(SerialiseStable(root), expected);
}

TEST(AssetEnvelopeStable, GoldenText)
{
    Json::Value root = ParseJsonLiteral(
        R"({"wind":{"speed":0.8000000119,"dir":[1,2.5,{"z":true,"b":"s"}]},"count":7,"name":"a\"b\n","off":false,"none":null,"basedOn":"00ff"})");
    WriteEnvelope(root, "weather.params", 1);
    const std::string expected =
        "{\n"
        "  \"format\": \"weather.params\",\n"
        "  \"version\": 1,\n"
        "  \"basedOn\": \"00ff\",\n"
        "  \"count\": 7,\n"
        "  \"name\": \"a\\\"b\\n\",\n"
        "  \"none\": null,\n"
        "  \"off\": false,\n"
        "  \"wind\": {\n"
        "    \"dir\": [\n"
        "      1,\n"
        "      2.5,\n"
        "      {\n"
        "        \"b\": \"s\",\n"
        "        \"z\": true\n"
        "      }\n"
        "    ],\n"
        "    \"speed\": 0.800000012\n"
        "  }\n"
        "}\n";
    EXPECT_EQ(SerialiseStable(root), expected);
}

TEST(AssetEnvelopeStable, SameTextRegardlessOfInsertionOrder)
{
    Json::Value a = ParseJsonLiteral(R"({"p":1,"q":{"y":2,"x":3}})");
    Json::Value b = ParseJsonLiteral(R"({"q":{"x":3,"y":2},"p":1})");
    WriteEnvelope(a, "f", 1);
    WriteEnvelope(b, "f", 1);
    EXPECT_EQ(SerialiseStable(a), SerialiseStable(b));
}

TEST(AssetEnvelopeStable, RoundsToNineSignificantDigits)
{
    Json::Value root;
    WriteEnvelope(root, "f", 1);
    root["a"] = 0.80000000001;
    root["b"] = 1.23456789012345;
    root["c"] = 100.0;
    root["d"] = 0.1;
    root["e"] = 12345678901234;
    const std::string text = SerialiseStable(root);
    EXPECT_NE(text.find("\"a\": 0.8,"), std::string::npos) << text;
    EXPECT_NE(text.find("\"b\": 1.23456789,"), std::string::npos) << text;
    EXPECT_NE(text.find("\"c\": 100,"), std::string::npos) << text;
    EXPECT_NE(text.find("\"d\": 0.1,"), std::string::npos) << text;
    EXPECT_NE(text.find("\"e\": 12345678901234\n"), std::string::npos) << text;
}

TEST(AssetEnvelopeStable, EmptyObjectAndEmptyArray)
{
    Json::Value root = Json::Value(Json::objectValue);
    EXPECT_EQ(SerialiseStable(root), "{}\n");
    Json::Value withEmpty = ParseJsonLiteral(R"({"o":{},"a":[]})");
    WriteEnvelope(withEmpty, "f", 1);
    const std::string expected =
        "{\n  \"format\": \"f\",\n  \"version\": 1,\n  \"a\": [],\n  \"o\": {}\n}\n";
    EXPECT_EQ(SerialiseStable(withEmpty), expected);
}

TEST(AssetEnvelopeStable, OutputParsesBackToSameDocument)
{
    Json::Value root = ParseJsonLiteral(R"({"k":[1,2,{"n":0.25}],"s":"t"})");
    WriteEnvelope(root, "f", 1);
    EXPECT_EQ(ParseJsonLiteral(SerialiseStable(root)), root);
}
