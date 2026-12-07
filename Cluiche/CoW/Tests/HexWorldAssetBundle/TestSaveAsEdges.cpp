// Save-as exhaustive gap audit (plan row 21). Edge tests plus the AC -> test map.
//
// AC map (spec save-as.md, Acceptance Criteria 1-16). "TSC" = TestSaveCommands, "TSE" = TestSaveAsEdges (this file).
//  1  Each command writes at the Asset Table path, stable formatting, returns the path:
//       TSC::PackSaveAsWritesFileCatalogueAndOneEvent, TSC::TerrainBakeWritesTheWorldAndPublishesOnce,
//       TSC::StartStateSaveAsWritesEditedCells, TSC::BundleSaveAsWritesTheBundleWithDisplayName,
//       TestSourceWriter::CreatesFoldersAndFile, TestPackSaveAs::WritesCaptureWithOverridesAsStableText,
//       TestPackSaveAs::AllThreeKindsWriteToTheirFolder..., TestBundleSaveAs::WritesAllLoadedPartsAsStableText,
//       TestStartStateSaveAs::WritesWorldReferenceAndEditedCellsAsStableText; TSE::Id48...ThroughEveryCommand.
//  2  No `source` alias: every command fails with the message, nothing written:
//       TSC::EveryCommandChecksTheSourceAliasFirst, TSC::MissingSourceReasonComesBeforeAnUnavailableSaver,
//       TestSourceWriter::MissingSourceFailsWithExactMessageAndWritesNothing, per-saver *MissingSource* tests
//       (TestPackSaveAs::RefusesWhenSourceAliasMissing, TestTerrainBake::NoSourceUsesExactMessage...,
//       TestStartStateSaveAs::MissingSourceAliasRefuses..., TestBundleSaveAs::MissingSourceFails...,
//       TestBundleSetDefault::NoSourceAliasRefuses...); TSE::PreviewEqualsSaveForEveryRefusalClass (no-source class).
//  3  Bad id / over 48 chars rejected, path never leaves Global/:
//       TestSaveAsIds::{AcceptsValidIds,RejectsInvalidIds,LengthBoundary48Vs49,NeverEscapesGlobal},
//       TestPackSaveAs::RefusesBadIds, TestTerrainBake::InvalidIdRefused; TSE::Id48..., TSE::Id49...
//  4  Existing file/record refused unless overwrite; no-author record refused even with overwrite; game record updated:
//       TestSourceWriter::{ExistingFileRefused...,HandAuthoredRecordRefusedEvenWithOverwrite},
//       TestCatalogueUpsert::{UpdatesGameRecordInPlace,HandAuthoredIsRefusedAndUnchanged,OwnershipResults},
//       per-saver *ExistingFile* / *HandAuthored* tests; TSE::OverwriteOfOwnRecordTwiceIsIdempotent,
//       TSE::DuplicateIdsInTheCatalogueAreRefused.
//  5  Atomic writes, failed write leaves old file or none:
//       TestSourceWriter::InjectedFailureMidWriteKeepsOldFileAndLeavesNoTmp; TSE::AssetWriteFailureMidWrite...,
//       TSE::StaleTmpFile..., TSE::TmpPathBlockedFailsCleanly, TSE::SourceFolderThatCannotBeCreated...,
//       TSE::ReadOnly... (disk full at the asset write).
//  6  Catalogue re-serialised in the repository format (golden on the real file):
//       TestCatalogueFile::Golden_RealCatalogue_ByteIdentical (+ Golden_Forced*); TSE::CrlfCatalogueRoundTripsCrlf.
//  7  New record fields: TestCatalogueUpsert::{WeatherPackGolden,EcologyAndHydroPackRecords,
//       BakedWorldValidatedAndTerrainHash,StartStateRecord,BundleContainsReferencesAndDisplayName}.
//  8  Fresh read, one retry then Error: TestCatalogueSafeWrite::{ReadsCatalogueFreshBeforeEveryWrite,
//       ChangedOnceRetriesAndSucceeds,ChangedTwiceFailsAndReplacesNothing}, TestSaveAsMetrics::CatalogueRetryIsCounted....
//  9  Catalogue failure removes a new asset file, keeps an overwritten one and says so:
//       TestCatalogueSafeWrite::{CatalogueFailureForNewFileRemovesAsset,
//       CatalogueFailureForOverwriteRestoresOldAssetAndSaysRecordNotUpdated}, TestTerrainBake::CatalogueFailureRemovesNewFile...;
//       TSE::DiskFullAtTheCatalogueWrite....
// 10  pack.save_as overrides/base/stale/empty: TestPackSaveAs::{WritesCaptureWithOverridesAsStableText,
//       StaleReSaveWritesCurrentBasedOnClearsStaleAndWarns,EmptyDiffSavesEnvelopeOnlyAndLogsInfo}.
// 11  terrain.bake: TestTerrainBake::{RefusesWithNoAcceptedWorldAndWritesNothing,RecordCarriesValidatedTrueAndTerrainHash,
//       TerrainBecomesBakedIdWithContentHash}, TestSharedWorldBakeLoadRoundTrip::*. The real baker half (ITerrainBaker
//       implemented by World Generation) is F6 row 5, not provable here.
// 12  startstate.save_as: TestStartStateSaveAs::{RefusesNonBakedTerrainAndWritesNothing,RefusesEmptyEditSetWithError,
//       WritesWorldReferenceAndEditedCellsAsStableText}.
// 13  bundle.save_as: TestBundleSaveAs::{WritesAllLoadedPartsAsStableText,OmitsPartsThatAreNotLoaded,Unsaved*,
//       EditedUnbakedTerrainIsRefusedWithBakeFirst}; TSE::BundleSavedAfterAPartialLoad....
// 14  bundle.set_default: TestBundleSetDefault::*, TestDiagameEditor::*, TestDiagameEditorRefusals::*,
//       TestWorldValidatedFlag::*; TSE::Id48... (set_default with a 48 char id).
// 15  WorldAssetSaved + status: TSC::{PackSaveAsWritesFileCatalogueAndOneEvent,StatusShowsTheSavedIdAndTheLastSaveWins,
//       StatusDoesNotChangeTheSavedIdOnFailure,WorldAssetSavedIsAPodBusMessageThatRoundTrips}.
// 16  A pipeline run between saves keeps every author:game record: GoogleTest half =
//       TestSaveSurvivesCatalogueRewrite::*, pytest test_cow_save_survives_pipeline (row 18); the full
//       `dia pipeline --target cow` run is a MANUAL smoke test (not automated here).
//
// Behaviour defined by this audit (documented, tested below):
//  - A catalogue with duplicate records for one id, a root that is not an object, or `assets` that is not an array is
//    REFUSED by every save (preview text identical); the file is never touched. (Before: the first duplicate was
//    updated and the rest left; a non-array `assets` was silently replaced; a non-object root lost the record.)
//  - A missing catalogue file is created by a save (fresh `{"assets": [...]}`); an existing but empty or invalid file
//    is refused. SafeCatalogueEdit (validated flag) refuses a missing catalogue.
//  - Overwrite after an asset write succeeded but the catalogue write failed leaves the new asset (spec: "the Error says
//    the record was not updated"); a newly created asset is removed.
//  - bundle.save_as after a partial load saves the parts that were applied (a refused/skipped part is simply absent).
//  - TempSourceBuilder places a catalogue copy under Global/, but SafeSave reads `<source>/assets.catalogue.json`
//    (the real layout: catalogue beside Global/), so the copy is unused by the savers.
#include "pch.h"
#include <gtest/gtest.h>

#include <Modules/HexWorldAssetBundle/SaveCoordinator.h>
#include <Modules/HexWorldAssetBundle/SourceWriter.h>
#include <Modules/HexWorldAssetBundle/Testing/SaveCommandRig.h>
#include <Modules/HexWorldAssetBundle/WorldValidatedFlag.h>

#include <DraoiHexWorldSimRunner/AtomicWrite.h>

#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace CoW;
using namespace CoW::Testing;
using namespace Draoi::HexWorld::AssetBundle;

namespace
{
Json::Value Doc(const char* json)
{
    Json::Value v;
    Json::Reader r;
    r.parse(json, v);
    return v;
}

bool Ok(const Json::Value& envelope) { return envelope["success"].asBool(); }

const char* kWeatherPack = "{\"format\":\"pack.w\",\"version\":1}";
const char* kWeatherEdited = "{\"format\":\"pack.w\",\"version\":1,\"basedOn\":\"abc\",\"gale\":9}";
const char* kEcologyEdited = "{\"format\":\"pack.e\",\"version\":1,\"basedOn\":\"abc\",\"wet\":2}";
const char* kHydroEdited = "{\"format\":\"pack.h\",\"version\":1,\"basedOn\":\"abc\",\"flow\":3}";
const char* kCells = "{\"cells\":[{\"q\":1,\"r\":1,\"set_field\":\"moisture\",\"value\":1}]}";
const char* kNoCells = "{\"cells\":[]}";

std::string CatalogueOf(const SaveRig& r) { return r.tmp.Path("assets.catalogue.json"); }

// Every file under the root with its bytes: proves "nothing written".
std::map<std::string, std::string> Snapshot(const std::string& root)
{
    std::map<std::string, std::string> out;
    std::error_code ec;
    for (const auto& e : fs::recursive_directory_iterator(root, ec))
        out[e.path().generic_string()] = e.is_directory() ? std::string("<dir>") : ReadAll(e.path().generic_string());
    return out;
}

Json::Value ParseFile(const std::string& path)
{
    Json::Value v;
    Json::Reader r;
    EXPECT_TRUE(r.parse(ReadAll(path), v)) << path;
    return v;
}

Json::Value FindRecord(const Json::Value& catalogue, const std::string& id)
{
    for (const Json::Value& rec : catalogue["assets"])
        if (rec["id"].asString() == id) return rec;
    return Json::Value();
}

bool AllAscii(const std::string& s)
{
    for (unsigned char c : s) if (c >= 0x80) return false;
    return true;
}

CatalogueRecordSpec WeatherSpec(const std::string& id)
{
    CatalogueRecordSpec s;
    s.id = MakeRecordId("cow.weather_params", id);
    s.type = "cow.weather_params";
    s.sourcePath = "Global/Weather/Packs/" + id + ".weather.json";
    return s;
}

std::string RecordText(const std::string& id, bool game)
{
    return std::string("        {\n            ") + (game ? "\"author\": \"game\",\n            " : "") + "\"id\": \"" + id +
           "\",\n            \"type\": \"cow.weather_params\"\n        }";
}

std::string CatalogueWith(const std::vector<std::string>& records)
{
    std::string t = "{\n    \"assets\": [\n";
    for (size_t i = 0; i < records.size(); ++i) t += records[i] + (i + 1 < records.size() ? ",\n" : "\n");
    return t + "    ]\n}\n";
}

// Catalogue whose Replace fails in the middle of the atomic write (disk full); Read/Stat/Remove are real.
struct DiskFullFs : ICatalogueFileSystem
{
    ICatalogueFileSystem& real = RealCatalogueFileSystem();
    bool Read(const std::string& p, std::string& t, CatalogueStamp& s) override { return real.Read(p, t, s); }
    CatalogueStamp Stat(const std::string& p) override { return real.Stat(p); }
    bool Replace(const std::string& p, const std::string& t, std::string& e) override
    {
        Draoi::HexWorld::SimRunner::AtomicWriteHooks hooks;
        hooks.failAfterBytes = [](size_t) { return true; };
        Draoi::HexWorld::SimRunner::AtomicWriteError err;
        if (!Draoi::HexWorld::SimRunner::AtomicWrite(p.c_str(), t.data(), t.size(), err, &hooks))
        {
            e = err.message.AsCStr();
            return false;
        }
        return true;
    }
    bool Remove(const std::string& p) override { return real.Remove(p); }
};

std::string MakeId(size_t n) { return std::string(n - 1, 'a') + "9"; }
}

// ---- ids of exactly 48 and 49 characters ----------------------------------------------------------------------------

TEST(TestSaveAsEdges, Id48CharsSucceedsThroughEveryCommand)
{
    SaveRig r("se_id48");
    const std::string id = MakeId(48);
    ASSERT_EQ(48u, id.size());
    r.f.weather.SetCapture(Doc(kWeatherEdited));
    r.f.start.SetCapture(Doc(kCells));

    ASSERT_TRUE(Ok(r.RunArgs("cow.world.pack.save_as", { "weather", id.c_str() })));
    ASSERT_TRUE(Ok(r.RunArgs("cow.world.terrain.bake", { id.c_str() })));
    ASSERT_TRUE(Ok(r.RunArgs("cow.world.startstate.save_as", { id.c_str() })));
    const Json::Value bundle = r.RunArgs("cow.world.bundle.save_as", { id.c_str() });
    ASSERT_TRUE(Ok(bundle)) << bundle["error"].asString();
    const Json::Value def = r.RunArgs("cow.world.bundle.set_default", { id.c_str() });
    ASSERT_TRUE(Ok(def)) << def["error"].asString();

    EXPECT_TRUE(fs::exists(r.Global(("Weather/Packs/" + id + ".weather.json").c_str())));
    EXPECT_TRUE(fs::exists(r.Global(("WorldGen/Baked/" + id + ".wld.json").c_str())));
    EXPECT_TRUE(fs::exists(r.Global(("Ecology/StartStates/" + id + ".ecostate.json").c_str())));
    EXPECT_TRUE(fs::exists(r.Global(("Worlds/" + id + ".cowworld").c_str())));
    EXPECT_NE(std::string::npos, ReadAll(r.tmp.Path("cow.diagame")).find(id));
    EXPECT_EQ(4u, r.events.saved.size());
    const Json::Value cat = ParseFile(CatalogueOf(r));
    EXPECT_EQ(4u, cat["assets"].size());
    for (const Json::Value& rec : cat["assets"]) EXPECT_NE(std::string::npos, rec["id"].asString().find(id)) << rec["id"].asString();
}

TEST(TestSaveAsEdges, Id49CharsIsRefusedByEveryCommandAndPreviewWithNothingWritten)
{
    SaveRig r("se_id49");
    const std::string id = MakeId(49);
    ASSERT_EQ(49u, id.size());
    r.f.weather.SetCapture(Doc(kWeatherEdited));
    r.f.start.SetCapture(Doc(kCells));
    const auto before = Snapshot(r.tmp.Path());

    const struct { const char* name; std::vector<const char*> args; } cases[] = {
        { "cow.world.pack.save_as", { "weather", id.c_str() } },
        { "cow.world.terrain.bake", { id.c_str() } },
        { "cow.world.startstate.save_as", { id.c_str() } },
        { "cow.world.bundle.save_as", { id.c_str() } },
        { "cow.world.bundle.set_default", { id.c_str() } },
    };
    for (const auto& c : cases)
    {
        Json::Value p(Json::objectValue);
        Json::Value a(Json::arrayValue);
        for (const char* s : c.args) a.append(s);
        p["args"] = a;
        const Json::Value res = r.Run(c.name, p);
        EXPECT_FALSE(Ok(res)) << c.name;
        EXPECT_FALSE(res["error"].asString().empty()) << c.name;
    }
    for (const char* what : { "bake", "startstate", "bundle" })
    {
        const Json::Value res = r.RunArgs("cow.world.save.preview", { what, id.c_str() });
        ASSERT_TRUE(Ok(res)) << what;
        // A bundle with an unsaved part reports that first; the id is refused either way.
        EXPECT_FALSE(res["data"]["blockedReason"].asString().empty()) << what;
        if (std::string(what) != "bundle")
            EXPECT_NE(std::string::npos, res["data"]["blockedReason"].asString().find("invalid id")) << what;
    }
    EXPECT_TRUE(r.events.saved.empty());
    EXPECT_EQ(before, Snapshot(r.tmp.Path()));
}

// ---- display names --------------------------------------------------------------------------------------------------

TEST(TestSaveAsEdges, DisplayNameWithQuotesBackslashAndEmojiRoundTrips)
{
    SaveRig r("se_name");
    r.f.weather.SetCapture(Doc(kWeatherEdited));
    const std::string name = std::string("He said \"hi\" \\ C:\\path\\n tab\t ") + "\xF0\x9F\x98\x80 caf\xC3\xA9";

    Json::Value p(Json::objectValue);
    p["kind"] = "weather";
    p["id"] = "named";
    p["displayName"] = name;
    ASSERT_TRUE(Ok(r.Run("cow.world.pack.save_as", p)));
    Json::Value b(Json::objectValue);
    b["id"] = "namedb";
    b["displayName"] = name;
    const Json::Value bundle = r.Run("cow.world.bundle.save_as", b);
    ASSERT_TRUE(Ok(bundle)) << bundle["error"].asString();

    const std::string text = ReadAll(CatalogueOf(r));
    EXPECT_TRUE(AllAscii(text)) << "catalogue is ensure_ascii";
    const Json::Value cat = ParseFile(CatalogueOf(r));
    EXPECT_EQ(name, FindRecord(cat, "cow.weather_params_named")["display_name"].asString());
    EXPECT_EQ(name, FindRecord(cat, "cow.world_bundle_namedb")["display_name"].asString());
    EXPECT_EQ(name, ParseFile(r.Global("Worlds/namedb.cowworld"))["displayName"].asString());

    CatalogueFile again;
    ASSERT_TRUE(again.Parse(text));
    EXPECT_EQ(text, again.Write()) << "re-serialising our own output is byte stable";
}

// ---- overwrite and shared ids ---------------------------------------------------------------------------------------

TEST(TestSaveAsEdges, OverwriteOfOwnRecordTwiceIsIdempotent)
{
    SaveRig r("se_idem");
    r.f.weather.SetCapture(Doc(kWeatherEdited));
    ASSERT_TRUE(Ok(r.RunArgs("cow.world.pack.save_as", { "weather", "same", "Same" })));
    const std::string assetPath = r.Global("Weather/Packs/same.weather.json");
    const std::string asset1 = ReadAll(assetPath);
    const std::string cat1 = ReadAll(CatalogueOf(r));

    ASSERT_TRUE(Ok(r.RunArgs("cow.world.pack.save_as", { "weather", "same", "Same", "overwrite" })));
    const std::string asset2 = ReadAll(assetPath);
    const std::string cat2 = ReadAll(CatalogueOf(r));
    ASSERT_TRUE(Ok(r.RunArgs("cow.world.pack.save_as", { "weather", "same", "Same", "overwrite" })));

    EXPECT_EQ(asset2, ReadAll(assetPath));
    EXPECT_EQ(cat2, ReadAll(CatalogueOf(r)));
    EXPECT_EQ(asset1, asset2);
    EXPECT_EQ(cat1, cat2);
    EXPECT_EQ(1u, ParseFile(CatalogueOf(r))["assets"].size());
    EXPECT_EQ(3u, r.events.saved.size());
}

TEST(TestSaveAsEdges, SavesOfDifferentKindsToTheSameIdKeepDistinctRecordsAndFiles)
{
    SaveRig r("se_same_id");
    r.f.weather.SetCapture(Doc(kWeatherEdited));
    r.f.ecology.SetCapture(Doc(kEcologyEdited));
    r.f.hydro.SetCapture(Doc(kHydroEdited));
    r.f.start.SetCapture(Doc(kCells));
    ASSERT_TRUE(Ok(r.RunArgs("cow.world.pack.save_as", { "weather", "same" })));
    ASSERT_TRUE(Ok(r.RunArgs("cow.world.pack.save_as", { "ecology", "same" })));
    ASSERT_TRUE(Ok(r.RunArgs("cow.world.pack.save_as", { "hydro", "same" })));
    ASSERT_TRUE(Ok(r.RunArgs("cow.world.terrain.bake", { "same" })));
    ASSERT_TRUE(Ok(r.RunArgs("cow.world.startstate.save_as", { "same" })));
    const Json::Value bundle = r.RunArgs("cow.world.bundle.save_as", { "same" });
    ASSERT_TRUE(Ok(bundle)) << bundle["error"].asString();

    const Json::Value cat = ParseFile(CatalogueOf(r));
    ASSERT_EQ(6u, cat["assets"].size());
    std::map<std::string, int> ids;
    std::map<std::string, int> paths;
    for (const Json::Value& rec : cat["assets"]) { ++ids[rec["id"].asString()]; ++paths[rec["source_path"].asString()]; }
    EXPECT_EQ(6u, ids.size());
    EXPECT_EQ(6u, paths.size());
    for (const auto& kv : paths) EXPECT_TRUE(fs::exists(r.tmp.Path(kv.first.c_str())) || fs::exists(r.tmp.Path(("Global/" + kv.first).c_str()))) << kv.first;
    EXPECT_EQ(6u, r.events.saved.size());
    const Json::Value rec = FindRecord(cat, "cow.world_bundle_same");
    EXPECT_GE(rec["references"].size(), 4u) << "terrain, weather, ecology, hydro, start state";
}

// ---- catalogue shapes -----------------------------------------------------------------------------------------------

namespace
{
// Preview and save of `pack weather` give the same non-empty refusal; nothing is written.
void ExpectRefusedIdentically(SaveRig& r, const char* id, bool overwrite, const char* mustContain)
{
    const auto before = Snapshot(r.tmp.Path());
    const SavePreviewResult p = r.preview->Preview("pack weather", id, overwrite);
    const SafeSaveResult s = r.packSaver->Save(PackKind::Weather, id, "", overwrite);
    EXPECT_FALSE(s.ok);
    EXPECT_NE(std::string::npos, s.error.find(mustContain)) << s.error;
    EXPECT_TRUE(p.blocked);
    EXPECT_EQ(s.error, p.blockedReason);
    EXPECT_EQ(before, Snapshot(r.tmp.Path()));
}
}

TEST(TestSaveAsEdges, DuplicateIdsInTheCatalogueAreRefusedWhicheverIsFirst)
{
    const std::string id = "cow.weather_params_dup";
    const std::vector<std::vector<std::string>> variants = {
        { RecordText(id, true), RecordText(id, true) },
        { RecordText(id, true), RecordText(id, false) },
        { RecordText(id, false), RecordText(id, true) },
    };
    int n = 0;
    for (const auto& records : variants)
    {
        SaveRig r((std::string("se_dup") + std::to_string(n++)).c_str());
        r.f.weather.SetCapture(Doc(kWeatherEdited));
        WriteAll(CatalogueOf(r), CatalogueWith(records));
        ExpectRefusedIdentically(r, "dup", true, "2 records");
        EXPECT_TRUE(r.events.saved.empty());
    }
}

TEST(TestSaveAsEdges, DuplicatesOfAnotherIdDoNotBlockASave)
{
    SaveRig r("se_dup_other");
    r.f.weather.SetCapture(Doc(kWeatherEdited));
    WriteAll(CatalogueOf(r), CatalogueWith({ RecordText("cow.weather_params_other", true), RecordText("cow.weather_params_other", true) }));
    ASSERT_TRUE(Ok(r.RunArgs("cow.world.pack.save_as", { "weather", "fresh" })));
    EXPECT_EQ(3u, ParseFile(CatalogueOf(r))["assets"].size());
}

TEST(TestSaveAsEdges, MalformedCatalogueShapesAreRefusedAndLeftUntouched)
{
    const char* shapes[] = {
        "{\"assets\": \"oops\"}\n",
        "{\"assets\": {\"a\": 1}}\n",
        "{\"assets\": null}\n",
        "{\"assets\": 5}\n",
        "[]\n",
        "[{\"assets\": []}]\n",
        "\"text\"\n",
        "42\n",
    };
    int n = 0;
    for (const char* shape : shapes)
    {
        SaveRig r((std::string("se_shape") + std::to_string(n++)).c_str());
        r.f.weather.SetCapture(Doc(kWeatherEdited));
        WriteAll(CatalogueOf(r), shape);
        const bool root = shape[0] != '{';
        ExpectRefusedIdentically(r, "mine", false, root ? "not an object" : "not an array");
        EXPECT_EQ(shape, ReadAll(CatalogueOf(r))) << shape;
        EXPECT_TRUE(r.events.saved.empty());
    }
}

TEST(TestSaveAsEdges, MissingCatalogueIsCreatedBySaveAndAssetsKeyIsAddedWhenAbsent)
{
    {
        SaveRig r("se_nocat");
        r.f.weather.SetCapture(Doc(kWeatherEdited));
        ASSERT_FALSE(fs::exists(CatalogueOf(r)));
        ASSERT_TRUE(Ok(r.RunArgs("cow.world.pack.save_as", { "weather", "mine" })));
        const std::string text = ReadAll(CatalogueOf(r));
        EXPECT_EQ(1u, ParseFile(CatalogueOf(r))["assets"].size());
        EXPECT_EQ('\n', text.back());
        EXPECT_EQ(std::string::npos, text.find('\r'));
    }
    {
        SaveRig r("se_noassetskey");
        r.f.weather.SetCapture(Doc(kWeatherEdited));
        WriteAll(CatalogueOf(r), "{\n    \"other\": 5\n}\n");
        ASSERT_TRUE(Ok(r.RunArgs("cow.world.pack.save_as", { "weather", "mine" })));
        const Json::Value cat = ParseFile(CatalogueOf(r));
        EXPECT_EQ(5, cat["other"].asInt());
        EXPECT_EQ(1u, cat["assets"].size());
    }
    {
        SaveRig r("se_emptyassets");
        r.f.weather.SetCapture(Doc(kWeatherEdited));
        WriteAll(CatalogueOf(r), "{\n    \"assets\": []\n}\n");
        ASSERT_TRUE(Ok(r.RunArgs("cow.world.pack.save_as", { "weather", "mine" })));
        EXPECT_EQ(1u, ParseFile(CatalogueOf(r))["assets"].size());
    }
}

TEST(TestSaveAsEdges, EmptyOrInvalidCatalogueFileIsRefusedAndLeftUntouched)
{
    const char* texts[] = { "", "   \n", "{\"assets\": [", "not json" };
    int n = 0;
    for (const char* text : texts)
    {
        SaveRig r((std::string("se_badcat") + std::to_string(n++)).c_str());
        r.f.weather.SetCapture(Doc(kWeatherEdited));
        WriteAll(CatalogueOf(r), text);
        ExpectRefusedIdentically(r, "mine", false, "is not valid");
        EXPECT_EQ(text, ReadAll(CatalogueOf(r)));
    }
}

TEST(TestSaveAsEdges, CatalogueEditRefusesAMissingCatalogueAndNeverCreatesIt)
{
    SaveRig r("se_edit_nocat");
    const WorldValidatedResult res = SetWorldValidated(r.tmp.SourceRoot(), "Global/WorldGen/Baked/x.wld.json", true);
    EXPECT_FALSE(res.ok);
    EXPECT_NE(std::string::npos, res.error.find("does not exist")) << res.error;
    EXPECT_FALSE(fs::exists(CatalogueOf(r)));
}

TEST(TestSaveAsEdges, CrlfCatalogueRoundTripsCrlf)
{
    SaveRig r("se_crlf");
    r.f.weather.SetCapture(Doc(kWeatherEdited));
    std::string lf = CatalogueWith({ RecordText("cow.weather_params_old", true) });
    std::string crlf;
    for (char c : lf) { if (c == '\n') crlf += '\r'; crlf += c; }
    WriteAll(CatalogueOf(r), crlf);

    ASSERT_TRUE(Ok(r.RunArgs("cow.world.pack.save_as", { "weather", "mine" })));
    const std::string out = ReadAll(CatalogueOf(r));
    for (size_t i = 0; i < out.size(); ++i)
        if (out[i] == '\n') ASSERT_TRUE(i > 0 && out[i - 1] == '\r') << "bare LF at " << i;
    EXPECT_EQ("\r\n", out.substr(out.size() - 2));
    const Json::Value cat = ParseFile(CatalogueOf(r));
    EXPECT_EQ(2u, cat["assets"].size());
    EXPECT_EQ("cow.weather_params_old", cat["assets"][0]["id"].asString());
}

// ---- crash leftovers and write failures -----------------------------------------------------------------------------

TEST(TestSaveAsEdges, StaleTmpFilesFromAnEarlierCrashDoNotBlockASave)
{
    SaveRig r("se_stale_tmp");
    r.f.weather.SetCapture(Doc(kWeatherEdited));
    const std::string asset = r.Global("Weather/Packs/mine.weather.json");
    WriteAll(asset + ".tmp", "half written garbage");
    WriteAll(CatalogueOf(r) + ".tmp", "half written catalogue");
    ASSERT_TRUE(Ok(r.RunArgs("cow.world.pack.save_as", { "weather", "mine" })));
    EXPECT_TRUE(fs::exists(asset));
    EXPECT_FALSE(fs::exists(asset + ".tmp"));
    EXPECT_FALSE(fs::exists(CatalogueOf(r) + ".tmp"));
    EXPECT_EQ(1u, ParseFile(CatalogueOf(r))["assets"].size());
    EXPECT_EQ(std::string::npos, ReadAll(asset).find("garbage"));
}

TEST(TestSaveAsEdges, TmpPathBlockedFailsCleanlyThenSucceedsOnceCleared)
{
    SaveRig r("se_tmp_blocked");
    r.f.weather.SetCapture(Doc(kWeatherEdited));
    const std::string asset = r.Global("Weather/Packs/mine.weather.json");
    fs::create_directories(asset + ".tmp");   // a directory where the temp file must go: cannot be opened
    const Json::Value res = r.RunArgs("cow.world.pack.save_as", { "weather", "mine" });
    ASSERT_FALSE(Ok(res));
    EXPECT_FALSE(res["error"].asString().empty());
    EXPECT_FALSE(fs::exists(asset));
    EXPECT_FALSE(fs::exists(CatalogueOf(r))) << "no catalogue record for a file that was not written";
    EXPECT_TRUE(r.events.saved.empty());

    fs::remove_all(asset + ".tmp");
    ASSERT_TRUE(Ok(r.RunArgs("cow.world.pack.save_as", { "weather", "mine" })));
    EXPECT_TRUE(fs::exists(asset));
}

TEST(TestSaveAsEdges, SourceFolderThatCannotBeCreatedIsAnErrorWithNothingLeft)
{
    SaveRig r("se_nofolder");
    r.f.weather.SetCapture(Doc(kWeatherEdited));
    WriteAll(r.Global("Weather"), "a file where the Weather folder should be");
    const auto before = Snapshot(r.tmp.Path());
    const Json::Value res = r.RunArgs("cow.world.pack.save_as", { "weather", "mine" });
    ASSERT_FALSE(Ok(res));
    EXPECT_NE(std::string::npos, res["error"].asString().find("cannot create folder")) << res["error"].asString();
    EXPECT_EQ(before, Snapshot(r.tmp.Path()));
    EXPECT_TRUE(r.events.saved.empty());
}

TEST(TestSaveAsEdges, ReadOnlyAssetFileIsNeverLostWhateverTheOutcome)
{
    SaveRig r("se_readonly_asset");
    r.f.weather.SetCapture(Doc(kWeatherEdited));
    ASSERT_TRUE(Ok(r.RunArgs("cow.world.pack.save_as", { "weather", "mine" })));
    const std::string asset = r.Global("Weather/Packs/mine.weather.json");
    const std::string old = ReadAll(asset);
    const std::string cat = ReadAll(CatalogueOf(r));
    fs::permissions(asset, fs::perms::owner_write, fs::perm_options::remove);

    r.f.weather.SetCapture(Doc("{\"format\":\"pack.w\",\"version\":1,\"basedOn\":\"abc\",\"gale\":77}"));
    const Json::Value res = r.RunArgs("cow.world.pack.save_as", { "weather", "mine", "overwrite" });
    fs::permissions(asset, fs::perms::owner_write, fs::perm_options::add);

    EXPECT_FALSE(fs::exists(asset + ".tmp"));
    if (Ok(res))
    {
        // The platform let the rename replace a read-only file: the new content must be complete.
        EXPECT_NE(old, ReadAll(asset));
        EXPECT_NE(std::string::npos, ReadAll(asset).find("77"));
    }
    else
    {
        EXPECT_FALSE(res["error"].asString().empty());
        EXPECT_EQ(old, ReadAll(asset));
        EXPECT_EQ(cat, ReadAll(CatalogueOf(r)));
    }
}

TEST(TestSaveAsEdges, ReadOnlyCatalogueRemovesTheNewAssetAndKeepsTheCatalogue)
{
    SaveRig r("se_readonly_cat");
    r.f.weather.SetCapture(Doc(kWeatherEdited));
    ASSERT_TRUE(Ok(r.RunArgs("cow.world.pack.save_as", { "weather", "first" })));
    const std::string cat = ReadAll(CatalogueOf(r));
    fs::permissions(CatalogueOf(r), fs::perms::owner_write, fs::perm_options::remove);

    const Json::Value res = r.RunArgs("cow.world.pack.save_as", { "weather", "second" });
    const bool replaced = Ok(res);
    fs::permissions(CatalogueOf(r), fs::perms::owner_write, fs::perm_options::add);

    EXPECT_FALSE(fs::exists(CatalogueOf(r) + ".tmp"));
    if (!replaced)
    {
        EXPECT_EQ(cat, ReadAll(CatalogueOf(r)));
        EXPECT_FALSE(fs::exists(r.Global("Weather/Packs/second.weather.json"))) << "new asset removed on catalogue failure";
    }
    else
    {
        EXPECT_EQ(2u, ParseFile(CatalogueOf(r))["assets"].size());
        EXPECT_TRUE(fs::exists(r.Global("Weather/Packs/second.weather.json")));
    }
}

TEST(TestSaveAsEdges, AssetWriteFailureMidWriteKeepsTheOldFileAndLeavesNoTmp)
{
    TempSourceBuilder tmp("se_asset_diskfull");
    const std::string asset = tmp.Path("Global/Weather/Packs/big.weather.json");
    WriteAll(asset, "old\n");
    Draoi::HexWorld::SimRunner::AtomicWriteHooks hooks;
    hooks.failAfterBytes = [](size_t written) { return written >= 4096; };   // second chunk fails
    SourceWriter writer(tmp.SourceRoot(), &hooks);
    const SaveResult overwrite = writer.Write("weather", "big", std::string(20000, 'x'), true, CatalogueOwnership::GameOwned);
    EXPECT_FALSE(overwrite.ok);
    EXPECT_FALSE(overwrite.error.empty());
    EXPECT_EQ("old\n", ReadAll(asset));
    EXPECT_FALSE(fs::exists(asset + ".tmp"));

    const SaveResult fresh = writer.Write("weather", "fresh", std::string(20000, 'x'), false, CatalogueOwnership::NoRecord);
    EXPECT_FALSE(fresh.ok);
    EXPECT_FALSE(fs::exists(tmp.Path("Global/Weather/Packs/fresh.weather.json")));
    EXPECT_FALSE(fs::exists(tmp.Path("Global/Weather/Packs/fresh.weather.json.tmp")));
}

TEST(TestSaveAsEdges, DiskFullAtTheCatalogueWriteRemovesANewAssetAndKeepsTheOldCatalogue)
{
    TempSourceBuilder tmp("se_cat_diskfull");
    const std::string catPath = CataloguePathFor(tmp.SourceRoot());
    const std::string oldCatalogue = CatalogueWith({ RecordText("cow.weather_params_keep", true) });
    WriteAll(catPath, oldCatalogue);
    const std::string asset = tmp.Path("Global/Weather/Packs/lush.weather.json");
    DiskFullFs fsys;

    const SafeSaveResult fresh = SafeSave(tmp.SourceRoot(), "weather", "lush", "{}\n", WeatherSpec("lush"), false, fsys);
    EXPECT_FALSE(fresh.ok);
    EXPECT_FALSE(fresh.error.empty());
    EXPECT_FALSE(fs::exists(asset)) << "new file removed";
    EXPECT_EQ(oldCatalogue, ReadAll(catPath));
    EXPECT_FALSE(fs::exists(catPath + ".tmp"));

    ASSERT_TRUE(SafeSave(tmp.SourceRoot(), "weather", "lush", "old\n", WeatherSpec("lush"), false).ok);
    const std::string withRecord = ReadAll(catPath);
    const SafeSaveResult over = SafeSave(tmp.SourceRoot(), "weather", "lush", "new\n", WeatherSpec("lush"), true, fsys);
    EXPECT_FALSE(over.ok);
    EXPECT_NE(std::string::npos, over.error.find("record was not updated")) << over.error;
    EXPECT_EQ("old\n", ReadAll(asset)) << "an overwritten asset keeps its old content, the Error says the record was not updated";
    EXPECT_EQ(withRecord, ReadAll(catPath));
    EXPECT_FALSE(fs::exists(catPath + ".tmp"));
}

// ---- bundle saved after a partial load ------------------------------------------------------------------------------

TEST(TestSaveAsEdges, BundleSavedAfterAPartialLoadSavesTheAppliedPartsOnly)
{
    SaveRig r("se_partial");
    r.f.start.RefuseApply("no state");
    ASSERT_TRUE(Ok(r.RunArgs("cow.world.bundle.load", { "isle" })));
    r.sync->Update();
    RunToEnd(*r.loader, r.f);
    r.sync->Update();
    ASSERT_EQ(BundleLoadState::Partial, r.loader->State());
    EXPECT_EQ("partial", r.Status()["loadState"].asString());

    const Json::Value res = r.RunArgs("cow.world.bundle.save_as", { "mine" });
    ASSERT_TRUE(Ok(res)) << res["error"].asString();
    const Json::Value saved = ParseFile(r.Global("Worlds/mine.cowworld"));
    EXPECT_TRUE(saved.isMember("weather"));
    EXPECT_FALSE(saved.isMember("startState")) << "the start state that was not applied is not saved";
    const Json::Value rec = FindRecord(ParseFile(CatalogueOf(r)), "cow.world_bundle_mine");
    for (const Json::Value& ref : rec["references"])
        EXPECT_EQ(std::string::npos, ref["target"].asString().find("ecology_start")) << ref["target"].asString();
}

// ---- preview text equals the save text for every refusal class -------------------------------------------------------

namespace
{
const char* KindOf(const std::string& what)
{
    if (what == "pack weather") return "weather";
    if (what == "pack ecology") return "ecology";
    if (what == "pack hydro") return "hydro";
    return what == "bake" ? "bake" : what == "startstate" ? "startstate" : "bundle";
}

std::string SaveError(SaveRig& r, const std::string& what, const std::string& id, bool overwrite)
{
    if (what == "pack weather") return r.packSaver->Save(PackKind::Weather, id, "", overwrite).error;
    if (what == "pack ecology") return r.packSaver->Save(PackKind::Ecology, id, "", overwrite).error;
    if (what == "pack hydro") return r.packSaver->Save(PackKind::Hydro, id, "", overwrite).error;
    if (what == "bake") return r.terrainSaver->Bake(id, overwrite).error;
    if (what == "startstate") return r.startSaver->Save(id, overwrite).error;
    return r.bundleSaver->Save(id, "", overwrite).error;
}

void BaseState(SaveRig& r, const std::string& what)
{
    if (what.rfind("pack", 0) == 0)
    {
        r.f.weather.SetCapture(Doc(kWeatherEdited));
        r.f.ecology.SetCapture(Doc(kEcologyEdited));
        r.f.hydro.SetCapture(Doc(kHydroEdited));
    }
    else if (what == "startstate") r.f.start.SetCapture(Doc(kCells));
}

struct RefusalClass
{
    const char* name;
    const char* only;        // "" = every kind, else a single `what`
    bool withSource;
    bool overwrite;
    const char* id;
    void (*setup)(SaveRig&, const std::string& what, const std::string& path);
};

void None(SaveRig&, const std::string&, const std::string&) {}
void FileExists(SaveRig&, const std::string&, const std::string& path) { WriteAll(path, "{}"); }
void HandAuthored(SaveRig& r, const std::string& what, const std::string& path)
{
    (void)path;
    const std::string kind = KindOf(what);
    const char* format = kind == "weather" ? "cow.weather_params" : kind == "ecology" ? "cow.ecology_params" : kind == "hydro" ? "cow.hydro_params"
                       : kind == "bake" ? "cow.world" : kind == "startstate" ? "cow.ecology_start" : "cow.world_bundle";
    WriteAll(CatalogueOf(r), CatalogueWith({ std::string("        {\n            \"id\": \"") + format + "_mine\",\n            \"type\": \"t\"\n        }" }));
}
void DuplicateRecords(SaveRig& r, const std::string& what, const std::string& path)
{
    const std::string kind = KindOf(what);
    const char* format = kind == "weather" ? "cow.weather_params" : kind == "ecology" ? "cow.ecology_params" : kind == "hydro" ? "cow.hydro_params"
                       : kind == "bake" ? "cow.world" : kind == "startstate" ? "cow.ecology_start" : "cow.world_bundle";
    (void)path;
    const std::string id = std::string(format) + "_mine";
    WriteAll(CatalogueOf(r), CatalogueWith({ RecordText(id, true), RecordText(id, true) }));
}
void InvalidCatalogue(SaveRig& r, const std::string&, const std::string&) { WriteAll(CatalogueOf(r), "{\"assets\": ["); }
void AssetsNotArray(SaveRig& r, const std::string&, const std::string&) { WriteAll(CatalogueOf(r), "{\"assets\": \"oops\"}\n"); }
void RootNotObject(SaveRig& r, const std::string&, const std::string&) { WriteAll(CatalogueOf(r), "[]\n"); }
void NoWorld(SaveRig& r, const std::string&, const std::string&) { r.baker.accepted = false; }
void NotBaked(SaveRig& r, const std::string&, const std::string&) { r.terrain.SetPreset("alpine", 1, WorldSize::Small); }
void NoCells(SaveRig& r, const std::string&, const std::string&) { r.f.start.SetCapture(Doc(kNoCells)); }
void EditedTerrain(SaveRig& r, const std::string&, const std::string&)
{
    r.terrain.SetPreset("alpine", 1, WorldSize::Small);
    r.terrain.MarkEdited();
}
void UnsavedWeather(SaveRig& r, const std::string&, const std::string&)
{
    r.f.files.Add("Global/Weather/Packs/a.weather.json", BundleLoaderFixture::Pack("pack.w"));
    r.f.weather.SetCapture(Doc(kWeatherPack));
    std::string err;
    EXPECT_TRUE(r.packs->Load(PackKind::Weather, "a", err)) << err;
    r.f.weather.SetCapture(Doc(kWeatherEdited));
}
void UnsavedStart(SaveRig& r, const std::string&, const std::string&) { r.f.start.SetCapture(Doc(kCells)); }
}

TEST(TestSaveAsEdges, PreviewEqualsSaveForEveryRefusalClassOfEveryKind)
{
    const std::string longId = MakeId(49);
    const RefusalClass classes[] = {
        { "bad id",                  "",           true,  false, "Bad Id",  &None },
        { "49 char id",              "",           true,  false, longId.c_str(), &None },
        { "path traversal id",       "",           true,  false, "../x",    &None },
        { "no source alias",         "",           false, false, "mine",    &None },
        { "file exists",             "",           true,  false, "mine",    &FileExists },
        { "hand-authored record",    "",           true,  true,  "mine",    &HandAuthored },
        { "duplicate records",       "",           true,  true,  "mine",    &DuplicateRecords },
        { "invalid catalogue",       "",           true,  false, "mine",    &InvalidCatalogue },
        { "assets not an array",     "",           true,  false, "mine",    &AssetsNotArray },
        { "root not an object",      "",           true,  false, "mine",    &RootNotObject },
        { "no accepted world",       "bake",       true,  false, "mine",    &NoWorld },
        { "terrain not baked",       "startstate", true,  false, "mine",    &NotBaked },
        { "no edited cells",         "startstate", true,  false, "mine",    &NoCells },
        { "edited unbaked terrain",  "bundle",     true,  false, "mine",    &EditedTerrain },
        { "unsaved weather part",    "bundle",     true,  false, "mine",    &UnsavedWeather },
        { "unsaved start state",     "bundle",     true,  false, "mine",    &UnsavedStart },
    };
    const char* whats[] = { "pack weather", "pack ecology", "pack hydro", "bake", "startstate", "bundle" };

    int rigs = 0;
    int compared = 0;
    for (const char* what : whats)
    {
        for (const RefusalClass& c : classes)
        {
            if (c.only[0] && std::string(c.only) != what) continue;
            const std::string label = std::string(what) + " / " + c.name;
            SaveRig r((std::string("se_prev") + std::to_string(rigs++)).c_str(), c.withSource);
            BaseState(r, what);
            std::string path;
            BuildSaveTargetPath(r.source, KindOf(what), c.id, path);
            c.setup(r, what, path);
            const auto before = Snapshot(r.tmp.Path());

            const SavePreviewResult p = r.preview->Preview(what, c.id, c.overwrite);
            const std::string err = SaveError(r, what, c.id, c.overwrite);
            ASSERT_FALSE(err.empty()) << label << ": the save was expected to refuse";
            EXPECT_TRUE(p.blocked) << label;
            EXPECT_EQ(err, p.blockedReason) << label;
            EXPECT_EQ(before, Snapshot(r.tmp.Path())) << label << ": a refusal writes nothing";
            ++compared;
        }
    }
    EXPECT_EQ(66, compared) << "6 kinds x 10 shared classes + 6 kind-specific";
}
