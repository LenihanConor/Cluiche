#include "pch.h"
#include <gtest/gtest.h>

#include <DraoiHexWorldAssetBundle/WorldContentHash.h>
#include <Modules/HexWorldAssetBundle/BakedWorlds.h>
#include <Modules/HexWorldAssetBundle/Pure/CatalogueFile.h>
#include <Modules/HexWorldAssetBundle/WorldValidatedFlag.h>
#include <TestPaths.h>
#include <DiaCore/Json/external/json/json.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace fs = std::filesystem;
using namespace CoW;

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

const char* kWorldText = "{\"format\":\"cow.world\",\"version\":1,\"cells\":[1,2,3]}";

struct Tree
{
    fs::path root;
    std::string worldPath;
    std::string cataloguePath;

    explicit Tree(const char* name)
    {
        root = Dia::Testing::TempDir() / (std::string("CoWValidated_") + name);
        std::error_code ec;
        fs::remove_all(root, ec);
        fs::create_directories(root);
        worldPath = (root / "Global/WorldGen/Baked/isle.wld.json").generic_string();
        cataloguePath = (root / "assets.catalogue.json").generic_string();
        WriteAll(worldPath, kWorldText);
    }
    ~Tree()
    {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
    std::string Root() const { return root.generic_string(); }

    static std::string RecordId() { return MakeRecordId(BakedWorldKind().formatId, "isle"); }
    static std::string SourcePath() { return std::string("Global/WorldGen/Baked/isle") + BakedWorldKind().match; }

    // mode: 0 = game record, no flag; 1 = game record validated true; 2 = validated false
    void AddGameRecord(int mode)
    {
        CatalogueFile cat;
        LoadInto(cat);
        CatalogueRecordSpec r;
        r.id = RecordId();
        r.type = BakedWorldKind().formatId;
        r.sourcePath = SourcePath();
        r.hasValidated = mode >= 1;
        r.validated = mode == 1;
        EXPECT_TRUE(cat.Upsert(r));
        WriteAll(cataloguePath, cat.Write());
    }

    void AddHandAuthored()
    {
        CatalogueFile cat;
        LoadInto(cat);
        CatalogueValue rec = CatalogueValue::MakeObject();
        rec.members["id"] = CatalogueValue::MakeString(RecordId());
        rec.members["source_path"] = CatalogueValue::MakeString(SourcePath());
        rec.members["type"] = CatalogueValue::MakeString(BakedWorldKind().formatId);
        auto& assets = cat.Root().members["assets"];
        if (assets.kind != CatalogueValue::Kind::Array) assets = CatalogueValue::MakeArray();
        assets.items.push_back(rec);
        WriteAll(cataloguePath, cat.Write());
    }

    void LoadInto(CatalogueFile& cat)
    {
        if (fs::exists(cataloguePath)) EXPECT_TRUE(cat.Parse(ReadAll(cataloguePath)));
    }

    // Returns the validated member of the isle record: 0 absent, 1 true, 2 false.
    int Flag()
    {
        CatalogueFile cat;
        LoadInto(cat);
        for (const CatalogueValue& rec : cat.Root().members["assets"].items)
        {
            if (rec.members.at("id").text != RecordId()) continue;
            const auto it = rec.members.find("validated");
            if (it == rec.members.end()) return 0;
            return it->second.boolValue ? 1 : 2;
        }
        return -1;
    }
};
} // namespace

TEST(TestWorldValidatedFlag, FlipsBothWays)
{
    Tree t("flip");
    t.AddGameRecord(1);
    EXPECT_EQ(t.Flag(), 1);
    WorldValidatedResult r = SetWorldValidated(t.Root(), "WorldGen/Baked/isle.wld.json", false);
    EXPECT_TRUE(r.ok) << r.error;
    EXPECT_EQ(t.Flag(), 2);
    r = SetWorldValidated(t.Root(), "WorldGen/Baked/isle.wld.json", true);
    EXPECT_TRUE(r.ok) << r.error;
    EXPECT_EQ(t.Flag(), 1);
}

TEST(TestWorldValidatedFlag, AddsFieldWhenMissing)
{
    Tree t("missing");
    t.AddGameRecord(0);
    EXPECT_EQ(t.Flag(), 0);
    const WorldValidatedResult r = SetWorldValidated(t.Root(), "WorldGen/Baked/isle.wld.json", false);
    EXPECT_TRUE(r.ok) << r.error;
    EXPECT_EQ(t.Flag(), 2);
}

TEST(TestWorldValidatedFlag, NeverTouchesWorldFileOrHash)
{
    Tree t("hash");
    t.AddGameRecord(1);
    Json::Value before; Json::Reader rd; ASSERT_TRUE(rd.parse(ReadAll(t.worldPath), before));
    const std::string hashBefore = Draoi::HexWorld::AssetBundle::WorldContentHash(before);
    const std::string bytesBefore = ReadAll(t.worldPath);
    EXPECT_TRUE(SetWorldValidated(t.Root(), "WorldGen/Baked/isle.wld.json", false).ok);
    EXPECT_TRUE(SetWorldValidated(t.Root(), "WorldGen/Baked/isle.wld.json", true).ok);
    EXPECT_EQ(ReadAll(t.worldPath), bytesBefore);
    Json::Value after; ASSERT_TRUE(rd.parse(ReadAll(t.worldPath), after));
    EXPECT_EQ(Draoi::HexWorld::AssetBundle::WorldContentHash(after), hashBefore);
}

TEST(TestWorldValidatedFlag, HandAuthoredRefused)
{
    Tree t("hand");
    t.AddHandAuthored();
    const std::string before = ReadAll(t.cataloguePath);
    const WorldValidatedResult r = SetWorldValidated(t.Root(), "WorldGen/Baked/isle.wld.json", false);
    EXPECT_FALSE(r.ok);
    EXPECT_NE(r.error.find(Tree::RecordId()), std::string::npos) << r.error;
    EXPECT_EQ(ReadAll(t.cataloguePath), before);
}

TEST(TestWorldValidatedFlag, UnknownRecordRefused)
{
    Tree t("unknown");
    t.AddGameRecord(1);
    const std::string before = ReadAll(t.cataloguePath);
    const WorldValidatedResult r = SetWorldValidated(t.Root(), "WorldGen/Baked/other.wld.json", false);
    EXPECT_FALSE(r.ok);
    EXPECT_FALSE(r.error.empty());
    EXPECT_EQ(ReadAll(t.cataloguePath), before);
}

TEST(TestWorldValidatedFlag, MissingCatalogueAndEmptyRootRefused)
{
    Tree t("nocat");
    EXPECT_FALSE(SetWorldValidated(t.Root(), "WorldGen/Baked/isle.wld.json", true).ok);
    EXPECT_FALSE(fs::exists(t.cataloguePath));
    EXPECT_FALSE(SetWorldValidated("", "WorldGen/Baked/isle.wld.json", true).ok);
}

TEST(TestWorldValidatedFlag, BothPathSpellingsAccepted)
{
    Tree t("spell");
    t.AddGameRecord(1);
    EXPECT_TRUE(SetWorldValidated(t.Root(), "Global/WorldGen/Baked/isle.wld.json", false).ok);
    EXPECT_EQ(t.Flag(), 2);
    EXPECT_TRUE(SetWorldValidated(t.Root(), "WorldGen/Baked/isle.wld.json", true).ok);
    EXPECT_EQ(t.Flag(), 1);
}

TEST(TestWorldValidatedFlag, CatalogueOtherwiseByteIdentical)
{
    Tree t("bytes");
    t.AddGameRecord(1);
    const std::string original = ReadAll(t.cataloguePath);
    EXPECT_TRUE(SetWorldValidated(t.Root(), "WorldGen/Baked/isle.wld.json", false).ok);
    EXPECT_NE(ReadAll(t.cataloguePath), original);
    EXPECT_TRUE(SetWorldValidated(t.Root(), "WorldGen/Baked/isle.wld.json", true).ok);
    EXPECT_EQ(ReadAll(t.cataloguePath), original);
    // Setting the same value again is a no-op on the bytes.
    EXPECT_TRUE(SetWorldValidated(t.Root(), "WorldGen/Baked/isle.wld.json", true).ok);
    EXPECT_EQ(ReadAll(t.cataloguePath), original);
}
