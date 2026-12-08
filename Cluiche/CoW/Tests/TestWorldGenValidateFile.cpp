// cow.worldgen.validate {file}: WorldGenSession::ValidateFile and WorldGenerationModule::ValidateWorld validate a
// .wld.json from disk with the same guarantees as the no-arg form, without touching the loaded world, its revision or
// the kept fresh evidence.
#include <gtest/gtest.h>
#include <Modules/WorldGen/WorldGenerationModule.h>   // first: RandomStream.h must precede windows.h (min/max macros)
#include "WorldGenAppFixture.h"
#include <Shared/CoWNodeKinds.h>
#include <DraoiHexWorldTerrain/WorldGenSession.h>
#include <Shared/WorldGeneration/CoWTesting/GuaranteeSpecTestHelpers.h>
#include <DraoiHexWorldTerrain/Testing/SessionDrive.h>
#include <DraoiHexWorldTerrain/Testing/TestPlacers.h>
#include <sstream>

using namespace CoW::WorldGeneration;
using namespace Draoi::HexWorld;
using namespace CoW::WorldGeneration::Testing;
using namespace Draoi::HexWorld::Testing;

namespace
{
    namespace fs = std::filesystem;

    Json::Value Obj() { return Json::Value(Json::objectValue); }

    std::string Slurp(const fs::path& p)
    {
        std::ifstream in(p, std::ios::binary);
        std::stringstream ss;
        ss << in.rdbuf();
        return ss.str();
    }

    // Generates `seed` in a pure session (optionally with a Hearth-without-Nexus placer, which fails HearthNexus) and
    // writes it to `target`. Returns false on any step failing.
    bool WriteWorldFile(const fs::path& target, uint64_t seed, bool violating, const char* size = nullptr)
    {
        TestPlacer hearth("CoW.Site.Hearth", {}, 5);
        CoWSiteRegistry registry;
        TestSession s;
        if (violating)
        {
            if (!registry.Register(&hearth)) return false;
            s.SetSiteRegistry(&registry);
        }
        if (size != nullptr)
        {
            Json::Value a = Obj();
            a["size"] = size;
            if (!s.SetSize(a)["success"].asBool()) return false;
        }
        // A violating world needs the site pass (Regenerate). A passing one is a terrain-only preview (Set): an imported
        // world carries no node-limited excuses, so the WorldLayout guarantee only passes on worlds without regions.
        Json::Value regen = Obj();
        regen["seed"] = static_cast<Json::UInt64>(seed);
        Dia::Maths::RandomStream rng{ 1 };
        if (!(violating ? s.Regenerate(regen) : s.Set(regen))["success"].asBool()) return false;
        for (int i = 0; i < 400 && (s.IsDirty() || s.IsGenerating()); ++i) s.Tick(rng);
        return s.ExportWorldToPath(target.string())["success"].asBool();
    }

    class WorldGenValidateFileSession : public ::testing::Test
    {
    protected:
        void SetUp() override
        {
            static int counter = 0;
            mRoot = Dia::Testing::TempDir() / ("cow_validatefile_" + std::to_string(counter++));
            std::error_code ec;
            fs::remove_all(mRoot, ec);
            fs::create_directories(mRoot / "WorldGen" / "Baked", ec);
        }
        void TearDown() override
        {
            std::error_code ec;
            fs::remove_all(mRoot, ec);
        }
        void Generate(WorldGenSession& s, uint64_t seed)
        {
            Json::Value regen = Obj();
            regen["seed"] = static_cast<Json::UInt64>(seed);
            ASSERT_TRUE(s.Regenerate(regen)["success"].asBool());
            ASSERT_TRUE(s.Tick(mRng));
        }
        fs::path mRoot;
        Dia::Maths::RandomStream mRng{ 1 };
    };
}

TEST_F(WorldGenValidateFileSession, GoodFileValidatesOkAndLeavesTheSessionUntouched)
{
    const fs::path file = mRoot / "WorldGen" / "Baked" / "isle.wld.json";
    ASSERT_TRUE(WriteWorldFile(file, 21, false));
    TestSession s;
    Generate(s, 11);
    const uint32_t revision = s.Revision();
    std::string before, err;
    ASSERT_TRUE(s.BuildWorldDocumentText(before, err)) << err;
    const bool hadEvidence = s.HasEvidence();

    const Json::Value r = s.ValidateFile(file.string(), mRoot.string());
    ASSERT_TRUE(r["success"].asBool()) << r.toStyledString();
    EXPECT_TRUE(r["ok"].asBool()) << r.toStyledString();
    EXPECT_EQ(r["file"].asString(), "WorldGen/Baked/isle.wld.json");
    EXPECT_GE(r["guarantees"].size(), 2u);   // HearthNexus, DynastySpacing (no regions: no WorldLayout)
    EXPECT_EQ(s.Revision(), revision);
    EXPECT_EQ(r["revision"].asUInt(), revision);
    std::string after;
    ASSERT_TRUE(s.BuildWorldDocumentText(after, err)) << err;
    EXPECT_EQ(after, before);
    EXPECT_EQ(s.HasEvidence(), hadEvidence);
    EXPECT_FALSE(s.IsLocked());
    EXPECT_FALSE(s.IsImported());
}

TEST_F(WorldGenValidateFileSession, FileFailingAGuaranteeReportsNotOkWithoutChangingTheWorld)
{
    const fs::path file = mRoot / "bad.wld.json";
    ASSERT_TRUE(WriteWorldFile(file, 12, true));
    TestSession s;
    Generate(s, 11);
    const uint32_t revision = s.Revision();
    std::string before, err;
    ASSERT_TRUE(s.BuildWorldDocumentText(before, err)) << err;

    const Json::Value r = s.ValidateFile(file.string());
    ASSERT_TRUE(r["success"].asBool()) << r.toStyledString();
    EXPECT_FALSE(r["ok"].asBool());
    EXPECT_EQ(r["file"].asString(), "bad.wld.json");   // no root: the file name
    bool sawFailure = false;
    for (const Json::Value& g : r["guarantees"]) sawFailure = sawFailure || !g["ok"].asBool();
    EXPECT_TRUE(sawFailure);
    EXPECT_EQ(s.Revision(), revision);
    std::string after;
    ASSERT_TRUE(s.BuildWorldDocumentText(after, err)) << err;
    EXPECT_EQ(after, before);
}

TEST_F(WorldGenValidateFileSession, FileResultMatchesImportingTheFileAndRunningTheNoArgForm)
{
    const fs::path file = mRoot / "bad.wld.json";
    ASSERT_TRUE(WriteWorldFile(file, 12, true));   // a full generation: has regions, so the layout guarantee runs too
    TestSession viaFile;
    Generate(viaFile, 11);
    const Json::Value fromFile = viaFile.ValidateFile(file.string());
    ASSERT_TRUE(fromFile["success"].asBool()) << fromFile.toStyledString();

    TestSession viaImport;
    ASSERT_TRUE(viaImport.ImportWorldFromPath(file.string())["success"].asBool());
    const Json::Value fromImport = viaImport.Validate(Obj());
    ASSERT_TRUE(fromImport["success"].asBool());

    EXPECT_EQ(fromFile["ok"].asBool(), fromImport["ok"].asBool());
    ASSERT_EQ(fromFile["guarantees"].size(), fromImport["guarantees"].size());
    for (Json::ArrayIndex i = 0; i < fromFile["guarantees"].size(); ++i)
    {
        EXPECT_EQ(fromFile["guarantees"][i]["name"], fromImport["guarantees"][i]["name"]);
        EXPECT_EQ(fromFile["guarantees"][i]["ok"], fromImport["guarantees"][i]["ok"]);
        EXPECT_EQ(fromFile["guarantees"][i]["counts"], fromImport["guarantees"][i]["counts"]);
    }
}

TEST_F(WorldGenValidateFileSession, KeptFreshEvidenceIsNotReplacedByAFileValidate)
{
    const fs::path bad = mRoot / "bad.wld.json";
    ASSERT_TRUE(WriteWorldFile(bad, 12, true));
    TestSession s;
    Generate(s, 11);
    ASSERT_TRUE(s.Validate(Obj())["ok"].asBool());   // the world is fine: evidence says passed
    ASSERT_TRUE(s.HasEvidence());
    const uint32_t evidenceRevision = s.EvidenceRevision();
    ASSERT_TRUE(s.Evidence().passed);

    ASSERT_FALSE(s.ValidateFile(bad.string())["ok"].asBool());
    EXPECT_TRUE(s.HasEvidence());
    EXPECT_EQ(s.EvidenceRevision(), evidenceRevision);
    EXPECT_TRUE(s.Evidence().passed);
}

TEST_F(WorldGenValidateFileSession, NoArgFormIsUnchanged)
{
    TestSession none;
    const Json::Value refused = none.Validate(Obj());
    EXPECT_FALSE(refused["success"].asBool());
    EXPECT_EQ(refused["error"].asString(), "no world generated yet");

    TestSession s;
    Generate(s, 11);
    const Json::Value r = s.Validate(Obj());
    ASSERT_TRUE(r["success"].asBool()) << r.toStyledString();
    EXPECT_TRUE(r["ok"].asBool());
    EXPECT_FALSE(r.isMember("file"));
}

TEST_F(WorldGenValidateFileSession, AFileNeedsNoGeneratedWorld)
{
    const fs::path file = mRoot / "isle.wld.json";
    ASSERT_TRUE(WriteWorldFile(file, 21, false));
    TestSession none;
    const Json::Value r = none.ValidateFile(file.string());
    ASSERT_TRUE(r["success"].asBool()) << r.toStyledString();
    EXPECT_TRUE(r["ok"].asBool());
    EXPECT_EQ(none.Revision(), 0u);
}

TEST_F(WorldGenValidateFileSession, DifferentSizeFileValidatesAndKeepsTheSessionSize)
{
    const fs::path file = mRoot / "small.wld.json";
    ASSERT_TRUE(WriteWorldFile(file, 21, false, "Small"));
    TestSession s;
    Json::Value std1 = Obj();
    std1["size"] = "Large";
    ASSERT_TRUE(s.SetSize(std1)["success"].asBool());
    Generate(s, 11);
    const GridDimensions dims = s.World().dimensions;

    const Json::Value r = s.ValidateFile(file.string());
    ASSERT_TRUE(r["success"].asBool()) << r.toStyledString();
    EXPECT_TRUE(r["ok"].asBool());
    EXPECT_EQ(s.World().dimensions.width, dims.width);
    EXPECT_EQ(s.World().dimensions.height, dims.height);
}

TEST_F(WorldGenValidateFileSession, MissingMalformedAndDimensionInvalidFilesAreCleanFailures)
{
    const fs::path good = mRoot / "good.wld.json";
    ASSERT_TRUE(WriteWorldFile(good, 21, false));
    const fs::path garbage = mRoot / "garbage.wld.json";
    { std::ofstream(garbage) << "{ not json"; }
    const fs::path truncated = mRoot / "truncated.wld.json";
    { const std::string text = Slurp(good); std::ofstream(truncated, std::ios::binary) << text.substr(0, text.size() / 2); }
    const fs::path badDims = mRoot / "dims.wld.json";
    {
        Json::Value doc;
        Json::CharReaderBuilder b;
        std::string errs;
        std::istringstream in(Slurp(good));
        ASSERT_TRUE(Json::parseFromStream(b, in, &doc, &errs)) << errs;
        Json::Value& world = doc.isMember("world") ? doc["world"] : doc;
        ASSERT_TRUE(world.isMember("dimensions")) << doc.toStyledString().substr(0, 300);
        world["dimensions"]["width"] = 0;
        std::ofstream(badDims, std::ios::binary) << doc.toStyledString();
    }

    TestSession s;
    Generate(s, 11);
    const uint32_t revision = s.Revision();
    std::string before, err;
    ASSERT_TRUE(s.BuildWorldDocumentText(before, err)) << err;

    for (const fs::path& p : { mRoot / "nope.wld.json", garbage, truncated, badDims, mRoot })
    {
        const Json::Value r = s.ValidateFile(p.string());
        EXPECT_FALSE(r["success"].asBool()) << p;
        EXPECT_TRUE(r["error"].isString() && !r["error"].asString().empty()) << p;
    }
    EXPECT_FALSE(s.ValidateFile("relative.wld.json")["success"].asBool());
    EXPECT_FALSE(s.ValidateFile("")["success"].asBool());
    EXPECT_FALSE(s.ValidateFile((mRoot.parent_path() / "outside.wld.json").string(), mRoot.string())["success"].asBool());
    EXPECT_EQ(s.Revision(), revision);
    std::string after;
    ASSERT_TRUE(s.BuildWorldDocumentText(after, err)) << err;
    EXPECT_EQ(after, before);
}

// ---- the module's command body -----------------------------------------------------------------------------------------

TEST(WorldGenValidateFileModule, FileFormReportsTheFileAndLeavesWorldRevisionAndHashUnchanged)
{
    WgAppFixture f("vf_mod");
    ASSERT_TRUE(f.Boot());
    f.Pump(6);
    const fs::path bad = f.dir / "bad.wld.json";
    ASSERT_TRUE(WriteWorldFile(bad, 12, true));
    const fs::path good = f.dir / "good.wld.json";
    ASSERT_TRUE(WriteWorldFile(good, 21, false));
    const uint32_t revision = f.wg->GetWorldRevision();
    const std::string hash = f.wg->GetWorldContentHash();
    ASSERT_FALSE(hash.empty());
    const size_t msgs = f.msgs.size();

    Json::Value args = Obj();
    args["file"] = good.string();
    args["root"] = f.dir.string();
    const Json::Value ok = f.wg->ValidateWorld(args);
    ASSERT_TRUE(ok["success"].asBool()) << ok.toStyledString();
    EXPECT_TRUE(ok["ok"].asBool());
    EXPECT_EQ(ok["file"].asString(), "good.wld.json");

    args["file"] = bad.string();
    const Json::Value notOk = f.wg->ValidateWorld(args);
    ASSERT_TRUE(notOk["success"].asBool()) << notOk.toStyledString();
    EXPECT_FALSE(notOk["ok"].asBool());
    EXPECT_EQ(notOk["file"].asString(), "bad.wld.json");

    EXPECT_EQ(f.wg->GetWorldRevision(), revision);
    EXPECT_EQ(f.wg->GetWorldContentHash(), hash);
    f.Pump(6);
    EXPECT_EQ(f.msgs.size(), msgs);   // nothing republished
}

TEST(WorldGenValidateFileModule, NoArgFormStillValidatesTheCurrentWorld)
{
    WgAppFixture f("vf_noarg");
    ASSERT_TRUE(f.Boot());
    f.Pump(6);
    const Json::Value r = f.wg->ValidateWorld(Obj());
    ASSERT_TRUE(r["success"].asBool()) << r.toStyledString();
    EXPECT_TRUE(r["ok"].asBool());
    EXPECT_EQ(r["revision"].asUInt(), f.wg->GetWorldRevision());
    EXPECT_FALSE(r.isMember("file"));
    EXPECT_TRUE(f.wg->GetSession().HasEvidence());
}

TEST(WorldGenValidateFileModule, NoArgFormWithNoWorldRefuses)
{
    CoW::WorldGenerationModule module{ Dia::Core::StringCRC("WorldGenerationModule") };
    module.SetRulesSidecarText(CoW::WorldGeneration::TestSidecarText());
    module.LoadRulesSidecar();
    module.GetSession().SetBiomeRegistry(&::Draoi::HexWorld::Testing::ShippedBiomeRegistry());
    const Json::Value r = module.ValidateWorld(Obj());
    EXPECT_FALSE(r["success"].asBool());
    EXPECT_EQ(r["error"].asString(), "no world generated yet");
}

TEST(WorldGenValidateFileModule, MissingMalformedAndInvalidFilesFailCleanlyAndChangeNothing)
{
    WgAppFixture f("vf_fail");
    ASSERT_TRUE(f.Boot());
    f.Pump(6);
    const fs::path garbage = f.dir / "garbage.wld.json";
    { std::ofstream(garbage) << "{ not json"; }
    const uint32_t revision = f.wg->GetWorldRevision();
    const std::string hash = f.wg->GetWorldContentHash();
    const size_t msgs = f.msgs.size();

    for (const std::string& p : { (f.dir / "nope.wld.json").string(), garbage.string(), std::string("relative.wld.json") })
    {
        Json::Value args = Obj();
        args["file"] = p;
        const Json::Value r = f.wg->ValidateWorld(args);
        EXPECT_FALSE(r["success"].asBool()) << p;
        EXPECT_FALSE(r["error"].asString().empty()) << p;
    }
    Json::Value notString = Obj();
    notString["file"] = 5;
    EXPECT_FALSE(f.wg->ValidateWorld(notString)["success"].asBool());
    EXPECT_EQ(f.wg->GetWorldRevision(), revision);
    EXPECT_EQ(f.wg->GetWorldContentHash(), hash);
    f.Pump(6);
    EXPECT_EQ(f.msgs.size(), msgs);
}
