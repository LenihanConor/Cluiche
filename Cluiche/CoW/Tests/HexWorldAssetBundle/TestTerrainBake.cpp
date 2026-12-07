#include "pch.h"
#include <gtest/gtest.h>

#include <DraoiHexWorldAssetBundle/WorldContentHash.h>
#include <Modules/HexWorldAssetBundle/Pure/CatalogueFile.h>
#include <Modules/HexWorldAssetBundle/TerrainSaver.h>
#include <Modules/HexWorldAssetBundle/Testing/ManagerFakes.h>
#include <Modules/HexWorldAssetBundle/Testing/TempSourceBuilder.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace fs = std::filesystem;
using namespace CoW;
using namespace CoW::Testing;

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

const char* kWorldText = "{\"format\":\"cow.world\",\"version\":1,\"size\":2,\"cells\":[1,2,3]}";

struct FakeTerrainBaker : ITerrainBaker
{
    bool accepted = true;
    bool fail = false;
    bool damageThenFail = false;
    int calls = 0;
    bool HasAcceptedWorld() const override { return accepted; }
    bool Bake(const std::string& path, std::string& error) override
    {
        ++calls;
        if (damageThenFail) { WriteAll(path, "HALF"); error = "bake failed midway"; return false; }
        if (fail) { error = "bake failed"; return false; }
        WriteAll(path, kWorldText);
        return true;
    }
};

// Real catalogue file system, but the catalogue replace fails.
struct FailingCatalogueFs : ICatalogueFileSystem
{
    ICatalogueFileSystem& real = RealCatalogueFileSystem();
    bool Read(const std::string& p, std::string& t, CatalogueStamp& s) override { return real.Read(p, t, s); }
    CatalogueStamp Stat(const std::string& p) override { return real.Stat(p); }
    bool Replace(const std::string&, const std::string&, std::string& e) override { e = "disk full"; return false; }
    bool Remove(const std::string& p) override { return real.Remove(p); }
};

struct Rig
{
    TempSourceBuilder tmp;
    FakeTerrainBaker baker;
    TerrainState terrain;
    explicit Rig(const char* name) : tmp(name) {}
    TerrainSaver Saver(ICatalogueFileSystem* f = nullptr, bool withSource = true)
    {
        return TerrainSaver(baker, terrain, withSource ? tmp.SourceRoot() : std::string(), f);
    }
    std::string World(const char* id) const { return tmp.Path((std::string("Global/WorldGen/Baked/") + id + ".wld.json").c_str()); }
    CatalogueFile Catalogue() const
    {
        CatalogueFile c;
        c.Parse(ReadAll(tmp.Path("assets.catalogue.json")));
        return c;
    }
};

const CatalogueValue* FindRecord(const CatalogueFile& c, const std::string& id)
{
    for (const CatalogueValue& r : c.Root().members.at("assets").items)
    {
        auto it = r.members.find("id");
        if (it != r.members.end() && it->second.text == id) return &r;
    }
    return nullptr;
}

std::string HashOfFile(const std::string& path)
{
    Json::Value v;
    Json::Reader r;
    r.parse(ReadAll(path), v);
    return Draoi::HexWorld::AssetBundle::WorldContentHash(v);
}
}

TEST(TestTerrainBake, RefusesWithNoAcceptedWorldAndWritesNothing)
{
    Rig r("tb_noworld");
    r.baker.accepted = false;
    TerrainSaver saver = r.Saver();
    const SafeSaveResult res = saver.Bake("isle", false);
    EXPECT_FALSE(res.ok);
    EXPECT_NE(res.error.find("no world to bake"), std::string::npos);
    EXPECT_EQ(r.baker.calls, 0);
    EXPECT_FALSE(fs::exists(r.World("isle")));
    EXPECT_FALSE(r.terrain.IsBaked());
}

TEST(TestTerrainBake, RecordCarriesValidatedTrueAndTerrainHash)
{
    Rig r("tb_record");
    TerrainSaver saver = r.Saver();
    const SafeSaveResult res = saver.Bake("isle", false);
    ASSERT_TRUE(res.ok) << res.error;
    ASSERT_TRUE(fs::exists(r.World("isle")));
    const CatalogueFile c = r.Catalogue();
    const CatalogueValue* rec = FindRecord(c, "cow.world_isle");
    ASSERT_NE(rec, nullptr);
    EXPECT_EQ(rec->members.at("validated").kind, CatalogueValue::Kind::Bool);
    EXPECT_TRUE(rec->members.at("validated").boolValue);
    EXPECT_EQ(rec->members.at("terrain_hash").text, HashOfFile(r.World("isle")));
    EXPECT_EQ(rec->members.at("source_path").text, "Global/WorldGen/Baked/isle.wld.json");
    EXPECT_EQ(rec->members.at("author").text, "game");
}

TEST(TestTerrainBake, TerrainBecomesBakedIdWithContentHash)
{
    Rig r("tb_state");
    EXPECT_FALSE(r.terrain.IsBaked());
    const uint32_t before = r.terrain.WorldRevision();
    TerrainSaver saver = r.Saver();
    ASSERT_TRUE(saver.Bake("isle", false).ok);
    EXPECT_TRUE(r.terrain.IsBaked());
    EXPECT_EQ(r.terrain.BakedId(), "isle");
    EXPECT_EQ(r.terrain.ContentHash(), HashOfFile(r.World("isle")));
    EXPECT_FALSE(r.terrain.ContentHash().empty());
    EXPECT_NE(r.terrain.WorldRevision(), before);
}

TEST(TestTerrainBake, CatalogueFailureRemovesNewFileAndLeavesTerrainUnbaked)
{
    Rig r("tb_rollback");
    FailingCatalogueFs failing;
    TerrainSaver saver = r.Saver(&failing);
    const SafeSaveResult res = saver.Bake("isle", false);
    EXPECT_FALSE(res.ok);
    EXPECT_NE(res.error.find("disk full"), std::string::npos);
    EXPECT_FALSE(fs::exists(r.World("isle")));
    EXPECT_FALSE(r.terrain.IsBaked());
}

TEST(TestTerrainBake, CatalogueFailureOnOverwriteRestoresOldFile)
{
    Rig r("tb_rollback_over");
    WriteAll(r.World("isle"), "OLD");
    FailingCatalogueFs failing;
    TerrainSaver saver = r.Saver(&failing);
    const SafeSaveResult res = saver.Bake("isle", true);
    EXPECT_FALSE(res.ok);
    EXPECT_NE(res.error.find("record was not updated"), std::string::npos) << res.error;
    EXPECT_EQ(ReadAll(r.World("isle")), "OLD");
    EXPECT_FALSE(r.terrain.IsBaked());
}

TEST(TestTerrainBake, BakerFailureMidwayOnOverwriteRestoresOldFile)
{
    Rig r("tb_bakerfail_over");
    WriteAll(r.World("isle"), "OLD");
    r.baker.damageThenFail = true;
    TerrainSaver saver = r.Saver();
    const SafeSaveResult res = saver.Bake("isle", true);
    EXPECT_FALSE(res.ok);
    EXPECT_EQ(res.error, "bake failed midway");
    EXPECT_EQ(ReadAll(r.World("isle")), "OLD");
    EXPECT_FALSE(r.terrain.IsBaked());
}

TEST(TestTerrainBake, BakerFailureRemovesNothingLeftAndReportsError)
{
    Rig r("tb_bakerfail");
    r.baker.fail = true;
    TerrainSaver saver = r.Saver();
    const SafeSaveResult res = saver.Bake("isle", false);
    EXPECT_FALSE(res.ok);
    EXPECT_EQ(res.error, "bake failed");
    EXPECT_FALSE(r.terrain.IsBaked());
}

TEST(TestTerrainBake, ExistingFileRefusedWithoutOverwriteAndKeptIntact)
{
    Rig r("tb_exists");
    WriteAll(r.World("isle"), "OLD");
    TerrainSaver saver = r.Saver();
    const SafeSaveResult res = saver.Bake("isle", false);
    EXPECT_FALSE(res.ok);
    EXPECT_NE(res.error.find("already exists"), std::string::npos);
    EXPECT_EQ(ReadAll(r.World("isle")), "OLD");
    EXPECT_EQ(r.baker.calls, 0);

    ASSERT_TRUE(saver.Bake("isle", true).ok);
    EXPECT_EQ(ReadAll(r.World("isle")), kWorldText);
}

TEST(TestTerrainBake, HandAuthoredRecordRefusedEvenWithOverwrite)
{
    Rig r("tb_hand");
    WriteAll(r.tmp.Path("assets.catalogue.json"), "{\"assets\":[{\"id\":\"cow.world_isle\",\"type\":\"cow.world\"}]}\n");
    TerrainSaver saver = r.Saver();
    const SafeSaveResult res = saver.Bake("isle", true);
    EXPECT_FALSE(res.ok);
    EXPECT_NE(res.error.find("hand-authored"), std::string::npos);
    EXPECT_EQ(r.baker.calls, 0);
    EXPECT_FALSE(fs::exists(r.World("isle")));
}

TEST(TestTerrainBake, NoSourceUsesExactMessageAndWritesNothing)
{
    Rig r("tb_nosource");
    TerrainSaver saver = r.Saver(nullptr, false);
    const SafeSaveResult res = saver.Bake("isle", false);
    EXPECT_FALSE(res.ok);
    EXPECT_EQ(res.error, "saving needs a dev launch (`dia launch`): the `source` alias is missing");
    EXPECT_EQ(r.baker.calls, 0);
}

TEST(TestTerrainBake, InvalidIdRefused)
{
    Rig r("tb_badid");
    TerrainSaver saver = r.Saver();
    EXPECT_FALSE(saver.Bake("Bad..Id", false).ok);
    EXPECT_EQ(r.baker.calls, 0);
}
