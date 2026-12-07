#include "pch.h"
#include <gtest/gtest.h>
#include <Modules/HexWorldAssetBundle/Pure/CatalogueFile.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

using namespace CoW;

namespace {
    std::string RealCataloguePath()
    {
        std::error_code ec;
        std::filesystem::path dir = std::filesystem::current_path(ec);
        while (!dir.empty())
        {
            const std::filesystem::path c = dir / "Cluiche/Assets/CoW/assets.catalogue.json";
            if (std::filesystem::exists(c, ec)) return c.string();
            if (dir.parent_path() == dir) break;
            dir = dir.parent_path();
        }
        return std::string();
    }
    std::string ReadReal()
    {
        std::ifstream in(RealCataloguePath(), std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    std::string RoundTrip(const std::string& text)
    {
        CatalogueFile f;
        EXPECT_TRUE(f.Parse(text));
        return f.Write();
    }
    std::string ToLF(const std::string& s)
    {
        std::string o;
        for (char c : s) if (c != '\r') o += c;
        return o;
    }
    std::string ToCRLF(const std::string& lf)
    {
        std::string o;
        for (char c : lf) { if (c == '\n') o += '\r'; o += c; }
        return o;
    }
}

TEST(TestCatalogueFile, Golden_RealCatalogue_ByteIdentical)
{
    const std::string text = ReadReal();
    ASSERT_FALSE(text.empty());
    EXPECT_EQ(RoundTrip(text), text);
}

TEST(TestCatalogueFile, Golden_ForcedLfWithFinalNewline)
{
    const std::string t = ToLF(ReadReal()) + "\n";
    EXPECT_EQ(RoundTrip(t), t);
}

TEST(TestCatalogueFile, Golden_ForcedCrlf)
{
    const std::string t = ToCRLF(ToLF(ReadReal()) + "\n");
    EXPECT_EQ(RoundTrip(t), t);
    const std::string t2 = ToCRLF(ToLF(ReadReal()));
    EXPECT_EQ(RoundTrip(t2), t2);
}

TEST(TestCatalogueFile, Golden_ForcedNoFinalNewline)
{
    std::string t = ToLF(ReadReal());
    while (!t.empty() && t.back() == '\n') t.pop_back();
    EXPECT_EQ(RoundTrip(t), t);
}

TEST(TestCatalogueFile, NewDocument_DefaultsLfAndFinalNewline)
{
    CatalogueFile f;
    EXPECT_EQ(f.GetLineEnding(), CatalogueFile::LineEnding::LF);
    EXPECT_TRUE(f.HasFinalNewline());
    EXPECT_EQ(f.Write(), "{}\n");
}

TEST(TestCatalogueFile, ParseRemembersFormat)
{
    CatalogueFile f;
    ASSERT_TRUE(f.Parse("{\r\n    \"a\": 1\r\n}"));
    EXPECT_EQ(f.GetLineEnding(), CatalogueFile::LineEnding::CRLF);
    EXPECT_FALSE(f.HasFinalNewline());
}

TEST(TestCatalogueFile, EmptyContainers)
{
    const std::string t = "{\n    \"a\": [],\n    \"b\": {}\n}\n";
    EXPECT_EQ(RoundTrip(t), t);
}

TEST(TestCatalogueFile, NonAsciiEscapedLowercase)
{
    CatalogueFile f;
    ASSERT_TRUE(f.Parse("{\"n\": \"\xC3\xA9\"}"));
    EXPECT_EQ(f.Root().members.at("n").text, "\xC3\xA9");
    EXPECT_EQ(f.Write(), "{\n    \"n\": \"\\u00e9\"\n}");
}

TEST(TestCatalogueFile, NonBmpSurrogatePair)
{
    CatalogueFile f;
    ASSERT_TRUE(f.Parse("{\"n\": \"\xF0\x9F\x98\x80\"}")); // U+1F600 raw UTF-8
    EXPECT_EQ(f.Root().members.at("n").text, "\xF0\x9F\x98\x80");
    EXPECT_EQ(f.Write(), "{\n    \"n\": \"\\ud83d\\ude00\"\n}");
    CatalogueFile g;
    ASSERT_TRUE(g.Parse("{\"n\": \"\\ud83d\\ude00\"}"));
    EXPECT_EQ(g.Root().members.at("n").text, "\xF0\x9F\x98\x80");
}

TEST(TestCatalogueFile, EscapesMatchPython)
{
    const std::string t = "{\n    \"s\": \"q\\\" b\\\\ n\\n t\\t b\\b f\\f r\\r c\\u0001 / \x7f\"\n}\n";
    EXPECT_EQ(RoundTrip(t), t);
}

TEST(TestCatalogueFile, NestedAndKeySorting)
{
    CatalogueFile f;
    ASSERT_TRUE(f.Parse("{\"z\":[{\"b\":1,\"a\":[1,2]},[]],\"a\":{\"y\":true,\"x\":null}}"));
    EXPECT_EQ(f.Write(),
        "{\n"
        "    \"a\": {\n        \"x\": null,\n        \"y\": true\n    },\n"
        "    \"z\": [\n"
        "        {\n            \"a\": [\n                1,\n                2\n            ],\n            \"b\": 1\n        },\n"
        "        []\n"
        "    ]\n"
        "}");
}

TEST(TestCatalogueFile, IntegerStaysInteger)
{
    const std::string t = "{\n    \"content_hash\": 18446744073709551615,\n    \"neg\": -7,\n    \"zero\": 0\n}\n";
    EXPECT_EQ(RoundTrip(t), t);
}

TEST(TestCatalogueFile, MalformedReturnsFailure)
{
    const char* bad[] = { "", "{", "{\"a\":}", "{\"a\":1,}", "[1,2", "{\"a\" 1}", "{\"a\":\"x}", "{\"a\":1} extra",
                          "{\"a\":\"\\ud83d\"}", "{\"a\":\"\\q\"}", "{a:1}", "{\"a\":01x}" };
    for (const char* b : bad)
    {
        CatalogueFile f;
        std::string err;
        EXPECT_FALSE(f.Parse(b, &err)) << b;
        EXPECT_FALSE(err.empty()) << b;
    }
}
