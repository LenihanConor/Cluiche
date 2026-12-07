#include "pch.h"
#include <gtest/gtest.h>

#include <DraoiHexWorldAssetBundle/IWorldAssetParticipant.h>
#include <DraoiHexWorldAssetBundle/ParticipantRegistry.h>
#include <DraoiHexWorldAssetBundle/Testing/FakeBundleFileSource.h>
#include <Modules/HexWorldAssetBundle/Pure/CatalogueFile.h>
#include <Modules/HexWorldAssetBundle/StartStateSaver.h>
#include <Modules/HexWorldAssetBundle/Testing/TempSourceBuilder.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace CoW;
using namespace CoW::Testing;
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

Json::Value Doc(const char* json)
{
    Json::Value v;
    Json::Reader r;
    r.parse(json, v);
    return v;
}

// Kind `ecology_start`: Apply replaces the edit set with the file's cells, Paint adds to it, Capture returns the
// cumulative set as {"cells": [...]} in the order held.
class FakeStartParticipant : public IWorldAssetParticipant
{
public:
    Dia::Core::StringCRC Kind() const override { return Dia::Core::StringCRC("ecology_start"); }
    Dia::Core::StringCRC PackFormat() const override { return Dia::Core::StringCRC::kZero; }
    bool Apply(const Json::Value& part, ApplyReport&) override
    {
        mCells = part["cells"];
        if (!mCells.isArray()) mCells = Json::Value(Json::arrayValue);
        return true;
    }
    Json::Value Capture() const override
    {
        Json::Value v(Json::objectValue);
        v["cells"] = mCells;
        return v;
    }
    bool IsReady(uint32_t) const override { return true; }
    void Paint(const char* cellJson)
    {
        if (!mCells.isArray()) mCells = Json::Value(Json::arrayValue);
        mCells.append(Doc(cellJson));
    }
    Json::Value mCells = Json::Value(Json::arrayValue);
};

struct Rig
{
    TempSourceBuilder tmp;
    Draoi::HexWorld::AssetBundle::Testing::FakeBundleFileSource files;
    FakeStartParticipant participant;
    ParticipantRegistry registry;
    TerrainState terrain;
    std::vector<std::pair<BundleLogLevel, std::string>> logLines;
    StartStateSeams seams;
    StartStateManager manager;

    static StartStateSeams MakeSeams(Rig& r)
    {
        StartStateSeams s;
        s.files = &r.files;
        s.registry = &r.registry;
        s.kinds.startState = "ecology_start";
        s.terrain = &r.terrain;
        s.log = [&r](BundleLogLevel l, const std::string& m) { r.logLines.emplace_back(l, m); };
        return s;
    }

    explicit Rig(const char* name, bool baked = true) : tmp(name), manager(StartStateSeams())
    {
        registry.Register(&participant);
        if (baked) terrain.SetBaked("isle", "h123");
        seams = MakeSeams(*this);
        manager = StartStateManager(seams);
    }

    StartStateSaver Saver(bool withSource = true, ICatalogueFileSystem* f = nullptr)
    {
        return StartStateSaver(manager, seams, terrain, withSource ? tmp.SourceRoot() : std::string(), f);
    }
    std::string Target(const char* id) const
    {
        return tmp.Path((std::string("Global/Ecology/StartStates/") + id + ".ecostate.json").c_str());
    }
    int Logs(BundleLogLevel level, const char* contains) const
    {
        int n = 0;
        for (const auto& l : logLines)
            if (l.first == level && l.second.find(contains) != std::string::npos) ++n;
        return n;
    }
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
}

TEST(TestStartStateSaveAs, WritesWorldReferenceAndEditedCellsAsStableText)
{
    Rig r("sss_golden");
    r.participant.Paint("{\"q\":2,\"r\":1,\"set_field\":\"moisture\",\"value\":0.5}");
    r.participant.Paint("{\"q\":0,\"r\":3,\"set_field\":\"biomass\",\"value\":4}");
    StartStateSaver saver = r.Saver();
    const SafeSaveResult res = saver.Save("meadow", false);
    ASSERT_TRUE(res.ok) << res.error;
    EXPECT_EQ(ReadAll(r.Target("meadow")),
        "{\n  \"format\": \"cow.ecology_start\",\n  \"version\": 1,\n"
        "  \"cells\": [\n"
        "    {\n      \"q\": 2,\n      \"r\": 1,\n      \"set_field\": \"moisture\",\n      \"value\": 0.5\n    },\n"
        "    {\n      \"q\": 0,\n      \"r\": 3,\n      \"set_field\": \"biomass\",\n      \"value\": 4\n    }\n"
        "  ],\n"
        "  \"world\": {\n    \"baked\": \"isle\",\n    \"hash\": \"h123\"\n  }\n}\n");
    EXPECT_EQ(r.Logs(BundleLogLevel::Info, "meadow"), 1);
}

TEST(TestStartStateSaveAs, RecordTypeIsTheStartStateFormatId)
{
    Rig r("sss_record");
    r.participant.Paint("{\"q\":1,\"r\":1,\"set_field\":\"moisture\",\"value\":1}");
    StartStateSaver saver = r.Saver();
    ASSERT_TRUE(saver.Save("meadow", false).ok);
    const CatalogueFile cat = r.Catalogue();
    const CatalogueValue* rec = FindRecord(cat, MakeRecordId(StartStateKind().formatId, "meadow"));
    ASSERT_NE(rec, nullptr);
    EXPECT_EQ(rec->members.at("type").text, StartStateKind().formatId);
    EXPECT_EQ(rec->members.at("author").text, "game");
    EXPECT_EQ(rec->members.at("source_path").text, "Global/Ecology/StartStates/meadow.ecostate.json");
}

TEST(TestStartStateSaveAs, RefusesNonBakedTerrainAndWritesNothing)
{
    Rig r("sss_notbaked", false);
    r.participant.Paint("{\"q\":1,\"r\":1,\"set_field\":\"moisture\",\"value\":1}");
    StartStateSaver saver = r.Saver();
    const SafeSaveResult res = saver.Save("meadow", false);
    EXPECT_FALSE(res.ok);
    EXPECT_NE(res.error.find("bake the terrain first"), std::string::npos);
    EXPECT_FALSE(fs::exists(r.Target("meadow")));
    EXPECT_EQ(r.manager.CurrentStartState(), "");
}

TEST(TestStartStateSaveAs, RefusesEmptyEditSetWithError)
{
    Rig r("sss_empty");
    StartStateSaver saver = r.Saver();
    const SafeSaveResult res = saver.Save("meadow", false);
    EXPECT_FALSE(res.ok);
    EXPECT_NE(res.error.find("no edited cells"), std::string::npos);
    EXPECT_FALSE(fs::exists(r.Target("meadow")));
    EXPECT_EQ(r.Logs(BundleLogLevel::Error, "no edited cells"), 1);
}

TEST(TestStartStateSaveAs, WritesUnionOfLoadedAndPaintedCells)
{
    Rig r("sss_union");
    r.files.Add("Global/Ecology/StartStates/base.ecostate.json",
        "{\"format\":\"cow.ecology_start\",\"version\":1,\"world\":{\"hash\":\"h123\"},"
        "\"cells\":[{\"q\":1,\"r\":1,\"set_field\":\"moisture\",\"value\":1},{\"q\":2,\"r\":2,\"set_field\":\"moisture\",\"value\":2}]}");
    std::string err;
    ASSERT_TRUE(r.manager.Load("base", err)) << err;
    r.participant.Paint("{\"q\":3,\"r\":3,\"set_field\":\"biomass\",\"value\":3}");

    StartStateSaver saver = r.Saver();
    const SafeSaveResult res = saver.Save("more", false);
    ASSERT_TRUE(res.ok) << res.error;
    Json::Value written;
    Json::Reader reader;
    ASSERT_TRUE(reader.parse(ReadAll(r.Target("more")), written));
    ASSERT_EQ(written["cells"].size(), 3u);
    EXPECT_EQ(written["cells"][0]["q"].asInt(), 1);
    EXPECT_EQ(written["cells"][1]["q"].asInt(), 2);
    EXPECT_EQ(written["cells"][2]["q"].asInt(), 3);
}

TEST(TestStartStateSaveAs, AfterSaveLoadedIdIsSavedIdAndBaselineIsRecorded)
{
    Rig r("sss_marksaved");
    r.participant.Paint("{\"q\":1,\"r\":1,\"set_field\":\"moisture\",\"value\":1}");
    StartStateSaver saver = r.Saver();
    ASSERT_TRUE(saver.Save("meadow", false).ok);
    EXPECT_EQ(r.manager.CurrentStartState(), "meadow");
    EXPECT_EQ(r.manager.AppliedCapture(), r.participant.Capture());
}

TEST(TestStartStateSaveAs, ManagerMarkSavedSetsIdAndBaseline)
{
    Rig r("sss_mgr");
    r.manager.MarkSaved("x", Doc("{\"cells\":[1]}"));
    EXPECT_EQ(r.manager.CurrentStartState(), "x");
    EXPECT_EQ(r.manager.AppliedCapture(), Doc("{\"cells\":[1]}"));
}

TEST(TestStartStateSaveAs, ExistingFileRefusedUnlessOverwriteAndNothingChanges)
{
    Rig r("sss_exists");
    r.participant.Paint("{\"q\":1,\"r\":1,\"set_field\":\"moisture\",\"value\":1}");
    WriteAll(r.Target("meadow"), "KEEP\n");
    StartStateSaver saver = r.Saver();
    const SafeSaveResult res = saver.Save("meadow", false);
    EXPECT_FALSE(res.ok);
    EXPECT_EQ(ReadAll(r.Target("meadow")), "KEEP\n");
    EXPECT_EQ(r.manager.CurrentStartState(), "");
    const SafeSaveResult over = saver.Save("meadow", true);
    EXPECT_TRUE(over.ok) << over.error;
    EXPECT_EQ(r.Logs(BundleLogLevel::Warning, "overwritten"), 1);
}

TEST(TestStartStateSaveAs, HandAuthoredRecordRefusedEvenWithOverwrite)
{
    Rig r("sss_hand");
    r.participant.Paint("{\"q\":1,\"r\":1,\"set_field\":\"moisture\",\"value\":1}");
    const std::string recId = MakeRecordId(StartStateKind().formatId, "meadow");
    WriteAll(r.tmp.Path("assets.catalogue.json"),
        "{\"assets\": [{\"id\": \"" + recId + "\", \"type\": \"" + StartStateKind().formatId + "\"}]}\n");
    WriteAll(r.Target("meadow"), "HAND\n");
    StartStateSaver saver = r.Saver();
    const SafeSaveResult res = saver.Save("meadow", true);
    EXPECT_FALSE(res.ok);
    EXPECT_NE(res.error.find(recId), std::string::npos);
    EXPECT_EQ(ReadAll(r.Target("meadow")), "HAND\n");
    EXPECT_EQ(r.manager.CurrentStartState(), "");
}

TEST(TestStartStateSaveAs, MissingSourceAliasRefusesWithExactMessage)
{
    Rig r("sss_nosource");
    r.participant.Paint("{\"q\":1,\"r\":1,\"set_field\":\"moisture\",\"value\":1}");
    StartStateSaver saver = r.Saver(false);
    const SafeSaveResult res = saver.Save("meadow", false);
    EXPECT_FALSE(res.ok);
    EXPECT_EQ(res.error, kMissingSourceMessage);
}

TEST(TestStartStateSaveAs, SavedTextLoadsThroughStartStateManager)
{
    Rig r("sss_roundtrip");
    r.participant.Paint("{\"q\":2,\"r\":1,\"set_field\":\"moisture\",\"value\":0.5}");
    r.participant.Paint("{\"q\":0,\"r\":3,\"set_field\":\"biomass\",\"value\":4}");
    StartStateSaver saver = r.Saver();
    ASSERT_TRUE(saver.Save("meadow", false).ok);

    Rig other("sss_roundtrip2");
    other.files.Add(StartStatePath("meadow"), ReadAll(r.Target("meadow")));
    std::string err;
    ASSERT_TRUE(other.manager.Load("meadow", err)) << err;
    EXPECT_EQ(other.manager.CurrentStartState(), "meadow");
    EXPECT_EQ(other.participant.Capture(), r.participant.Capture());
}
