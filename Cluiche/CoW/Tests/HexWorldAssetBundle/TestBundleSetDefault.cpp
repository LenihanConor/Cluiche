#include "pch.h"
#include <gtest/gtest.h>

#include <DiaAttribute/AssetEnvelope.h>
#include <DraoiHexWorldAssetBundle/BundleResolver.h>
#include <Modules/HexWorldAssetBundle/BakedWorlds.h>
#include <Modules/HexWorldAssetBundle/DefaultWorldSetter.h>
#include <Modules/HexWorldAssetBundle/Pure/CatalogueFile.h>
#include <Modules/HexWorldAssetBundle/WorldBundleCommands.h>
#include <TestPaths.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace CoW;
using namespace Draoi::HexWorld::AssetBundle;

namespace
{
std::string ReadAll(const std::string& p)
{
    std::ifstream f(p, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

void WriteAll(const std::string& p, const std::string& text)
{
    fs::create_directories(fs::path(p).parent_path());
    std::ofstream f(p, std::ios::binary);
    f << text;
}

// Bundle file source over a plain directory tree (root-relative paths).
class DiskSource : public IBundleFileSource
{
public:
    explicit DiskSource(std::string root) : mRoot(std::move(root)) {}
    bool Read(const std::string& path, std::string& text) override
    {
        const fs::path p = fs::path(mRoot) / path;
        if (!fs::is_regular_file(p)) return false;
        text = ReadAll(p.generic_string());
        return true;
    }
    std::vector<std::string> List(const std::string& folder) override
    {
        std::vector<std::string> out;
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(fs::path(mRoot) / folder, ec))
            if (e.is_regular_file()) out.push_back(folder + "/" + e.path().filename().string());
        std::sort(out.begin(), out.end());
        return out;
    }

private:
    std::string mRoot;
};

std::string Lines(const std::string& s, std::vector<std::string>& out)
{
    std::stringstream ss(s);
    std::string l;
    while (std::getline(ss, l, '\n')) out.push_back(l);
    return s;
}

struct Tree
{
    fs::path root;
    std::string diagamePath;
    std::string originalDiagame;

    Tree(const char* name)
    {
        root = Dia::Testing::TempDir() / (std::string("CoWSetDefault_") + name);
        std::error_code ec;
        fs::remove_all(root, ec);
        fs::create_directories(root);
        originalDiagame = ReadAll(Dia::Testing::RepoPath("Cluiche/Assets/CoW/cow.diagame").generic_string());
        diagamePath = (root / "cow.diagame").generic_string();
        WriteAll(diagamePath, originalDiagame);
    }
    ~Tree()
    {
        std::error_code ec;
        fs::remove_all(root, ec);
    }

    std::string Root() const { return root.generic_string(); }

    void AddBundle(const std::string& id, const WorldBundleSpec& spec)
    {
        const std::string text = Dia::Attribute::SerialiseStable(ToJson(spec));
        WriteAll((root / (BundleFolder() + "/" + id + BundleKind().match)).generic_string(), text);
    }

    static WorldBundleSpec BakedSpec(const std::string& worldId)
    {
        WorldBundleSpec spec;
        spec.displayName = "x";
        spec.terrain.isPreset = false;
        spec.terrain.baked = HexWorldAssetBundle::FolderNoSlash(BakedWorldKind()) + "/" + worldId + BakedWorldKind().match;
        return spec;
    }

    static WorldBundleSpec PresetSpec()
    {
        WorldBundleSpec spec;
        spec.displayName = "p";
        spec.terrain.isPreset = true;
        spec.terrain.preset = "plains";
        spec.terrain.seed = 7;
        spec.terrain.size = WorldSize::Small;
        return spec;
    }

    // enum: 0 = no record, 1 = record with no flag, 2 = validated true, 3 = validated false
    void AddBakedRecord(const std::string& worldId, int mode)
    {
        CatalogueFile cat;
        if (mode > 0)
        {
            CatalogueRecordSpec r;
            r.id = MakeRecordId(BakedWorldKind().formatId, worldId);
            r.type = BakedWorldKind().formatId;
            r.sourcePath = HexWorldAssetBundle::RootRelativeFolder(BakedWorldKind()) + "/" + worldId + BakedWorldKind().match;
            r.hasValidated = mode >= 2;
            r.validated = mode == 2;
            EXPECT_TRUE(cat.Upsert(r));
        }
        WriteAll((root / "assets.catalogue.json").generic_string(), cat.Write());
    }
};

Json::Value Parse(const std::string& s)
{
    Json::Value v;
    Json::Reader r;
    EXPECT_TRUE(r.parse(s, v));
    return v;
}
} // namespace

TEST(TestBundleSetDefault, UnknownBundleIsRefused)
{
    Tree t("Unknown");
    t.AddBakedRecord("w1", 0);
    t.AddBundle("other", Tree::PresetSpec());
    DiskSource files(t.Root());
    DefaultWorldSetter setter(files, t.Root());
    const SetDefaultResult r = setter.SetDefault("nope");
    EXPECT_FALSE(r.ok);
    EXPECT_NE(r.error.find("nope"), std::string::npos);
    EXPECT_EQ(ReadAll(t.diagamePath), t.originalDiagame);
}

TEST(TestBundleSetDefault, NoSourceAliasRefusesWithTheSharedMessage)
{
    Tree t("NoSource");
    t.AddBundle("b", Tree::PresetSpec());
    DiskSource files(t.Root());
    DefaultWorldSetter setter(files, std::string());
    const SetDefaultResult r = setter.SetDefault("b");
    EXPECT_FALSE(r.ok);
    EXPECT_EQ(r.error, std::string(kMissingSourceMessage));
    EXPECT_EQ(ReadAll(t.diagamePath), t.originalDiagame);
}

TEST(TestBundleSetDefault, UnvalidatedBakedWorldIsRefusedNamingTheWorld)
{
    Tree t("Unvalidated");
    t.AddBakedRecord("w1", 3);
    t.AddBundle("b", Tree::BakedSpec("w1"));
    DiskSource files(t.Root());
    DefaultWorldSetter setter(files, t.Root());
    const SetDefaultResult r = setter.SetDefault("b");
    EXPECT_FALSE(r.ok);
    EXPECT_NE(r.error.find("w1"), std::string::npos);
    EXPECT_NE(r.error.find("run `cow.worldgen.validate`"), std::string::npos);
    EXPECT_EQ(ReadAll(t.diagamePath), t.originalDiagame);
}

TEST(TestBundleSetDefault, ValidatedBakedWorldIsSet)
{
    Tree t("Validated");
    t.AddBakedRecord("w1", 2);
    t.AddBundle("b", Tree::BakedSpec("w1"));
    DiskSource files(t.Root());
    DefaultWorldSetter setter(files, t.Root());
    const SetDefaultResult r = setter.SetDefault("b");
    ASSERT_TRUE(r.ok) << r.error;
    EXPECT_EQ(Parse(ReadAll(t.diagamePath))["config"]["default_world"].asString(), "b");
}

TEST(TestBundleSetDefault, RecordWithoutTheFlagCountsAsValidated)
{
    Tree t("NoFlag");
    t.AddBakedRecord("w1", 1);
    t.AddBundle("b", Tree::BakedSpec("w1"));
    DiskSource files(t.Root());
    DefaultWorldSetter setter(files, t.Root());
    const SetDefaultResult r = setter.SetDefault("b");
    ASSERT_TRUE(r.ok) << r.error;
    EXPECT_EQ(Parse(ReadAll(t.diagamePath))["config"]["default_world"].asString(), "b");
}

TEST(TestBundleSetDefault, PresetTerrainBundleIsAllowedWithoutARecord)
{
    Tree t("Preset");
    t.AddBakedRecord("unused", 0);
    t.AddBundle("p", Tree::PresetSpec());
    DiskSource files(t.Root());
    DefaultWorldSetter setter(files, t.Root());
    const SetDefaultResult r = setter.SetDefault("p");
    ASSERT_TRUE(r.ok) << r.error;
    EXPECT_EQ(Parse(ReadAll(t.diagamePath))["config"]["default_world"].asString(), "p");
}

TEST(TestBundleSetDefault, BakedWorldWithNoCatalogueRecordIsAllowed)
{
    Tree t("NoRecord");
    t.AddBakedRecord("other", 0);
    t.AddBundle("b", Tree::BakedSpec("w1"));
    DiskSource files(t.Root());
    DefaultWorldSetter setter(files, t.Root());
    EXPECT_TRUE(setter.SetDefault("b").ok);
}

TEST(TestBundleSetDefault, InsertChangesOnlyTheDefaultWorldMember)
{
    Tree t("Insert");
    t.AddBakedRecord("w1", 2);
    t.AddBundle("b", Tree::BakedSpec("w1"));
    DiskSource files(t.Root());
    DefaultWorldSetter setter(files, t.Root());
    ASSERT_TRUE(setter.SetDefault("b").ok);

    const std::string after = ReadAll(t.diagamePath);
    Json::Value before = Parse(t.originalDiagame);
    Json::Value now = Parse(after);
    EXPECT_EQ(now["config"]["default_world"].asString(), "b");
    now["config"].removeMember("default_world");
    EXPECT_EQ(before, now);
    // Everything after the new member is byte-identical to the input.
    const size_t cut = after.find("default_world");
    ASSERT_NE(cut, std::string::npos);
    const size_t eol = after.find('\n', cut);
    ASSERT_NE(eol, std::string::npos);
    EXPECT_NE(t.originalDiagame.find(after.substr(eol)), std::string::npos);
}

TEST(TestBundleSetDefault, ReplacingAnExistingValueChangesExactlyOneLine)
{
    Tree t("Replace");
    t.AddBakedRecord("w1", 2);
    t.AddBundle("b", Tree::BakedSpec("w1"));
    t.AddBundle("c", Tree::PresetSpec());
    DiskSource files(t.Root());
    DefaultWorldSetter setter(files, t.Root());
    ASSERT_TRUE(setter.SetDefault("b").ok);
    const std::string first = ReadAll(t.diagamePath);
    ASSERT_TRUE(setter.SetDefault("c").ok);
    const std::string second = ReadAll(t.diagamePath);

    std::vector<std::string> a, b;
    Lines(first, a);
    Lines(second, b);
    ASSERT_EQ(a.size(), b.size());
    int differing = 0;
    for (size_t i = 0; i < a.size(); ++i)
        if (a[i] != b[i]) ++differing;
    EXPECT_EQ(differing, 1);
    EXPECT_EQ(Parse(second)["config"]["default_world"].asString(), "c");
}
