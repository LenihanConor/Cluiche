// CoW::WorldGenerationModule::GetWorldContentHash: the content hash of the current world's .wld.json document.
#include <TestPaths.h>
#include <gtest/gtest.h>
#include <Modules/WorldGen/WorldGenerationModule.h>   // first: RandomStream.h must precede windows.h (min/max macros)
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldAssetBundle/WorldContentHash.h>
#include <Shared/WorldGeneration/CoWTesting/CoWTerrainRulesTestHelpers.h>
#include <DiaCore/Json/external/json/json.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

using namespace CoW;
using Dia::Core::StringCRC;

namespace
{
    namespace fs = std::filesystem;

    struct HashFixture
    {
        WorldGenerationModule module{ StringCRC("WorldGenerationModule") };
        bool rulesReady = [this]
        {
            module.SetRulesSidecarText(CoW::WorldGeneration::TestSidecarText());
            module.LoadRulesSidecar();
            module.GetSession().SetBiomeRegistry(&::Draoi::HexWorld::Testing::ShippedBiomeRegistry());
            return true;
        }();
        Dia::Maths::RandomStream rng{ 1 };
        fs::path dir;

        explicit HashFixture(const char* tag)
        {
            dir = Dia::Testing::TempDir() / (std::string("cow_content_hash_") + tag);
            std::error_code ec;
            fs::remove_all(dir, ec);
            module.GetSession().SetWorldDirectories("", dir.string());
        }
        ~HashFixture()
        {
            std::error_code ec;
            fs::remove_all(dir, ec);
        }

        void Settle() { for (int i = 0; i < 80 && (module.GetSession().IsDirty() || module.GetSession().IsGenerating()); ++i) module.GetSession().Tick(rng); }

        Json::Value Export(const char* name)
        {
            Json::Value a(Json::objectValue);
            a["name"] = name;
            return module.ExportWorldFile(a);
        }
        Json::Value Import(const char* name)
        {
            Json::Value a(Json::objectValue);
            a["name"] = name;
            return module.ImportWorldFile(a);
        }
        Json::Value ReadDoc(const char* name)
        {
            std::ifstream in(dir / (std::string(name) + ".wld.json"), std::ios::binary);
            std::stringstream ss;
            ss << in.rdbuf();
            Json::Value doc;
            Json::CharReaderBuilder b;
            std::string errs;
            std::istringstream is(ss.str());
            EXPECT_TRUE(Json::parseFromStream(b, is, &doc, &errs)) << errs;
            return doc;
        }
        void WriteDoc(const char* name, const Json::Value& doc, bool pretty)
        {
            Json::StreamWriterBuilder w;
            w["indentation"] = pretty ? "      " : "";
            std::ofstream out(dir / (std::string(name) + ".wld.json"), std::ios::binary);
            out << Json::writeString(w, doc);
        }
    };
}

TEST(WorldGenContentHash, NoWorldGivesEmptyString)
{
    HashFixture f("empty");
    EXPECT_EQ(f.module.GetWorldContentHash(), std::string());
}

TEST(WorldGenContentHash, SameWorldHashedTwiceIsEqualAndWellFormed)
{
    HashFixture f("twice");
    f.Settle();
    const std::string a = f.module.GetWorldContentHash();
    const std::string b = f.module.GetWorldContentHash();
    EXPECT_EQ(a.size(), 16u);
    EXPECT_EQ(a, b);
}

TEST(WorldGenContentHash, ExportedThenImportedWorldKeepsItsHashAndMatchesTheFile)
{
    HashFixture f("roundtrip");
    f.Settle();
    const std::string before = f.module.GetWorldContentHash();
    ASSERT_FALSE(before.empty());

    ASSERT_TRUE(f.Export("w")["success"].asBool());
    const Json::Value doc = f.ReadDoc("w");
    EXPECT_EQ(Draoi::HexWorld::AssetBundle::WorldContentHash(doc), before);

    // Re-serialised, differently formatted file: same document, same hash.
    f.WriteDoc("w2", doc, true);
    ASSERT_EQ(Draoi::HexWorld::AssetBundle::WorldContentHash(f.ReadDoc("w2")), before);

    ASSERT_TRUE(f.Import("w2")["success"].asBool());
    EXPECT_EQ(f.module.GetWorldContentHash(), before);
}

TEST(WorldGenContentHash, OneCellChangeGivesADifferentHash)
{
    HashFixture f("onecell");
    f.Settle();
    const std::string before = f.module.GetWorldContentHash();
    ASSERT_TRUE(f.Export("w")["success"].asBool());

    Json::Value doc = f.ReadDoc("w");
    Json::Value& cell = doc["world"]["cells"][0];
    cell["elevation"] = cell["elevation"].asDouble() + 0.015625;
    f.WriteDoc("edited", doc, false);

    ASSERT_TRUE(f.Import("edited")["success"].asBool());
    const std::string after = f.module.GetWorldContentHash();
    EXPECT_FALSE(after.empty());
    EXPECT_NE(after, before);
}
