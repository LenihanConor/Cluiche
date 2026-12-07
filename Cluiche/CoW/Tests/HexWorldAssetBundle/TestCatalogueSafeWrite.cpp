#include "pch.h"
#include <gtest/gtest.h>

#include <Modules/HexWorldAssetBundle/SaveCoordinator.h>
#include <Modules/HexWorldAssetBundle/Testing/TempSourceBuilder.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace CoW;

namespace
{
const char* kEmpty = "{\n    \"assets\": []\n}\n";
const char* kHand =
    "{\n    \"assets\": [\n        {\n            \"id\": \"cow.weather_params_lush\",\n"
    "            \"type\": \"cow.weather_params\"\n        }\n    ]\n}\n";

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

CatalogueRecordSpec Spec(const std::string& id)
{
    CatalogueRecordSpec s;
    s.id = MakeRecordId("cow.weather_params", id);
    s.type = "cow.weather_params";
    s.sourcePath = "Global/Weather/Packs/" + id + ".weather.json";
    return s;
}

// In-memory catalogue with scripted interference.
class FakeFs : public ICatalogueFileSystem
{
public:
    std::string catalogue = kEmpty;
    bool exists = true;
    std::int64_t modified = 1;
    int mutateOnNextStats = 0; // number of upcoming Stat calls that see a changed file
    bool failReplace = false;
    std::string assetToCheck;  // asset path that must exist when Replace runs
    bool assetExistedAtReplace = false;
    int reads = 0;
    int replaces = 0;
    std::vector<std::string> removed;

    bool Read(const std::string&, std::string& t, CatalogueStamp& s) override
    {
        ++reads;
        t = catalogue;
        s = Cur();
        return true;
    }
    CatalogueStamp Stat(const std::string&) override
    {
        if (mutateOnNextStats > 0)
        {
            --mutateOnNextStats;
            ++modified;
        }
        return Cur();
    }
    bool Replace(const std::string&, const std::string& text, std::string& err) override
    {
        ++replaces;
        assetExistedAtReplace = !assetToCheck.empty() && fs::exists(assetToCheck);
        if (failReplace) { err = "disk full"; return false; }
        catalogue = text;
        return true;
    }
    bool Remove(const std::string& p) override
    {
        removed.push_back(p);
        std::error_code ec;
        fs::remove(p, ec);
        return true;
    }

private:
    CatalogueStamp Cur() const { CatalogueStamp s; s.exists = exists; s.size = catalogue.size(); s.modified = modified; return s; }
};
}

TEST(TestCatalogueSafeWrite, CleanSaveWritesAssetThenCatalogue)
{
    CoW::Testing::TempSourceBuilder tmp("csw_clean");
    FakeFs fake;
    fake.assetToCheck = tmp.Path("Global/Weather/Packs/lush.weather.json");
    const SafeSaveResult r = SafeSave(tmp.SourceRoot(), "weather", "lush", "{}\n", Spec("lush"), false, fake);
    ASSERT_TRUE(r.ok) << r.error;
    EXPECT_EQ(r.retries, 0);
    EXPECT_TRUE(r.createdNew);
    EXPECT_FALSE(r.overwritten);
    EXPECT_TRUE(fake.assetExistedAtReplace); // asset first, catalogue second
    EXPECT_NE(fake.catalogue.find("cow.weather_params_lush"), std::string::npos);
    EXPECT_EQ(ReadAll(tmp.Path("Global/Weather/Packs/lush.weather.json")), "{}\n");
}

TEST(TestCatalogueSafeWrite, ReadsCatalogueFreshBeforeEveryWrite)
{
    CoW::Testing::TempSourceBuilder tmp("csw_fresh");
    FakeFs fake;
    ASSERT_TRUE(SafeSave(tmp.SourceRoot(), "weather", "lush", "{}\n", Spec("lush"), false, fake).ok);
    EXPECT_EQ(fake.reads, 2); // ownership check + read before the catalogue write
}

TEST(TestCatalogueSafeWrite, ChangedOnceRetriesAndSucceeds)
{
    CoW::Testing::TempSourceBuilder tmp("csw_once");
    FakeFs fake;
    fake.mutateOnNextStats = 1;
    const SafeSaveResult r = SafeSave(tmp.SourceRoot(), "weather", "lush", "{}\n", Spec("lush"), false, fake);
    ASSERT_TRUE(r.ok) << r.error;
    EXPECT_EQ(r.retries, 1);
    EXPECT_EQ(fake.replaces, 1);
    EXPECT_NE(fake.catalogue.find("cow.weather_params_lush"), std::string::npos);
}

TEST(TestCatalogueSafeWrite, ChangedTwiceFailsAndReplacesNothing)
{
    CoW::Testing::TempSourceBuilder tmp("csw_twice");
    FakeFs fake;
    fake.mutateOnNextStats = 2;
    const SafeSaveResult r = SafeSave(tmp.SourceRoot(), "weather", "lush", "{}\n", Spec("lush"), false, fake);
    EXPECT_FALSE(r.ok);
    EXPECT_EQ(r.error, "the catalogue changed while saving");
    EXPECT_EQ(r.retries, 1);
    EXPECT_EQ(fake.replaces, 0);
    EXPECT_EQ(fake.catalogue, kEmpty);
}

TEST(TestCatalogueSafeWrite, CatalogueFailureForNewFileRemovesAsset)
{
    CoW::Testing::TempSourceBuilder tmp("csw_failnew");
    FakeFs fake;
    fake.failReplace = true;
    const std::string asset = tmp.Path("Global/Weather/Packs/lush.weather.json");
    const SafeSaveResult r = SafeSave(tmp.SourceRoot(), "weather", "lush", "{}\n", Spec("lush"), false, fake);
    EXPECT_FALSE(r.ok);
    EXPECT_NE(r.error.find("disk full"), std::string::npos);
    EXPECT_FALSE(fs::exists(asset));
    EXPECT_EQ(fake.catalogue, kEmpty);
}

TEST(TestCatalogueSafeWrite, CatalogueFailureForOverwriteRestoresOldAssetAndSaysRecordNotUpdated)
{
    CoW::Testing::TempSourceBuilder tmp("csw_failover");
    const std::string asset = tmp.Path("Global/Weather/Packs/lush.weather.json");
    WriteAll(asset, "old\n");
    FakeFs fake;
    fake.failReplace = true;
    const SafeSaveResult r = SafeSave(tmp.SourceRoot(), "weather", "lush", "new\n", Spec("lush"), true, fake);
    EXPECT_FALSE(r.ok);
    EXPECT_TRUE(r.overwritten);
    EXPECT_NE(r.error.find("record was not updated"), std::string::npos);
    EXPECT_TRUE(fake.removed.empty());
    EXPECT_EQ(ReadAll(asset), "old\n");
}

TEST(TestCatalogueSafeWrite, HandAuthoredRecordRefusedNothingWritten)
{
    CoW::Testing::TempSourceBuilder tmp("csw_hand");
    FakeFs fake;
    fake.catalogue = kHand;
    const SafeSaveResult r = SafeSave(tmp.SourceRoot(), "weather", "lush", "{}\n", Spec("lush"), true, fake);
    EXPECT_FALSE(r.ok);
    EXPECT_NE(r.error.find("cow.weather_params_lush"), std::string::npos);
    EXPECT_FALSE(fs::exists(tmp.Path("Global/Weather/Packs/lush.weather.json")));
    EXPECT_EQ(fake.replaces, 0);
    EXPECT_EQ(fake.catalogue, kHand);
}

TEST(TestCatalogueSafeWrite, CataloguePathIsBesideGlobal)
{
    EXPECT_EQ(CataloguePathFor("C:/x/CoW/"), "C:/x/CoW/assets.catalogue.json");
}
