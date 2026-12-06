// A4 Smoothing (Feature 9) row 7b: the book-side influence preview source (weather-influence.md AC 51a) and the
// header probe that keeps Rebuild from copying the weight list on every call.
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/weather-smoothing.md (Influence preview)
#include <gtest/gtest.h>

#include <DraoiHexWorldWeather/InfluenceBookPreviewSource.h>
#include <DraoiHexWorldWeather/InfluencePreview.h>
#include <DraoiHexWorldWeather/Testing/InfluenceTestHelpers.h>
#include <DraoiHexWorldWeather/Testing/SmoothingTestStates.h>
#include <DraoiHexWorldWeather/WeatherInfluenceCodec.h>

#include <string>

namespace
{
    using namespace Draoi::HexWorld::Weather;
    namespace WT = Draoi::HexWorld::Weather::Testing;

    constexpr uint32_t kWidth = 40;
    constexpr uint32_t kHeight = 25;
    constexpr uint32_t kCells = kWidth * kHeight;

    struct Fx
    {
        InfluenceBook          book;
        InfluenceKindCatalogue catalogue;
        InfluenceRules         rules = WT::DefaultTestRules();
        InfluenceBookPreviewSource source;

        Fx() { EXPECT_TRUE(WT::BuildFixtureCatalogue(catalogue)); source.Bind(&book, kWidth, kHeight); }
        InfluenceId AddCircle(const char* kind, uint32_t centre, uint16_t radius, uint32_t day = 10)
        {
            const InfluenceResult r = book.Add(WT::MakeCircleDesc(kind, centre, radius, 0.5f, 4), day, rules, catalogue, kCells, true);
            EXPECT_TRUE(r.Ok());
            return r.id;
        }
    };

    InfluencePreviewInfo Find(const IInfluencePreviewSource& s, InfluenceId id)
    {
        for (uint32_t i = 0; i < s.GetCount(); ++i)
        {
            InfluencePreviewInfo info = s.Get(i);
            if (info.id == id) { return info; }
        }
        ADD_FAILURE() << "id not in source: " << id;
        return InfluencePreviewInfo();
    }

    // Counts Get calls (the weight-list copy) separately from header probes.
    class CountingSource : public WT::FakeInfluenceSource
    {
    public:
        InfluencePreviewInfo Get(uint32_t index) const override { ++gets; return WT::FakeInfluenceSource::Get(index); }
        InfluencePreviewInfo GetHeader(uint32_t index) const override
        {
            ++headers;
            return WT::FakeInfluenceSource::Get(index);
        }
        mutable uint32_t gets = 0, headers = 0;
    };
}

TEST(InfluenceBookPreviewSource, EmptyBookListsNothing)
{
    Fx f;
    EXPECT_EQ(f.source.GetCount(), 0u);
}

TEST(InfluenceBookPreviewSource, ListsKindIdRequestDayAndPendingLandedDay)
{
    Fx f;
    const InfluenceId a = f.AddCircle("storm", 5 * kWidth + 5, 2, 10);
    const InfluenceId b = f.AddCircle("warmer", 300, 3, 12);
    ASSERT_EQ(f.source.GetCount(), 2u);
    const InfluencePreviewInfo ia = Find(f.source, a);
    const InfluencePreviewInfo ib = Find(f.source, b);
    EXPECT_NE(a, b);
    EXPECT_EQ(ia.kindId, WT::KindId("storm"));
    EXPECT_EQ(ia.requestDay, 10u);
    EXPECT_EQ(ia.landedDay, kNotLanded);
    EXPECT_EQ(ib.kindId, WT::KindId("warmer"));
    EXPECT_EQ(ib.requestDay, 12u);
}

TEST(InfluenceBookPreviewSource, WeightsAreTheInfluenceWeightPerCellAndOnlyPositive)
{
    Fx f;
    const InfluenceDesc desc = WT::MakeCircleDesc("storm", 12 * kWidth + 20, 3, 0.5f, 4);
    const InfluenceId id = f.book.Add(desc, 10, f.rules, f.catalogue, kCells, true).id;
    const InfluencePreviewInfo info = Find(f.source, id);
    ASSERT_GT(info.weights.Size(), 0u);
    uint32_t expected = 0;
    for (uint32_t c = 0; c < kCells; ++c) { if (InfluenceWeight(desc, c, kWidth, kHeight) > 0.0f) { ++expected; } }
    EXPECT_EQ(info.weights.Size(), expected);
    for (uint32_t i = 0; i < info.weights.Size(); ++i)
    {
        const PreviewWeight& w = info.weights[i];
        EXPECT_EQ(w.weight, InfluenceWeight(desc, w.cell, kWidth, kHeight));
        EXPECT_GT(w.weight, 0.0f);
        if (i > 0) { EXPECT_GT(w.cell, info.weights[i - 1].cell); }
    }
}

TEST(InfluenceBookPreviewSource, LandedDayIsNotLandedUntilTheCommitThenThatCommitsDay)
{
    Fx f;
    const InfluenceId id = f.AddCircle("storm", 300, 2, 10);
    f.book.Latch();
    EXPECT_EQ(Find(f.source, id).landedDay, kNotLanded);   // in flight, not yet committed
    f.book.Age(77);
    EXPECT_EQ(Find(f.source, id).landedDay, 77u);
    f.book.Latch();
    f.book.Age(84);
    EXPECT_EQ(Find(f.source, id).landedDay, 77u);          // stamped once
}

TEST(InfluenceBookPreviewSource, SaveRoundTripDropsLandedDay)
{
    Fx f;
    const InfluenceId id = f.AddCircle("storm", 300, 2, 10);
    f.book.Latch();
    f.book.Age(77);
    ASSERT_EQ(Find(f.source, id).landedDay, 77u);

    Json::Value encoded;
    ASSERT_TRUE(EncodeInfluences(f.book, encoded));
    Json::StreamWriterBuilder wb;
    wb["indentation"] = "";
    const Json::Value parsed = WT::ParseJsonText(Json::writeString(wb, encoded));
    InfluenceBookState state;
    InfluenceCodecError err;
    ASSERT_TRUE(DecodeInfluences(parsed, kCells, f.rules, f.catalogue, state, err));
    InfluenceBook restored;
    ASSERT_TRUE(restored.Restore(state));
    InfluenceBookPreviewSource after(restored, kWidth, kHeight);
    ASSERT_EQ(after.GetCount(), 1u);
    const InfluencePreviewInfo info = after.Get(0);
    EXPECT_EQ(info.id, id);
    EXPECT_EQ(info.landedDay, kNotLanded);
    EXPECT_EQ(info.requestDay, 10u);
}

TEST(InfluenceBookPreviewSource, RemovedInfluenceLeavesTheListAndWeightsBuildOncePerId)
{
    Fx f;
    const InfluenceId a = f.AddCircle("storm", 300, 2);
    const InfluenceId b = f.AddCircle("warmer", 600, 2);
    Find(f.source, a);
    Find(f.source, b);
    Find(f.source, a);
    EXPECT_EQ(f.source.GetWeightBuildCount(), 2u);   // once per id, however often it is read
    ASSERT_TRUE(f.book.Remove(a));
    EXPECT_EQ(f.source.GetCount(), 1u);
    EXPECT_EQ(f.source.GetHeader(0).id, b);
    EXPECT_EQ(f.source.GetWeightBuildCount(), 2u);
}

TEST(InfluenceBookPreviewSource, HeaderCarriesTheFieldsWithoutTheWeightList)
{
    Fx f;
    const InfluenceId id = f.AddCircle("storm", 300, 2, 10);
    ASSERT_EQ(f.source.GetCount(), 1u);
    const InfluencePreviewInfo h = f.source.GetHeader(0);
    EXPECT_EQ(h.id, id);
    EXPECT_EQ(h.kindId, WT::KindId("storm"));
    EXPECT_EQ(h.requestDay, 10u);
    EXPECT_EQ(h.landedDay, kNotLanded);
    EXPECT_EQ(h.weights.Size(), 0u);
    EXPECT_EQ(f.source.GetWeightBuildCount(), 0u);   // a header probe builds no weights
}

TEST(InfluenceBookPreviewSource, HeaderDefaultsToGetForASourceWithoutAnOverride)
{
    WT::FakeInfluenceSource fake;
    fake.Add("storm", 4, 3, kNotLanded, { PreviewWeight{ 2, 0.5f } });
    const InfluencePreviewInfo h = fake.GetHeader(0);
    EXPECT_EQ(h.id, 4u);
    EXPECT_EQ(h.requestDay, 3u);
}

TEST(InfluenceBookPreviewSource, RebuildReadsTheWeightListOnlyForANewId)
{
    CountingSource src;
    InfluenceKindCatalogue catalogue;
    ASSERT_TRUE(WT::BuildFixtureCatalogue(catalogue));
    InfluencePreview preview;
    preview.Reset(16);
    src.Add("storm", 1, 5, kNotLanded, { PreviewWeight{ 2, 1.0f }, PreviewWeight{ 3, 0.5f } });
    preview.Rebuild(src, catalogue, 6.0, 0.0f, 1.0f);
    EXPECT_EQ(src.gets, 1u);
    preview.Rebuild(src, catalogue, 6.5, 0.0f, 1.0f);
    preview.Rebuild(src, catalogue, 7.0, 0.0f, 1.0f);
    EXPECT_EQ(src.gets, 1u);       // no further weight-list copies
    EXPECT_EQ(src.headers, 3u);    // one header probe per call
    EXPECT_EQ(preview.GetActiveCount(), 1u);
}

TEST(InfluenceBookPreviewSource, RebuildOverABookTouchesExactlyTheWeightedCells)
{
    Fx f;
    const InfluenceDesc desc = WT::MakeCircleDesc("storm", 12 * kWidth + 20, 3, 0.5f, 4);
    ASSERT_TRUE(f.book.Add(desc, 10, f.rules, f.catalogue, kCells, true).Ok());
    InfluencePreview preview;
    preview.Reset(kCells);
    preview.Rebuild(f.source, f.catalogue, 20.0, 0.0f, 1.0f);
    uint32_t expected = 0;
    for (uint32_t c = 0; c < kCells; ++c) { if (InfluenceWeight(desc, c, kWidth, kHeight) > 0.0f) { ++expected; } }
    EXPECT_EQ(preview.GetActiveCount(), 1u);
    EXPECT_EQ(preview.GetTouchedCount(), expected);
}
