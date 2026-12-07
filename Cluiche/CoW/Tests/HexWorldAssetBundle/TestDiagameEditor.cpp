#include "pch.h"
#include <gtest/gtest.h>
#include <Modules/HexWorldAssetBundle/Pure/DiagameEditor.h>
#include <DiaCore/Json/external/json/json.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

using namespace CoW;

namespace {
    std::string ReadRealDiagame()
    {
        std::error_code ec;
        std::filesystem::path dir = std::filesystem::current_path(ec);
        while (!dir.empty())
        {
            const std::filesystem::path c = dir / "Cluiche/Assets/CoW/cow.diagame";
            if (std::filesystem::exists(c, ec))
            {
                std::ifstream in(c, std::ios::binary);
                std::stringstream ss;
                ss << in.rdbuf();
                return ss.str();
            }
            if (dir.parent_path() == dir) break;
            dir = dir.parent_path();
        }
        return std::string();
    }

    std::string ToEol(const std::string& s, bool crlf)
    {
        std::string out;
        for (size_t i = 0; i < s.size(); ++i)
        {
            if (s[i] == '\r') continue;
            if (s[i] == '\n' && crlf) out += '\r';
            out += s[i];
        }
        return out;
    }

    Json::Value Parse(const std::string& s)
    {
        Json::Value v;
        Json::Reader r;
        EXPECT_TRUE(r.parse(s, v));
        return v;
    }

    size_t CommonPrefix(const std::string& a, const std::string& b)
    {
        size_t i = 0;
        while (i < a.size() && i < b.size() && a[i] == b[i]) ++i;
        return i;
    }
    size_t CommonSuffix(const std::string& a, const std::string& b, size_t prefix)
    {
        size_t i = 0;
        while (i + prefix < a.size() && i + prefix < b.size() && a[a.size() - 1 - i] == b[b.size() - 1 - i]) ++i;
        return i;
    }

    // Original with "default_world" present, in the same layout as a hand-edited file.
    std::string WithKey(const std::string& base, bool crlf)
    {
        const std::string eol = crlf ? "\r\n" : "\n";
        std::string s = base;
        const std::string anchor = "\"asset_catalogue\": \"assets.catalogue.json\",";
        const size_t at = s.find(anchor);
        EXPECT_NE(at, std::string::npos);
        s.insert(at, "\"default_world\": \"old_world\"," + eol + "        ");
        return s;
    }

}

static void Body_KeyAbsent_InsertsAfterLastConfigMember(bool crlf);
TEST(TestDiagameEditor, KeyAbsent_InsertsAfterLastConfigMember)
{
    for (bool crlf : { false, true }) { SCOPED_TRACE(crlf ? "CRLF" : "LF"); Body_KeyAbsent_InsertsAfterLastConfigMember(crlf); }
}
static void Body_KeyAbsent_InsertsAfterLastConfigMember(bool crlf)
{
    const std::string src = ToEol(ReadRealDiagame(), crlf);
    ASSERT_FALSE(src.empty());
    ASSERT_EQ(src.find("default_world"), std::string::npos);

    std::string out, err;
    ASSERT_TRUE(DiagameEditor::SetDefaultWorld(src, "coast_range", out, err)) << err;

    Json::Value expected = Parse(src);
    expected["config"]["default_world"] = "coast_range";
    EXPECT_EQ(Parse(out), expected);
    EXPECT_NE(out.find("\"default_world\": \"coast_range\""), std::string::npos);

    // Byte diff is limited to the inserted member (pure insertion).
    const size_t pre = CommonPrefix(src, out);
    const size_t suf = CommonSuffix(src, out, pre);
    EXPECT_EQ(pre + suf, src.size());
    const std::string inserted = out.substr(pre, out.size() - pre - suf);
    EXPECT_NE(inserted.find("default_world"), std::string::npos);
    EXPECT_EQ(std::count(inserted.begin(), inserted.end(), '\n'), 1);

    // Same line ending throughout: no stray lone LF in CRLF text, no CR in LF text.
    if (crlf)
    {
        for (size_t i = 0; i < out.size(); ++i)
            if (out[i] == '\n') ASSERT_TRUE(i > 0 && out[i - 1] == '\r');
    }
    else
    {
        EXPECT_EQ(out.find('\r'), std::string::npos);
    }

    // config keys are not re-sorted: path_aliases still follows observation.
    EXPECT_LT(out.find("\"observation\""), out.find("\"path_aliases\""));
    // New member shares the indentation of the previous last member (path_aliases at 8 spaces).
    EXPECT_NE(out.find("}," + std::string(crlf ? "\r\n" : "\n") + "        \"default_world\""), std::string::npos);
}

static void Body_KeyPresent_ReplacesOnlyTheValue(bool crlf);
TEST(TestDiagameEditor, KeyPresent_ReplacesOnlyTheValue)
{
    for (bool crlf : { false, true }) { SCOPED_TRACE(crlf ? "CRLF" : "LF"); Body_KeyPresent_ReplacesOnlyTheValue(crlf); }
}
static void Body_KeyPresent_ReplacesOnlyTheValue(bool crlf)
{
    const std::string src = WithKey(ToEol(ReadRealDiagame(), crlf), crlf);

    std::string out, err;
    ASSERT_TRUE(DiagameEditor::SetDefaultWorld(src, "dry_interior", out, err)) << err;

    Json::Value expected = Parse(src);
    expected["config"]["default_world"] = "dry_interior";
    EXPECT_EQ(Parse(out), expected);

    const size_t pre = CommonPrefix(src, out);
    const size_t suf = CommonSuffix(src, out, pre);
    EXPECT_EQ(src.substr(0, pre) + src.substr(src.size() - suf), out.substr(0, pre) + out.substr(out.size() - suf));
    // The differing region is inside the old value only.
    EXPECT_LE(src.size() - pre - suf, std::string("old_world").size());
    EXPECT_NE(out.find("\"default_world\": \"dry_interior\""), std::string::npos);
    EXPECT_EQ(out.size() - src.size(), std::string("dry_interior").size() - std::string("old_world").size());
}

static void Body_ResettingSameId_IsIdempotent(bool crlf);
TEST(TestDiagameEditor, ResettingSameId_IsIdempotent)
{
    for (bool crlf : { false, true }) { SCOPED_TRACE(crlf ? "CRLF" : "LF"); Body_ResettingSameId_IsIdempotent(crlf); }
}
static void Body_ResettingSameId_IsIdempotent(bool crlf)
{
    const std::string src = ToEol(ReadRealDiagame(), crlf);
    std::string once, twice, err;
    ASSERT_TRUE(DiagameEditor::SetDefaultWorld(src, "coast_range", once, err)) << err;
    ASSERT_TRUE(DiagameEditor::SetDefaultWorld(once, "coast_range", twice, err)) << err;
    EXPECT_EQ(once, twice);
}

static void Body_OnlyDefaultWorldDiffersAfterParse(bool crlf);
TEST(TestDiagameEditor, OnlyDefaultWorldDiffersAfterParse)
{
    for (bool crlf : { false, true }) { SCOPED_TRACE(crlf ? "CRLF" : "LF"); Body_OnlyDefaultWorldDiffersAfterParse(crlf); }
}
static void Body_OnlyDefaultWorldDiffersAfterParse(bool crlf)
{
    const std::string src = ToEol(ReadRealDiagame(), crlf);
    std::string out, err;
    ASSERT_TRUE(DiagameEditor::SetDefaultWorld(src, "w1", out, err)) << err;
    Json::Value a = Parse(src), b = Parse(out);
    EXPECT_TRUE(b["config"].removeMember("default_world").isString());
    EXPECT_EQ(a, b);
}

static void Body_IdIsEscapedAsJsonString(bool crlf);
TEST(TestDiagameEditor, IdIsEscapedAsJsonString)
{
    for (bool crlf : { false, true }) { SCOPED_TRACE(crlf ? "CRLF" : "LF"); Body_IdIsEscapedAsJsonString(crlf); }
}
static void Body_IdIsEscapedAsJsonString(bool crlf)
{
    const std::string src = ToEol(ReadRealDiagame(), crlf);
    std::string out, err;
    ASSERT_TRUE(DiagameEditor::SetDefaultWorld(src, "a\"b\\c", out, err)) << err;
    EXPECT_EQ(Parse(out)["config"]["default_world"].asString(), "a\"b\\c");
}


TEST(TestDiagameEditorRefusals, MalformedInputs_RefusedAndOutUntouched)
{
    struct Case { const char* name; std::string text; };
    const Case cases[] = {
        { "empty", "" },
        { "notJson", "hello" },
        { "noConfig", "{\n    \"name\": \"CoW\"\n}\n" },
        { "configNotObject", "{\n    \"config\": [1, 2]\n}\n" },
        { "configString", "{\n    \"config\": \"x\"\n}\n" },
        { "configEmptyObject", "{\n    \"config\": {}\n}\n" },
        { "configSingleLine", "{\n    \"config\": { \"a\": 1 }\n}\n" },
        { "trailingCommaConfig", "{\n    \"config\": {\n        \"a\": 1,\n    }\n}\n" },
        { "trailingCommaRoot", "{\n    \"config\": {\n        \"a\": 1\n    },\n}\n" },
        { "unterminated", "{\n    \"config\": {\n        \"a\": 1\n    }\n" },
        { "garbageAfter", "{\n    \"config\": {\n        \"a\": 1\n    }\n} x" },
        { "defaultWorldNumber", "{\n    \"config\": {\n        \"default_world\": 5\n    }\n}\n" },
        { "defaultWorldNull", "{\n    \"config\": {\n        \"default_world\": null\n    }\n}\n" },
        { "defaultWorldObject", "{\n    \"config\": {\n        \"default_world\": {}\n    }\n}\n" },
    };
    for (const Case& c : cases)
    {
        std::string out = "UNTOUCHED", err;
        EXPECT_FALSE(DiagameEditor::SetDefaultWorld(c.text, "w", out, err)) << c.name;
        EXPECT_EQ(out, "UNTOUCHED") << c.name;
        EXPECT_FALSE(err.empty()) << c.name;
    }
}

TEST(TestDiagameEditorRefusals, MinimalValidFile_Inserts)
{
    std::string out, err;
    ASSERT_TRUE(DiagameEditor::SetDefaultWorld("{\n  \"config\": {\n    \"a\": 1\n  }\n}\n", "w", out, err)) << err;
    EXPECT_EQ(out, "{\n  \"config\": {\n    \"a\": 1,\n    \"default_world\": \"w\"\n  }\n}\n");
}
