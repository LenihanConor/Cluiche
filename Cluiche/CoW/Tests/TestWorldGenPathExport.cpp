// CoW::WorldGenerationModule::ExportWorldFileToPath: the path-accepting world export beside the name-only one.
#include <TestPaths.h>
#include <gtest/gtest.h>
#include <Modules/WorldGen/WorldGenerationModule.h>   // first: RandomStream.h must precede windows.h (min/max macros)
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DiaCellLayers/Testing/LogCapture.h>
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

    struct PathFixture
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

        explicit PathFixture(const char* tag)
        {
            dir = Dia::Testing::TempDir() / (std::string("cow_path_export_") + tag);
            std::error_code ec;
            fs::remove_all(dir, ec);
            fs::create_directories(dir / "named", ec);
            module.GetSession().SetWorldDirectories("", (dir / "named").string());
        }
        ~PathFixture()
        {
            std::error_code ec;
            fs::remove_all(dir, ec);
        }

        void Settle() { for (int i = 0; i < 80 && (module.GetSession().IsDirty() || module.GetSession().IsGenerating()); ++i) module.GetSession().Tick(rng); }

        static std::string Read(const fs::path& p)
        {
            std::ifstream in(p, std::ios::binary);
            std::stringstream ss;
            ss << in.rdbuf();
            return ss.str();
        }
    };
}

TEST(WorldGenPathExport, BytesEqualTheNameBasedExport)
{
    PathFixture f("bytes");
    f.Settle();
    Json::Value a(Json::objectValue);
    a["name"] = "w";
    ASSERT_TRUE(f.module.ExportWorldFile(a)["success"].asBool());

    const fs::path target = f.dir / "elsewhere" / "deep" / "w.wld.json";
    const Json::Value r = f.module.ExportWorldFileToPath(target.string());
    ASSERT_TRUE(r["success"].asBool()) << r["error"].asString();
    const std::string named = PathFixture::Read(f.dir / "named" / "w.wld.json");
    EXPECT_FALSE(named.empty());
    EXPECT_EQ(PathFixture::Read(target), named);
    EXPECT_EQ(r["bytes"].asUInt64(), named.size());
}

TEST(WorldGenPathExport, NameFormStillRefusesSeparators)
{
    PathFixture f("names");
    f.Settle();
    for (const char* bad : { "a/b", "a\\b", "..\\x", "../x" })
    {
        Json::Value a(Json::objectValue);
        a["name"] = bad;
        EXPECT_FALSE(f.module.ExportWorldFile(a)["success"].asBool()) << bad;
    }
}

TEST(WorldGenPathExport, DotDotEscapingRootIsRefusedAndLogged)
{
    PathFixture f("root");
    f.Settle();
    Dia::CellLayers::Testing::LogCapture log("HexWorld");
    const fs::path root = f.dir / "root";
    const fs::path escaping = root / ".." / "outside.wld.json";
    const Json::Value r = f.module.ExportWorldFileToPath(escaping.string(), root.string());
    EXPECT_FALSE(r["success"].asBool());
    EXPECT_TRUE(r["error"].isString());
    EXPECT_EQ(log.Warnings("escapes"), 1u);
    EXPECT_FALSE(fs::exists(f.dir / "outside.wld.json"));

    const Json::Value ok = f.module.ExportWorldFileToPath((root / "sub" / "in.wld.json").string(), root.string());
    EXPECT_TRUE(ok["success"].asBool()) << ok["error"].asString();
}

TEST(WorldGenPathExport, UnwritablePathIsACleanFailure)
{
    PathFixture f("unwritable");
    f.Settle();
    const std::string before = f.module.GetWorldContentHash();
    // A regular file stands where a parent directory would have to be.
    const fs::path blocker = f.dir / "blocker";
    { std::ofstream(blocker) << "x"; }
    const Json::Value r = f.module.ExportWorldFileToPath((blocker / "w.wld.json").string());
    EXPECT_FALSE(r["success"].asBool());
    EXPECT_TRUE(r["error"].isString());
    EXPECT_EQ(f.module.GetWorldContentHash(), before);

    EXPECT_FALSE(f.module.ExportWorldFileToPath("relative.wld.json")["success"].asBool());
    EXPECT_FALSE(f.module.ExportWorldFileToPath("")["success"].asBool());
}

TEST(WorldGenPathExport, NoWorldIsACleanFailure)
{
    PathFixture f("noworld");
    const fs::path target = f.dir / "none.wld.json";
    const Json::Value r = f.module.ExportWorldFileToPath(target.string());
    EXPECT_FALSE(r["success"].asBool());
    EXPECT_TRUE(r["error"].isString());
    EXPECT_FALSE(fs::exists(target));
}

TEST(WorldGenPathExport, ExistingFileIsOverwrittenWithIdenticalBytes)
{
    PathFixture f("overwrite");
    f.Settle();
    const fs::path target = f.dir / "o.wld.json";
    { std::ofstream(target, std::ios::binary) << "stale contents that are longer than nothing"; }
    ASSERT_TRUE(f.module.ExportWorldFileToPath(target.string())["success"].asBool());
    const std::string first = PathFixture::Read(target);
    ASSERT_TRUE(f.module.ExportWorldFileToPath(target.string())["success"].asBool());
    EXPECT_EQ(PathFixture::Read(target), first);
    EXPECT_EQ(first.find("stale"), std::string::npos);
    for (const auto& e : fs::directory_iterator(f.dir))
        EXPECT_EQ(e.path().string().find(".tmp"), std::string::npos) << e.path();
}
