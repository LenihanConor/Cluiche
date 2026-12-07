#include <gtest/gtest.h>

#include <algorithm>
#include <climits>
#include <cstdint>
#include <cstring>
#include <limits>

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

// ---- Exhaustive edge pass (plan row 13) ----

TEST(AssetEnvelopeEdge, EmptyObjectRootIsMissingFormat)
{
    EXPECT_EQ(Check("{}").status, EnvelopeStatus::MissingFormat);
}

TEST(AssetEnvelopeEdge, VersionZeroAndNegativeAreOlder)
{
    const EnvelopeResult zero = Check(R"({"format":"test.format","version":0})");
    EXPECT_EQ(zero.status, EnvelopeStatus::Older);
    EXPECT_EQ(zero.fileVersion, 0);
    const EnvelopeResult neg = Check(R"({"format":"test.format","version":-5})");
    EXPECT_EQ(neg.status, EnvelopeStatus::Older);
    EXPECT_EQ(neg.fileVersion, -5);
    EXPECT_TRUE(EnvelopeLoads(neg.status));
}

TEST(AssetEnvelopeEdge, VersionInt32Boundaries)
{
    EXPECT_EQ(Check(R"({"format":"test.format","version":2147483647})").status, EnvelopeStatus::TooNew);
    EXPECT_EQ(Check(R"({"format":"test.format","version":2147483648})").status, EnvelopeStatus::BadVersion);
    EXPECT_EQ(Check(R"({"format":"test.format","version":-2147483648})").status, EnvelopeStatus::Older);
    EXPECT_EQ(Check(R"({"format":"test.format","version":-2147483649})").status, EnvelopeStatus::BadVersion);
}

TEST(AssetEnvelopeEdge, VersionInt64AndUint64OverflowAreBad)
{
    EXPECT_EQ(Check(R"({"format":"test.format","version":9223372036854775807})").status, EnvelopeStatus::BadVersion);
    EXPECT_EQ(Check(R"({"format":"test.format","version":-9223372036854775808})").status, EnvelopeStatus::BadVersion);
    EXPECT_EQ(Check(R"({"format":"test.format","version":18446744073709551615})").status, EnvelopeStatus::BadVersion);
    // Beyond uint64 the parser yields a real, which is also BadVersion.
    EXPECT_EQ(Check(R"({"format":"test.format","version":18446744073709551616})").status, EnvelopeStatus::BadVersion);
}

TEST(AssetEnvelopeEdge, VersionAsArrayOrObjectIsBad)
{
    EXPECT_EQ(Check(R"({"format":"test.format","version":[2]})").status, EnvelopeStatus::BadVersion);
    EXPECT_EQ(Check(R"({"format":"test.format","version":{"v":2}})").status, EnvelopeStatus::BadVersion);
}

TEST(AssetEnvelopeEdge, FormatOfWrongJsonTypeIsMissingFormat)
{
    EXPECT_EQ(Check(R"({"format":null,"version":2})").status, EnvelopeStatus::MissingFormat);
    EXPECT_EQ(Check(R"({"format":true,"version":2})").status, EnvelopeStatus::MissingFormat);
    EXPECT_EQ(Check(R"({"format":1.5,"version":2})").status, EnvelopeStatus::MissingFormat);
    EXPECT_EQ(Check(R"({"format":["test.format"],"version":2})").status, EnvelopeStatus::MissingFormat);
    EXPECT_EQ(Check(R"({"format":{"a":1},"version":2})").status, EnvelopeStatus::MissingFormat);
}

TEST(AssetEnvelopeEdge, EmptyStringFormatIsWrongFormat)
{
    EXPECT_EQ(Check(R"({"format":"","version":2})").status, EnvelopeStatus::WrongFormat);
}

TEST(AssetEnvelopeEdge, FormatIsCaseSensitiveAndExact)
{
    EXPECT_EQ(Check(R"({"format":"Test.Format","version":2})").status, EnvelopeStatus::WrongFormat);
    EXPECT_EQ(Check(R"({"format":"test.format ","version":2})").status, EnvelopeStatus::WrongFormat);
}

TEST(AssetEnvelopeEdge, FormatWithEmbeddedNulDoesNotAliasRealFormat)
{
    EXPECT_EQ(Check(R"({"format":"test.format\u0000junk","version":2})").status, EnvelopeStatus::WrongFormat);
}

TEST(AssetEnvelopeEdge, WrongFormatTakesPriorityOverBadVersion)
{
    EXPECT_EQ(Check(R"({"format":"other","version":"x"})").status, EnvelopeStatus::WrongFormat);
    EXPECT_EQ(Check(R"({"format":"test.format"})").status, EnvelopeStatus::MissingVersion);
}

TEST(AssetEnvelopeEdge, MessageIsNeverNullForAnyStatus)
{
    const char* docs[] = { "null", "{}", R"({"format":"x","version":1})", R"({"format":"test.format"})",
                           R"({"format":"test.format","version":"a"})", R"({"format":"test.format","version":9})",
                           R"({"format":"test.format","version":1})", R"({"format":"test.format","version":2})" };
    for (const char* d : docs)
    {
        const EnvelopeResult r = Check(d);
        ASSERT_NE(r.message, nullptr) << d;
        EXPECT_GT(std::strlen(r.message), 0u) << d;
    }
}

TEST(AssetEnvelopeEdge, ExtraKeysDoNotAffectCheck)
{
    EXPECT_EQ(Check(R"({"format":"test.format","version":2,"basedOn":"zz","other":[1]})").status, EnvelopeStatus::Ok);
}

TEST(AssetEnvelopeEdge, CheckDoesNotMutateRoot)
{
    const Json::Value root = ParseJsonLiteral(R"({"format":"test.format","version":2})");
    const Json::Value copy = root;
    CheckEnvelope(root, Spec());
    EXPECT_EQ(root, copy);
    const Json::Value missing = ParseJsonLiteral(R"({"x":1})");
    CheckEnvelope(missing, Spec());
    EXPECT_FALSE(missing.isMember("format"));
}

TEST(AssetEnvelopeEdgeWrite, NullFormatPointerWritesEmptyString)
{
    Json::Value root;
    WriteEnvelope(root, nullptr, 1);
    EXPECT_EQ(root["format"].asString(), "");
    EXPECT_EQ(root["version"].asInt(), 1);
}

TEST(AssetEnvelopeEdgeWrite, NonObjectRootBecomesObject)
{
    Json::Value arr = ParseJsonLiteral("[1,2]");
    WriteEnvelope(arr, "f", 1);
    ASSERT_TRUE(arr.isObject());
    EXPECT_EQ(arr.size(), 2u);
    Json::Value str("text");
    WriteEnvelope(str, "f", 1);
    EXPECT_TRUE(str.isObject());
}

TEST(AssetEnvelopeEdgeWrite, ExtremeVersionsRoundTripThroughCheck)
{
    for (int32_t v : { 0, -1, INT32_MAX, INT32_MIN })
    {
        Json::Value root;
        WriteEnvelope(root, "test.format", v);
        const EnvelopeResult r = CheckEnvelope(root, Spec());
        EXPECT_EQ(r.fileVersion, v);
    }
}

TEST(AssetEnvelopeEdgeWrite, EmptyFormatStringIsWrittenAndRejectedByCheck)
{
    Json::Value root;
    WriteEnvelope(root, "", 2);
    EXPECT_EQ(CheckEnvelope(root, Spec()).status, EnvelopeStatus::WrongFormat);
}

TEST(AssetEnvelopeEdgeStable, EmptyObjectRootAfterWriteEnvelope)
{
    Json::Value root;
    WriteEnvelope(root, "f", 1);
    EXPECT_EQ(SerialiseStable(root), "{\n  \"format\": \"f\",\n  \"version\": 1\n}\n");
}

TEST(AssetEnvelopeEdgeStable, NonObjectRoots)
{
    EXPECT_EQ(SerialiseStable(Json::Value()), "null\n");
    EXPECT_EQ(SerialiseStable(ParseJsonLiteral("[1,[2]]")), "[\n  1,\n  [\n    2\n  ]\n]\n");
    EXPECT_EQ(SerialiseStable(Json::Value("a")), "\"a\"\n");
}

TEST(AssetEnvelopeEdgeStable, VersionWithoutFormatStillLeads)
{
    const Json::Value root = ParseJsonLiteral(R"({"b":1,"version":3,"a":2})");
    EXPECT_EQ(SerialiseStable(root), "{\n  \"version\": 3,\n  \"a\": 2,\n  \"b\": 1\n}\n");
}

TEST(AssetEnvelopeEdgeStable, NestedFormatAndVersionKeysAreJustSorted)
{
    const Json::Value root = ParseJsonLiteral(R"({"inner":{"z":1,"version":2,"format":"n"}})");
    EXPECT_EQ(SerialiseStable(root),
        "{\n  \"inner\": {\n    \"format\": \"n\",\n    \"version\": 2,\n    \"z\": 1\n  }\n}\n");
    // Sorted order puts "z" after both, so also check a key that sorts before them.
    const Json::Value root2 = ParseJsonLiteral(R"({"inner":{"a":1,"version":2,"format":"n"}})");
    EXPECT_EQ(SerialiseStable(root2),
        "{\n  \"inner\": {\n    \"a\": 1,\n    \"format\": \"n\",\n    \"version\": 2\n  }\n}\n");
}

TEST(AssetEnvelopeEdgeStable, DeeplyNestedObjects)
{
    const int depth = 200;
    Json::Value root = Json::Value(Json::objectValue);
    Json::Value* cur = &root;
    for (int i = 0; i < depth; ++i)
    {
        (*cur)["k"] = Json::Value(Json::objectValue);
        cur = &(*cur)["k"];
    }
    (*cur)["leaf"] = 1;
    const std::string text = SerialiseStable(root);
    // The deepest key sits at indent 2 * (depth + 1) spaces.
    EXPECT_NE(text.find("\n" + std::string(static_cast<size_t>(depth + 1) * 2, ' ') + "\"leaf\": 1\n"), std::string::npos);
    EXPECT_EQ(std::count(text.begin(), text.end(), '{'), depth + 1);
    EXPECT_EQ(std::count(text.begin(), text.end(), '}'), depth + 1);
    EXPECT_EQ(ParseJsonLiteral(text), root);
}

TEST(AssetEnvelopeEdgeStable, DeeplyNestedArrays)
{
    Json::Value root = Json::Value(Json::arrayValue);
    Json::Value* cur = &root;
    for (int i = 0; i < 100; ++i)
    {
        cur->append(Json::Value(Json::arrayValue));
        cur = &(*cur)[0];
    }
    cur->append(7);
    EXPECT_EQ(ParseJsonLiteral(SerialiseStable(root)), root);
}

TEST(AssetEnvelopeEdgeStable, UnicodeKeysSortByUtf8Bytes)
{
    // "z" (0x7a) < "é" (C3 A9) < "日" (E6 97 A5); uppercase sorts before lowercase.
    Json::Value root = Json::Value(Json::objectValue);
    root["\xE6\x97\xA5"] = 3;
    root["\xC3\xA9"] = 2;
    root["z"] = 1;
    root["Z"] = 0;
    const std::string text = SerialiseStable(root);
    const size_t pZ = text.find("\"Z\"");
    const size_t pz = text.find("\"z\"");
    const size_t pe = text.find("\"\xC3\xA9\"");
    const size_t pj = text.find("\"\xE6\x97\xA5\"");
    ASSERT_NE(pZ, std::string::npos);
    ASSERT_NE(pz, std::string::npos);
    ASSERT_NE(pe, std::string::npos);
    ASSERT_NE(pj, std::string::npos);
    EXPECT_LT(pZ, pz);
    EXPECT_LT(pz, pe);
    EXPECT_LT(pe, pj);
}

TEST(AssetEnvelopeEdgeStable, UnicodeStringsPassThroughAsUtf8AndRoundTrip)
{
    Json::Value root = Json::Value(Json::objectValue);
    root["name"] = "caf\xC3\xA9 \xE6\x97\xA5\xE6\x9C\xAC \xF0\x9F\x90\x89";
    WriteEnvelope(root, "f", 1);
    const std::string text = SerialiseStable(root);
    EXPECT_NE(text.find("caf\xC3\xA9 \xE6\x97\xA5\xE6\x9C\xAC \xF0\x9F\x90\x89"), std::string::npos);
    EXPECT_EQ(ParseJsonLiteral(text), root);
}

TEST(AssetEnvelopeEdgeStable, ControlCharactersAreEscapedAndNoRawCarriageReturn)
{
    Json::Value root = Json::Value(Json::objectValue);
    root["s"] = std::string("a\r\nb\tc\b\f\x01\x1f\\/", 12);
    WriteEnvelope(root, "f", 1);
    const std::string text = SerialiseStable(root);
    EXPECT_NE(text.find("\"a\\r\\nb\\tc\\b\\f\\u0001\\u001f\\\\/\""), std::string::npos) << text;
    EXPECT_EQ(text.find('\r'), std::string::npos);
    EXPECT_EQ(ParseJsonLiteral(text), root);
}

TEST(AssetEnvelopeEdgeStable, EmbeddedNulInStringAndKeyIsEscaped)
{
    Json::Value root = Json::Value(Json::objectValue);
    root[std::string("k\0y", 3)] = std::string("v\0w", 3);
    const std::string text = SerialiseStable(root);
    EXPECT_NE(text.find("\"k\\u0000y\": \"v\\u0000w\""), std::string::npos) << text;
    EXPECT_EQ(text.find('\0'), std::string::npos);
}

TEST(AssetEnvelopeEdgeStable, LineEndingsAreLfOnly)
{
    Json::Value root = ParseJsonLiteral(R"({"a":[1,2],"b":{"c":1}})");
    WriteEnvelope(root, "f", 1);
    const std::string text = SerialiseStable(root);
    EXPECT_EQ(text.find('\r'), std::string::npos);
    EXPECT_EQ(text.back(), '\n');
    EXPECT_NE(text[text.size() - 2], '\n');   // exactly one trailing newline
}

TEST(AssetEnvelopeEdgeStable, NumberFormatsSmallAndLarge)
{
    Json::Value root = Json::Value(Json::objectValue);
    root["a_small"] = 1e-12;
    root["b_big"] = 1e20;
    root["c_negzero"] = -0.0;
    root["d_pizero"] = 0.0;
    root["e_half"] = 0.5;
    root["f_neg"] = -2.5e-7;
    const std::string text = SerialiseStable(root);
    EXPECT_NE(text.find("\"a_small\": 1e-12,"), std::string::npos) << text;
    EXPECT_NE(text.find("\"b_big\": 1e+20,"), std::string::npos) << text;
    EXPECT_NE(text.find("\"c_negzero\": -0,"), std::string::npos) << text;
    EXPECT_NE(text.find("\"d_pizero\": 0,"), std::string::npos) << text;
    EXPECT_NE(text.find("\"f_neg\": -2.5e-07"), std::string::npos) << text;
    // Every emitted number must reparse as valid JSON.
    const Json::Value back = ParseJsonLiteral(text);
    ASSERT_TRUE(back.isObject()) << text;
    EXPECT_DOUBLE_EQ(back["a_small"].asDouble(), 1e-12);
    EXPECT_DOUBLE_EQ(back["b_big"].asDouble(), 1e20);
}

TEST(AssetEnvelopeEdgeStable, IntegerExtremesKeepFullPrecision)
{
    Json::Value root = Json::Value(Json::objectValue);
    root["max_u64"] = Json::Value(static_cast<Json::UInt64>(18446744073709551615ULL));
    root["min_i64"] = Json::Value(static_cast<Json::Int64>(INT64_MIN));
    root["max_i64"] = Json::Value(static_cast<Json::Int64>(INT64_MAX));
    const std::string text = SerialiseStable(root);
    EXPECT_NE(text.find("\"max_u64\": 18446744073709551615"), std::string::npos) << text;
    EXPECT_NE(text.find("\"min_i64\": -9223372036854775808"), std::string::npos) << text;
    EXPECT_NE(text.find("\"max_i64\": 9223372036854775807"), std::string::npos) << text;
    const Json::Value back = ParseJsonLiteral(text);
    EXPECT_EQ(back["max_u64"].asUInt64(), 18446744073709551615ULL);
    EXPECT_EQ(back["min_i64"].asInt64(), INT64_MIN);
}

TEST(AssetEnvelopeEdgeStable, NonFiniteRealsBecomeNull)
{
    Json::Value root = Json::Value(Json::objectValue);
    root["nan"] = std::numeric_limits<double>::quiet_NaN();
    root["inf"] = std::numeric_limits<double>::infinity();
    root["ninf"] = -std::numeric_limits<double>::infinity();
    const std::string text = SerialiseStable(root);
    EXPECT_NE(text.find("\"inf\": null"), std::string::npos) << text;
    EXPECT_NE(text.find("\"nan\": null"), std::string::npos) << text;
    EXPECT_NE(text.find("\"ninf\": null"), std::string::npos) << text;
    EXPECT_TRUE(ParseJsonLiteral(text).isObject());
}

TEST(AssetEnvelopeEdgeStable, SerialiseIsIdempotentThroughParse)
{
    Json::Value root = ParseJsonLiteral(R"({"x":[0.8000000119,1e-12,3],"y":{"b":1,"a":"é"}})");
    WriteEnvelope(root, "f", 1);
    const std::string once = SerialiseStable(root);
    const std::string twice = SerialiseStable(ParseJsonLiteral(once));
    EXPECT_EQ(once, twice);
}

TEST(AssetEnvelopeEdgeStable, DoesNotMutateInput)
{
    Json::Value root = ParseJsonLiteral(R"({"b":1,"a":2})");
    const Json::Value copy = root;
    SerialiseStable(root);
    EXPECT_EQ(root, copy);
    EXPECT_FALSE(root.isMember("format"));
}

TEST(AssetEnvelopeEdgeStable, FormatOfNonStringTypeStillLeads)
{
    // The serialiser orders keys only; it does not validate the envelope.
    const Json::Value root = ParseJsonLiteral(R"({"a":1,"format":5})");
    EXPECT_EQ(SerialiseStable(root), "{\n  \"format\": 5,\n  \"a\": 1\n}\n");
}
