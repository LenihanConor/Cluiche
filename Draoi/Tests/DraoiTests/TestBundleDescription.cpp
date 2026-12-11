#include <gtest/gtest.h>
#include <DraoiHexWorldAssetBundle/BundleDescription.h>

using namespace Draoi::HexWorld::AssetBundle;

namespace
{
    Json::Value Pack(const char* basedOn = "abc")
    {
        Json::Value v(Json::objectValue);
        v["format"] = "weather.params";
        v["version"] = 1;
        v["basedOn"] = basedOn;
        return v;
    }

    PartInput Part(const char* name, const char* path = "Global/Weather/w.json")
    {
        PartInput p;
        p.name = name;
        p.path = path;
        p.applied = true;
        p.pack = Pack();
        p.live = Pack();
        p.defaults = Json::Value(Json::objectValue);
        return p;
    }

    const OverrideRow* Find(const BundleDescription& d, const char* key)
    {
        for (const OverrideRow& r : d.overrides) if (r.key == key) return &r;
        return nullptr;
    }
}

TEST(BundleDescription, EmptyBundleHasNoPartsRowsOrStale)
{
    const BundleDescription d = BuildBundleDescription(DescriptionInput());
    EXPECT_TRUE(d.bundleId.empty());
    EXPECT_TRUE(d.parts.empty());
    EXPECT_TRUE(d.overrides.empty());
    EXPECT_FALSE(d.stale);
    EXPECT_EQ(1u, DescriptionPageCount(d));
    Json::Value page;
    ASSERT_TRUE(DescriptionPageToJson(d, 0, page));
    EXPECT_EQ(0u, page["rows"].size());
    EXPECT_EQ(1u, page["pageCount"].asUInt());
    EXPECT_FALSE(DescriptionPageToJson(d, 1, page));
}

TEST(BundleDescription, PartStatesFollowPathAppliedAndDropped)
{
    DescriptionInput in;
    in.bundleId = "b";
    PartInput applied = Part("weather");
    PartInput skipped = Part("ecology");
    skipped.applied = false;
    PartInput absent = Part("hydro", "");
    PartInput dropped = Part("startState", "s.json");
    dropped.dropped = true;
    in.parts = { applied, skipped, absent, dropped };
    const BundleDescription d = BuildBundleDescription(in);
    ASSERT_EQ(4u, d.parts.size());
    EXPECT_EQ(PartState::Applied, d.parts[0].state);
    EXPECT_EQ(PartState::Skipped, d.parts[1].state);
    EXPECT_EQ(PartState::Absent, d.parts[2].state);
    EXPECT_EQ(PartState::Dropped, d.parts[3].state);
    EXPECT_STREQ("dropped", PartStateName(PartState::Dropped));
    EXPECT_EQ("b", d.bundleId);
}

TEST(BundleDescription, StaleFlagAndReasonRollUp)
{
    DescriptionInput in;
    PartInput a = Part("weather");
    PartInput b = Part("ecology");
    b.stale = true;
    b.staleReason = "sidecar changed";
    in.parts = { a, b };
    const BundleDescription d = BuildBundleDescription(in);
    EXPECT_TRUE(d.stale);
    EXPECT_EQ("ecology: sidecar changed", d.staleReason);
    EXPECT_FALSE(d.parts[0].stale);
    EXPECT_TRUE(d.parts[1].stale);
    EXPECT_EQ("sidecar changed", d.parts[1].staleReason);
}

TEST(BundleDescription, StaleWithoutReasonGetsDefaultText)
{
    DescriptionInput in;
    PartInput a = Part("weather");
    a.stale = true;
    in.parts = { a };
    const BundleDescription d = BuildBundleDescription(in);
    EXPECT_FALSE(d.parts[0].staleReason.empty());
}

TEST(BundleDescription, OverrideRowCarriesDefaultAndOverride)
{
    PartInput p = Part("weather");
    p.pack["wind.speed"] = 5.0;
    p.live["wind.speed"] = 5.0;
    p.defaults["wind.speed"] = 2.0;
    const std::vector<OverrideRow> rows = BuildOverrideRows(p);
    ASSERT_EQ(1u, rows.size());
    EXPECT_EQ("weather", rows[0].part);
    EXPECT_EQ("wind.speed", rows[0].key);
    EXPECT_DOUBLE_EQ(2.0, rows[0].defaultValue.asDouble());
    EXPECT_DOUBLE_EQ(5.0, rows[0].overrideValue.asDouble());
    EXPECT_FALSE(rows[0].clamped);
    EXPECT_FALSE(rows[0].dropped);
    EXPECT_FALSE(rows[0].stale);
}

TEST(BundleDescription, EnvelopeKeysAreNeverRows)
{
    PartInput p = Part("weather");
    EXPECT_TRUE(BuildOverrideRows(p).empty());
}

TEST(BundleDescription, ClampedWhenLiveDiffersFromPack)
{
    PartInput p = Part("weather");
    p.pack["rain"] = 9.0;
    p.live["rain"] = 1.0;
    p.defaults["rain"] = 0.5;
    const std::vector<OverrideRow> rows = BuildOverrideRows(p);
    ASSERT_EQ(1u, rows.size());
    EXPECT_TRUE(rows[0].clamped);
    EXPECT_FALSE(rows[0].dropped);
    EXPECT_DOUBLE_EQ(1.0, rows[0].overrideValue.asDouble());
}

TEST(BundleDescription, IntAndRealOfSameValueAreNotClamped)
{
    PartInput p = Part("weather");
    p.pack["n"] = 3;
    p.live["n"] = 3.0;
    p.defaults["n"] = 1;
    EXPECT_FALSE(BuildOverrideRows(p)[0].clamped);
}

TEST(BundleDescription, DroppedWhenPackKeyIsNotInForceAndNotDefault)
{
    PartInput p = Part("weather");
    p.pack["bogus.key"] = 4.0;           // unknown to the sidecar: no default, not live
    p.pack["wind"] = 7.0;                // known, but the load reverted it
    p.defaults["wind"] = 2.0;
    const std::vector<OverrideRow> rows = BuildOverrideRows(p);
    ASSERT_EQ(2u, rows.size());
    for (const OverrideRow& r : rows)
    {
        EXPECT_TRUE(r.dropped) << r.key;
        EXPECT_FALSE(r.clamped) << r.key;
    }
    EXPECT_TRUE(rows[0].defaultValue.isNull());   // bogus.key sorts first
    EXPECT_DOUBLE_EQ(7.0, rows[1].overrideValue.asDouble());
}

TEST(BundleDescription, PackKeyEqualToDefaultIsNotARow)
{
    PartInput p = Part("weather");
    p.pack["wind"] = 2.0;
    p.defaults["wind"] = 2.0;
    EXPECT_TRUE(BuildOverrideRows(p).empty());
}

TEST(BundleDescription, WithoutDefaultsMissingPackKeysAreNotReported)
{
    PartInput p = Part("weather");
    p.defaults = Json::Value();
    p.pack["wind"] = 7.0;
    EXPECT_TRUE(BuildOverrideRows(p).empty());
    p.live["rain"] = 1.0;                // live edits still show, with an unknown default
    const std::vector<OverrideRow> rows = BuildOverrideRows(p);
    ASSERT_EQ(1u, rows.size());
    EXPECT_TRUE(rows[0].defaultValue.isNull());
}

TEST(BundleDescription, LiveOnlyEditIsAnOverrideWithNoFlags)
{
    PartInput p = Part("weather");
    p.live["rain"] = 1.0;
    p.defaults["rain"] = 0.5;
    const OverrideRow r = BuildOverrideRows(p)[0];
    EXPECT_FALSE(r.clamped);
    EXPECT_FALSE(r.dropped);
}

TEST(BundleDescription, MapColumnsFlattenToDottedKeys)
{
    PartInput p = Part("ecology");
    p.live["species"]["wolf"]["count"] = 4;
    p.defaults["species"]["wolf"]["count"] = 2;
    const std::vector<OverrideRow> rows = BuildOverrideRows(p);
    ASSERT_EQ(1u, rows.size());
    EXPECT_EQ("species.wolf.count", rows[0].key);
}

TEST(BundleDescription, StaleMarksEveryRowOfThePart)
{
    DescriptionInput in;
    PartInput p = Part("weather");
    p.stale = true;
    p.live["rain"] = 1.0;
    p.live["wind"] = 3.0;
    p.defaults["rain"] = 0.0;
    p.defaults["wind"] = 0.0;
    in.parts = { p };
    const BundleDescription d = BuildBundleDescription(in);
    ASSERT_EQ(2u, d.overrides.size());
    EXPECT_TRUE(d.overrides[0].stale);
    EXPECT_TRUE(d.overrides[1].stale);
}

TEST(BundleDescription, AbsentPartContributesNoRows)
{
    DescriptionInput in;
    PartInput p = Part("hydro", "");
    p.live["x"] = 1.0;
    in.parts = { p };
    EXPECT_TRUE(BuildBundleDescription(in).overrides.empty());
}

TEST(BundleDescription, FromCheckedBundleMapsPathsAndFlags)
{
    CheckBundleResult c;
    c.spec.terrain.baked = "Global/Baked/a.json";
    c.spec.weather = "w.json";
    c.hasWeather = true;
    c.spec.startState = "s.json";
    c.hasStartState = true;
    c.startStateDropped = true;
    c.weatherJson = Pack();
    c.weatherJson["rain"] = 3.0;
    const DescriptionInput in = InputFromCheckedBundle("b1", c);
    EXPECT_EQ("b1", in.bundleId);
    EXPECT_EQ("baked:Global/Baked/a.json", in.terrainSource);
    ASSERT_EQ(4u, in.parts.size());
    EXPECT_EQ("weather", in.parts[0].name);
    EXPECT_TRUE(in.parts[0].applied);
    EXPECT_EQ(3.0, in.parts[0].pack["rain"].asDouble());
    EXPECT_TRUE(in.parts[3].dropped);
    EXPECT_FALSE(in.parts[3].applied);
    const BundleDescription d = BuildBundleDescription(in);
    EXPECT_EQ(PartState::Absent, d.parts[1].state);
    EXPECT_EQ(PartState::Dropped, d.parts[3].state);
}

TEST(BundleDescription, FromCheckedPresetTerrainSource)
{
    CheckBundleResult c;
    c.spec.terrain.isPreset = true;
    c.spec.terrain.preset = "hills";
    EXPECT_EQ("preset:hills", InputFromCheckedBundle("b", c).terrainSource);
}

namespace
{
    BundleDescription WithRows(size_t n)
    {
        BundleDescription d;
        d.bundleId = "b";
        for (size_t i = 0; i < n; ++i)
        {
            OverrideRow r;
            r.part = "weather";
            r.key = "k" + std::to_string(i);
            r.defaultValue = 0;
            r.overrideValue = static_cast<int>(i);
            d.overrides.push_back(r);
        }
        return d;
    }
}

TEST(BundleDescriptionPages, PageCountAtBoundaries)
{
    const size_t n = kDescribeRowsPerPage;
    EXPECT_EQ(1u, DescriptionPageCount(WithRows(0)));
    EXPECT_EQ(1u, DescriptionPageCount(WithRows(1)));
    EXPECT_EQ(1u, DescriptionPageCount(WithRows(n)));
    EXPECT_EQ(2u, DescriptionPageCount(WithRows(n + 1)));
    EXPECT_EQ(2u, DescriptionPageCount(WithRows(2 * n)));
    EXPECT_EQ(3u, DescriptionPageCount(WithRows(2 * n + 1)));
}

TEST(BundleDescriptionPages, RowsSplitWithoutLossOrOverlap)
{
    const size_t n = kDescribeRowsPerPage;
    const BundleDescription d = WithRows(2 * n + 3);
    size_t seen = 0;
    for (size_t p = 0; p < DescriptionPageCount(d); ++p)
    {
        Json::Value page;
        ASSERT_TRUE(DescriptionPageToJson(d, p, page));
        EXPECT_EQ(p, page["page"].asUInt());
        EXPECT_EQ(3u, page["pageCount"].asUInt());
        EXPECT_EQ(2 * n + 3, page["totalRows"].asUInt());
        for (const Json::Value& row : page["rows"])
        {
            EXPECT_EQ("k" + std::to_string(seen), row["key"].asString());
            ++seen;
        }
        EXPECT_EQ(p == 2 ? 3u : n, page["rows"].size());
    }
    EXPECT_EQ(2 * n + 3, seen);
}

TEST(BundleDescriptionPages, HeaderAndPartsOnlyOnFirstPage)
{
    const BundleDescription d = WithRows(kDescribeRowsPerPage + 1);
    Json::Value first, second;
    ASSERT_TRUE(DescriptionPageToJson(d, 0, first));
    ASSERT_TRUE(DescriptionPageToJson(d, 1, second));
    EXPECT_TRUE(first.isMember("parts"));
    EXPECT_EQ("b", first["bundle"].asString());
    EXPECT_FALSE(second.isMember("parts"));
    EXPECT_FALSE(second.isMember("bundle"));
}

TEST(BundleDescriptionPages, OutOfRangePageIsRefused)
{
    const BundleDescription d = WithRows(kDescribeRowsPerPage);
    Json::Value page;
    EXPECT_FALSE(DescriptionPageToJson(d, 1, page));
    EXPECT_TRUE(page.isNull());
    EXPECT_FALSE(DescriptionPageToJson(d, 999999, page));
}

TEST(BundleDescriptionPages, RowFlagsSurviveSerialisation)
{
    BundleDescription d;
    OverrideRow r;
    r.part = "weather"; r.key = "a"; r.clamped = true; r.dropped = true; r.stale = true;
    d.overrides.push_back(r);
    Json::Value page;
    ASSERT_TRUE(DescriptionPageToJson(d, 0, page));
    const Json::Value& row = page["rows"][0u];
    EXPECT_TRUE(row["clamped"].asBool());
    EXPECT_TRUE(row["dropped"].asBool());
    EXPECT_TRUE(row["stale"].asBool());
}

TEST(BundleDescriptionPages, WorstCasePageStaysUnderTheReplyCap)
{
    BundleDescription d;
    d.bundleId = std::string(64, 'b');
    d.terrainSource = std::string(256, 't');
    for (const char* name : { "weather", "ecology", "hydro", "startState" })
    {
        PartDescription p;
        p.name = name; p.path = std::string(256, 'p'); p.state = PartState::Applied;
        p.stale = true; p.staleReason = std::string(256, 'r');
        d.parts.push_back(p);
    }
    for (size_t i = 0; i < kDescribeRowsPerPage * 3; ++i)
    {
        OverrideRow r;
        r.part = "startState";
        r.key = std::string(128, 'k');
        r.defaultValue = std::string(256, 'd');
        r.overrideValue = std::string(256, 'o');
        r.clamped = r.dropped = r.stale = true;
        d.overrides.push_back(r);
    }
    for (size_t p = 0; p < DescriptionPageCount(d); ++p)
    {
        Json::Value page;
        ASSERT_TRUE(DescriptionPageToJson(d, p, page));
        Json::FastWriter w;
        EXPECT_LT(w.write(page).size(), 15u * 1024u) << "page " << p;
    }
}
