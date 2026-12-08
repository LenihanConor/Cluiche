// CoW::TerrainParticipant (kind "terrain"): the asset-bundle participant over WorldGenerationModule.
// Apply takes {baked: absolutePath}, a baked world document (no baked/preset key), or {preset, seed, size}; Capture reports baked / preset / edited / none.
#include <TestPaths.h>
#include <gtest/gtest.h>
#include <Modules/WorldGen/WorldGenerationModule.h>   // first: RandomStream.h must precede windows.h (min/max macros)
#include <Modules/WorldGen/TerrainParticipant.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldAssetBundle/Testing/ParticipantContractTests.h>
#include <Shared/WorldGeneration/CoWTesting/CoWTerrainRulesTestHelpers.h>
#include <DiaCore/Json/external/json/json.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>

using namespace CoW;
using Dia::Core::StringCRC;
using Draoi::HexWorld::AssetBundle::ApplyReport;
using Draoi::HexWorld::AssetBundle::IWorldAssetParticipant;
namespace Contract = Draoi::HexWorld::AssetBundle::Testing;

namespace
{
    namespace fs = std::filesystem;

    // A module on its own (no bus): the session is driven by Settle(), as the module's update would.
    struct TerrainFixture
    {
        WorldGenerationModule module{ StringCRC("WorldGenerationModule") };
        bool rulesReady = [this]
        {
            module.SetRulesSidecarText(CoW::WorldGeneration::TestSidecarText());
            module.LoadRulesSidecar();
            module.GetSession().SetBiomeRegistry(&::Draoi::HexWorld::Testing::ShippedBiomeRegistry());
            module.GetSession().SetPresetDirectories(
                Dia::Testing::RepoPath("Cluiche/Assets/CoW/Global/WorldGen/Presets").string(), std::string());
            return true;
        }();
        Dia::Maths::RandomStream rng{ 1 };

        void Settle()
        {
            for (int i = 0; i < 200 && (module.GetSession().IsDirty() || module.GetSession().IsGenerating()); ++i)
                module.GetSession().Tick(rng);
        }
    };

    fs::path ScratchDir()
    {
        const fs::path dir = Dia::Testing::TempDir() / "cow_terrain_participant";
        std::error_code ec;
        fs::create_directories(dir, ec);
        return dir;
    }

    // Exports a Small world (default seed) once and returns its path; the file is shared by every test.
    std::string BakedFile()
    {
        static const std::string path = []
        {
            TerrainFixture f;
            f.Settle();
            const fs::path file = ScratchDir() / "isle.wld.json";
            EXPECT_TRUE(f.module.ExportWorldFileToPath(file.string())["success"].asBool());
            return file.string();
        }();
        return path;
    }

    Json::Value BakedSpec() { Json::Value v(Json::objectValue); v["baked"] = BakedFile(); return v; }
    Json::Value PresetSpec(const char* id, Json::UInt64 seed, const char* size)
    {
        Json::Value v(Json::objectValue);
        v["preset"] = id;
        v["seed"] = seed;
        v["size"] = size;
        return v;
    }

    // Owns the fixture so a participant handed out by the contract factory keeps its world alive.
    class OwnedTerrainParticipant : public IWorldAssetParticipant
    {
    public:
        TerrainFixture fixture;
        TerrainParticipant inner{ fixture.module };

        StringCRC Kind() const override { return inner.Kind(); }
        StringCRC PackFormat() const override { return inner.PackFormat(); }
        bool Apply(const Json::Value& v, ApplyReport& r) override { return inner.Apply(v, r); }
        Json::Value Capture() const override { return inner.Capture(); }
        bool IsReady(uint32_t rev) const override { return inner.IsReady(rev); }
    };

    bool CaptureMatchesSpec(const Json::Value& spec, const Json::Value& captured)
    {
        if (!spec.isObject() || !captured.isObject()) { return spec == captured; }
        if (spec.isMember("baked"))
        {
            const std::string stem = fs::path(spec["baked"].asString()).filename().string();
            return captured["source"].asString() == "baked" && captured["id"].asString() == stem.substr(0, stem.find('.')) &&
                   !captured["hash"].asString().empty() && captured["size"].asString() == "Small";
        }
        if (spec.isMember("preset"))
        {
            return captured["source"].asString() == "preset" && captured["preset"] == spec["preset"] &&
                   captured["seed"].asUInt64() == spec["seed"].asUInt64() && captured["size"] == spec["size"];
        }
        return spec == captured;
    }

    Contract::ParticipantContractFactory MakeTerrainFactory()
    {
        Contract::ParticipantContractFactory f;
        f.mName = "terrain";
        f.mCreate = [] { return std::unique_ptr<IWorldAssetParticipant>(new OwnedTerrainParticipant()); };
        f.mValue = BakedSpec();
        f.mSecondValue = PresetSpec("highlands", 99, "Standard");
        f.mBadValue = PresetSpec("no_such_preset", 5, "Small");
        f.mRevision = 1;
        f.mInitialise = [](IWorldAssetParticipant& p, uint32_t) { static_cast<OwnedTerrainParticipant&>(p).fixture.Settle(); };
        f.mEquals = &CaptureMatchesSpec;
        return f;
    }

    std::string HashOf(TerrainFixture& f) { return f.module.GetWorldContentHash(); }
}

DRAOI_PARTICIPANT_CONTRACT_TESTS(TerrainParticipantContract)
INSTANTIATE_TEST_SUITE_P(TerrainParticipant, TerrainParticipantContract,
    ::testing::Values(MakeTerrainFactory()), ParticipantContractNameGenerator);

TEST(TerrainParticipant, KindIsTerrainAndPackFormatIsZero)
{
    TerrainFixture f;
    TerrainParticipant p(f.module);
    EXPECT_EQ(p.Kind(), StringCRC("terrain"));
    EXPECT_EQ(p.PackFormat(), StringCRC::kZero);
}

TEST(TerrainParticipant, CaptureWithNoWorldIsSourceNone)
{
    TerrainFixture f;
    TerrainParticipant p(f.module);
    const Json::Value c = p.Capture();
    EXPECT_EQ(c["source"].asString(), "none");
    EXPECT_EQ(c.getMemberNames().size(), 1u);
}

TEST(TerrainParticipant, CaptureAfterImportIsBakedWithHash)
{
    TerrainFixture f;
    TerrainParticipant p(f.module);
    ApplyReport r;
    ASSERT_TRUE(p.Apply(BakedSpec(), r)) << r.mError;
    const Json::Value c = p.Capture();
    EXPECT_EQ(c["source"].asString(), "baked");
    EXPECT_EQ(c["id"].asString(), "isle");
    EXPECT_EQ(c["hash"].asString(), HashOf(f));
    EXPECT_EQ(c["hash"].asString().size(), 16u);
    EXPECT_EQ(c["size"].asString(), "Small");
}

TEST(TerrainParticipant, CaptureAfterGenerateViaPresetIsPreset)
{
    TerrainFixture f;
    TerrainParticipant p(f.module);
    ApplyReport r;
    ASSERT_TRUE(p.Apply(PresetSpec("continental", 1234, "Small"), r)) << r.mError;
    f.Settle();
    ASSERT_GE(f.module.GetWorldRevision(), 1u);
    EXPECT_TRUE(CaptureMatchesSpec(PresetSpec("continental", 1234, "Small"), p.Capture())) << p.Capture().toStyledString();
    EXPECT_EQ(f.module.GetSession().Seed(), 1234u);
}

TEST(TerrainParticipant, PresetSizeSetsTheWorldDimensions)
{
    TerrainFixture f;
    TerrainParticipant p(f.module);
    ApplyReport r;
    ASSERT_TRUE(p.Apply(PresetSpec("continental", 5, "Large"), r)) << r.mError;
    EXPECT_EQ(f.module.GetSession().Dimensions().width, Draoi::HexWorld::WorldSizeDimensions(Draoi::HexWorld::WorldSize::Large).width);
    EXPECT_EQ(p.Capture()["size"].asString(), "Large");
}

TEST(TerrainParticipant, SliderChangeAfterPresetCapturesEdited)
{
    TerrainFixture f;
    TerrainParticipant p(f.module);
    ApplyReport r;
    ASSERT_TRUE(p.Apply(PresetSpec("continental", 1234, "Small"), r)) << r.mError;
    f.Settle();
    ASSERT_EQ(p.Capture()["source"].asString(), "preset");
    const float current = f.module.GetSession().Shape().landFraction;
    Json::Value set(Json::objectValue);
    set["landFraction"] = current > 0.5f ? current - 0.1 : current + 0.1;
    ASSERT_TRUE(f.module.GetSession().Set(set)["success"].asBool());
    const Json::Value c = p.Capture();
    EXPECT_EQ(c["source"].asString(), "edited");
    EXPECT_EQ(c.getMemberNames().size(), 1u);
}

TEST(TerrainParticipant, EditAfterBakedImportCapturesEditedOrPreset_NotBaked)
{
    TerrainFixture f;
    TerrainParticipant p(f.module);
    ApplyReport r;
    ASSERT_TRUE(p.Apply(BakedSpec(), r)) << r.mError;
    Json::Value set(Json::objectValue);
    set["unlock"] = true;
    set["seed"] = 31337;
    ASSERT_TRUE(f.module.GetSession().Set(set)["success"].asBool());
    f.Settle();
    EXPECT_NE(p.Capture()["source"].asString(), "baked");
}

TEST(TerrainParticipant, SliderChangeAfterBakedImportCapturesEdited)
{
    TerrainFixture f;
    TerrainParticipant p(f.module);
    ApplyReport r;
    ASSERT_TRUE(p.Apply(PresetSpec("continental", 1, "Small"), r)) << r.mError;
    f.Settle();
    ASSERT_TRUE(p.Apply(BakedSpec(), r)) << r.mError;
    EXPECT_EQ(p.Capture()["source"].asString(), "baked");
    const float current = f.module.GetSession().Shape().landFraction;
    Json::Value set(Json::objectValue);
    set["unlock"] = true;
    set["landFraction"] = current > 0.5f ? current - 0.1 : current + 0.1;
    ASSERT_TRUE(f.module.GetSession().Set(set)["success"].asBool());
    EXPECT_EQ(p.Capture()["source"].asString(), "edited");
}

TEST(TerrainParticipant, HashIsIdenticalForTheSameWorldExportedTwice)
{
    TerrainFixture f;
    TerrainParticipant p(f.module);
    ApplyReport r;
    ASSERT_TRUE(p.Apply(BakedSpec(), r)) << r.mError;
    const std::string first = p.Capture()["hash"].asString();
    const fs::path again = ScratchDir() / "isle_again.wld.json";
    ASSERT_TRUE(f.module.ExportWorldFileToPath(again.string())["success"].asBool());

    TerrainFixture g;
    TerrainParticipant q(g.module);
    Json::Value spec(Json::objectValue);
    spec["baked"] = again.string();
    ASSERT_TRUE(q.Apply(spec, r)) << r.mError;
    EXPECT_EQ(q.Capture()["hash"].asString(), first);
    EXPECT_EQ(q.Capture()["id"].asString(), "isle_again");
}

TEST(TerrainParticipant, HashDiffersAfterAOneCellChange)
{
    TerrainFixture f;
    TerrainParticipant p(f.module);
    ApplyReport r;
    ASSERT_TRUE(p.Apply(BakedSpec(), r)) << r.mError;
    const std::string before = p.Capture()["hash"].asString();

    Json::Value doc;
    {
        std::ifstream in(BakedFile(), std::ios::binary);
        std::stringstream ss;
        ss << in.rdbuf();
        Json::CharReaderBuilder b;
        std::string errs;
        std::istringstream is(ss.str());
        ASSERT_TRUE(Json::parseFromStream(b, is, &doc, &errs)) << errs;
    }
    Json::Value& cell = doc["world"]["cells"][0];
    cell["elevation"] = cell["elevation"].asDouble() + 0.015625;
    const fs::path edited = ScratchDir() / "isle_edited.wld.json";
    {
        Json::StreamWriterBuilder w;
        w["indentation"] = "";
        std::ofstream out(edited, std::ios::binary);
        out << Json::writeString(w, doc);
    }
    Json::Value spec(Json::objectValue);
    spec["baked"] = edited.string();
    ASSERT_TRUE(p.Apply(spec, r)) << r.mError;
    EXPECT_NE(p.Capture()["hash"].asString(), before);
}

TEST(TerrainParticipant, FailedApplyLeavesCaptureUnchangedAndSetsAMessage)
{
    Json::Value bothKeys = PresetSpec("continental", 5, "Small");
    bothKeys["baked"] = BakedFile();
    Json::Value neither(Json::objectValue);
    Json::Value relative(Json::objectValue);
    relative["baked"] = "isle.wld.json";
    Json::Value missing(Json::objectValue);
    missing["baked"] = (ScratchDir() / "does_not_exist.wld.json").string();
    Json::Value badBakedType(Json::objectValue);
    badBakedType["baked"] = 7;
    Json::Value noSeed = PresetSpec("continental", 5, "Small");
    noSeed.removeMember("seed");
    Json::Value stringSeed = PresetSpec("continental", 5, "Small");
    stringSeed["seed"] = "5";

    const std::pair<const char*, Json::Value> cases[] = {
        { "non-object", Json::Value("text") },
        { "null", Json::Value() },
        { "both keys", bothKeys },
        { "neither key", neither },
        { "unknown preset", PresetSpec("no_such_preset", 5, "Small") },
        { "bad size", PresetSpec("continental", 5, "Huge") },
        { "lowercase size", PresetSpec("continental", 5, "small") },
        { "seed 0", PresetSpec("continental", 0, "Small") },
        { "seed above 2^53", PresetSpec("continental", (Json::UInt64(1) << 53) + 1, "Small") },
        { "missing seed", noSeed },
        { "string seed", stringSeed },
        { "relative baked path", relative },
        { "missing baked file", missing },
        { "baked not a string", badBakedType },
    };
    for (const auto& c : cases)
    {
        SCOPED_TRACE(c.first);
        TerrainFixture f;
        TerrainParticipant p(f.module);
        ApplyReport seed;
        ASSERT_TRUE(p.Apply(PresetSpec("continental", 77, "Large"), seed)) << seed.mError;
        f.Settle();
        const Json::Value before = p.Capture();
        const uint32_t revision = f.module.GetWorldRevision();
        ApplyReport r;
        EXPECT_FALSE(p.Apply(c.second, r));
        EXPECT_FALSE(r.mError.empty());
        EXPECT_EQ(p.Capture(), before);
        EXPECT_EQ(f.module.GetWorldRevision(), revision);
        EXPECT_FALSE(f.module.GetSession().IsDirty());
    }
}

namespace
{
    Json::Value BakedDocument()
    {
        std::ifstream in(BakedFile(), std::ios::binary);
        std::stringstream ss;
        ss << in.rdbuf();
        Json::Value doc;
        Json::CharReaderBuilder b;
        std::string errs;
        std::istringstream is(ss.str());
        EXPECT_TRUE(Json::parseFromStream(b, is, &doc, &errs)) << errs;
        return doc;
    }
}

TEST(TerrainParticipant, WorldDocumentImportsLikeThePathImport)
{
    TerrainFixture byPath;
    TerrainParticipant pathPart(byPath.module);
    ApplyReport r;
    ASSERT_TRUE(pathPart.Apply(BakedSpec(), r)) << r.mError;

    TerrainFixture byDoc;
    TerrainParticipant docPart(byDoc.module);
    ASSERT_TRUE(docPart.Apply(BakedDocument(), r)) << r.mError;
    const Json::Value c = docPart.Capture();
    EXPECT_EQ(c["source"].asString(), "baked");
    EXPECT_EQ(c["hash"].asString(), pathPart.Capture()["hash"].asString());
    EXPECT_EQ(c["hash"].asString(), HashOf(byDoc));
    EXPECT_EQ(c["id"].asString(), std::string());   // a document does not know its file
    EXPECT_EQ(c["size"].asString(), "Small");
    EXPECT_TRUE(byDoc.module.GetSession().IsLocked());
    EXPECT_TRUE(byDoc.module.GetSession().IsImported());
    EXPECT_EQ(byDoc.module.GetSession().Revision(), byPath.module.GetSession().Revision());
}

TEST(TerrainParticipant, WorldDocumentReplacesAnUnlockedGeneratedWorld)
{
    TerrainFixture f;
    TerrainParticipant p(f.module);
    ApplyReport r;
    ASSERT_TRUE(p.Apply(PresetSpec("continental", 77, "Large"), r)) << r.mError;
    f.Settle();
    ASSERT_TRUE(p.Apply(BakedDocument(), r)) << r.mError;
    EXPECT_EQ(p.Capture()["source"].asString(), "baked");
    EXPECT_EQ(p.Capture()["size"].asString(), "Small");
}

TEST(TerrainParticipant, MalformedWorldDocumentLeavesTheWorldUnchanged)
{
    Json::Value truncated = BakedDocument();
    truncated["world"].removeMember("cells");
    Json::Value junk(Json::objectValue);
    junk["hello"] = "world";
    Json::Value empty(Json::objectValue);

    const std::pair<const char*, Json::Value> cases[] = {
        { "missing cells", truncated }, { "unrelated object", junk }, { "empty object", empty } };
    for (const auto& c : cases)
    {
        SCOPED_TRACE(c.first);
        TerrainFixture f;
        TerrainParticipant p(f.module);
        ApplyReport seed;
        ASSERT_TRUE(p.Apply(PresetSpec("continental", 77, "Large"), seed)) << seed.mError;
        f.Settle();
        const Json::Value before = p.Capture();
        const uint32_t revision = f.module.GetWorldRevision();
        const std::string hash = HashOf(f);
        ApplyReport r;
        EXPECT_FALSE(p.Apply(c.second, r));
        EXPECT_FALSE(r.mError.empty());
        EXPECT_EQ(p.Capture(), before);
        EXPECT_EQ(f.module.GetWorldRevision(), revision);
        EXPECT_EQ(HashOf(f), hash);
        EXPECT_FALSE(f.module.GetSession().IsLocked());
    }
}

TEST(TerrainParticipant, WorldDocumentPlusBakedKeyIsRefusedAsBoth)
{
    Json::Value both = BakedDocument();
    both["baked"] = BakedFile();
    TerrainFixture f;
    TerrainParticipant p(f.module);
    ApplyReport r;
    EXPECT_FALSE(p.Apply(both, r));
    EXPECT_FALSE(r.mError.empty());
    EXPECT_EQ(p.Capture()["source"].asString(), "none");
}

TEST(TerrainParticipant, WorldDocumentWithAPresetKeyIsThePresetForm)
{
    Json::Value doc = BakedDocument();
    doc["preset"] = "continental";   // preset form now: seed and size are required, the document body is ignored
    TerrainFixture f;
    TerrainParticipant p(f.module);
    ApplyReport r;
    EXPECT_FALSE(p.Apply(doc, r));
    EXPECT_NE(r.mError.find("seed"), std::string::npos) << r.mError;
    EXPECT_EQ(p.Capture()["source"].asString(), "none");
}

TEST(TerrainParticipant, WorldDocumentImportPublishesOneRevisionBump)
{
    TerrainFixture f;
    TerrainParticipant p(f.module);
    ApplyReport r;
    const uint32_t before = f.module.GetWorldRevision();
    ASSERT_TRUE(p.Apply(BakedDocument(), r)) << r.mError;
    EXPECT_EQ(f.module.GetWorldRevision(), before + 1);
    EXPECT_TRUE(p.IsReady(f.module.GetWorldRevision()));
}

TEST(TerrainParticipant, SeedAtTwoToThe53IsAccepted)
{
    TerrainFixture f;
    TerrainParticipant p(f.module);
    ApplyReport r;
    EXPECT_TRUE(p.Apply(PresetSpec("continental", Json::UInt64(1) << 53, "Small"), r)) << r.mError;
    EXPECT_TRUE(p.Apply(PresetSpec("continental", 1, "Small"), r)) << r.mError;
}

TEST(TerrainParticipant, IsReadyFollowsTheWorldRevision)
{
    TerrainFixture f;
    TerrainParticipant p(f.module);
    EXPECT_FALSE(p.IsReady(1));
    EXPECT_TRUE(p.IsReady(0));
    f.Settle();
    EXPECT_TRUE(p.IsReady(f.module.GetWorldRevision()));
    EXPECT_FALSE(p.IsReady(f.module.GetWorldRevision() + 1));
}

TEST(TerrainParticipant, BakedWithAnyOtherKeyIsRefusedAndChangesNothing)
{
    TerrainFixture f;
    TerrainParticipant p(f.module);
    ApplyReport seed;
    ASSERT_TRUE(p.Apply(PresetSpec("continental", 77, "Small"), seed)) << seed.mError;
    f.Settle();
    const Json::Value before = p.Capture();
    const uint32_t revision = f.module.GetWorldRevision();

    for (const char* extra : { "size", "seed", "note" })
    {
        SCOPED_TRACE(extra);
        Json::Value spec = BakedSpec();
        spec[extra] = 1;
        ApplyReport r;
        EXPECT_FALSE(p.Apply(spec, r));
        EXPECT_FALSE(r.mError.empty());
        EXPECT_EQ(p.Capture(), before);
        EXPECT_EQ(f.module.GetWorldRevision(), revision);
        EXPECT_FALSE(f.module.GetSession().IsLocked());
    }
}

TEST(TerrainParticipant, ImportedWorldIsReadyForItsRevisionAndNotAFutureOne)
{
    TerrainFixture f;
    TerrainParticipant p(f.module);
    ApplyReport r;
    ASSERT_TRUE(p.Apply(BakedSpec(), r)) << r.mError;
    f.Settle();
    const uint32_t rev = f.module.GetWorldRevision();
    ASSERT_GT(rev, 0u);
    EXPECT_TRUE(p.IsReady(0));
    EXPECT_TRUE(p.IsReady(rev));
    EXPECT_FALSE(p.IsReady(rev + 1));
    EXPECT_TRUE(p.IsReady(rev));   // monotonic: asking about the future did not change anything
}
