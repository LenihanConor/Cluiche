#include "pch.h"
#include <gtest/gtest.h>

#include <Modules/HexWorldAssetBundle/SourceWriter.h>
#include <Modules/HexWorldAssetBundle/WorldAssetKinds.h>

#include <filesystem>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace CoW;
namespace Kinds = CoW::HexWorldAssetBundle;

TEST(TestSaveAsIds, AcceptsValidIds)
{
    const std::vector<std::string> ok = { "a", "0", "_", "coast_range", "dry_interior2", "a_b_c_9", std::string(48, 'a'), std::string(48, '_') };
    for (const auto& id : ok) EXPECT_TRUE(IsValidSaveId(id)) << id;
}

TEST(TestSaveAsIds, RejectsInvalidIds)
{
    const std::vector<std::string> bad = {
        "", "A", "Coast", "aB", "..", "a..b", ".", "a.b", "a/b", "a\\b", "\\a", "/a", "a/", "../x", "a b", " ", "a-b",
        "a:b", "a\tb", std::string("a\0b", 3), "\xC3\xA9", "caf\xC3\xA9", "\xE2\x82\xAC", "\xFF", "a*", "a?" };
    for (const auto& id : bad) EXPECT_FALSE(IsValidSaveId(id)) << "[" << id << "]";
}

TEST(TestSaveAsIds, LengthBoundary48Vs49)
{
    EXPECT_TRUE(IsValidSaveId(std::string(48, 'x')));
    EXPECT_FALSE(IsValidSaveId(std::string(49, 'x')));
    EXPECT_FALSE(IsValidSaveId(std::string(200, 'x')));
}

namespace
{
std::string Target(const char* kind, const std::string& id, const std::string& root = "C:/src")
{
    std::string out;
    EXPECT_TRUE(BuildSaveTargetPath(root, kind, id, out)) << kind;
    return out;
}
}

TEST(TestSaveAsIds, SixPathKinds)
{
    EXPECT_EQ(Target("weather", "w1"),    "C:/src/Global/Weather/Packs/w1.weather.json");
    EXPECT_EQ(Target("ecology", "e1"),    "C:/src/Global/Ecology/Packs/e1.ecology.json");
    EXPECT_EQ(Target("hydro", "h1"),      "C:/src/Global/Hydrology/Packs/h1.hydro.json");
    EXPECT_EQ(Target("bake", "coast_range"), "C:/src/Global/WorldGen/Baked/coast_range.wld.json");
    EXPECT_EQ(Target("startstate", "s1"), "C:/src/Global/Ecology/StartStates/s1.ecostate.json");
    EXPECT_EQ(Target("bundle", "b1"),     "C:/src/Global/Worlds/b1.cowworld");
}

TEST(TestSaveAsIds, PathsMatchKindTable)
{
    const Kinds::AssetKind* k = Kinds::FindKindByName("world bundle");
    ASSERT_NE(k, nullptr);
    EXPECT_EQ(Target("bundle", "x"), std::string("C:/src/Global/") + k->folder + "x" + k->match);
}

TEST(TestSaveAsIds, InvalidIdOrKindFails)
{
    std::string out = "untouched";
    EXPECT_FALSE(BuildSaveTargetPath("C:/src", "weather", "../evil", out));
    EXPECT_FALSE(BuildSaveTargetPath("C:/src", "weather", "", out));
    EXPECT_FALSE(BuildSaveTargetPath("C:/src", "weather", std::string(49, 'a'), out));
    EXPECT_FALSE(BuildSaveTargetPath("C:/src", "nonsense", "ok", out));
    EXPECT_FALSE(BuildSaveTargetPath("", "weather", "ok", out));
    EXPECT_TRUE(out.empty() || out == "untouched");
}

TEST(TestSaveAsIds, NeverEscapesGlobal)
{
    const fs::path root = fs::path("C:/src");
    const std::string prefix = (root / "Global").lexically_normal().generic_string() + "/";
    const char* kinds[] = { "weather", "ecology", "hydro", "bake", "startstate", "bundle" };
    const std::vector<std::string> ids = { "a", "coast_range", std::string(48, 'z'), "_", "0" };
    for (const char* kind : kinds)
        for (const auto& id : ids)
        {
            std::string out;
            ASSERT_TRUE(BuildSaveTargetPath("C:/src", kind, id, out));
            const std::string norm = fs::path(out).lexically_normal().generic_string();
            EXPECT_EQ(norm.rfind(prefix, 0), 0u) << norm;
        }
}
