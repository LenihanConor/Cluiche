// A4 Smoothing (Feature 9) row 7c: InfluencePreview::Update(source, day, dayFraction, t) per frame, SetFadeInDays from the
// latched influence.preview_fade_days value, and the counting hook (ACs 22 and 24).
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/weather-smoothing.md
#include <gtest/gtest.h>

#include <DraoiHexWorldWeather/InfluencePreview.h>
#include <DraoiHexWorldWeather/Testing/InfluenceTestHelpers.h>
#include <DraoiHexWorldWeather/Testing/SmoothingTestStates.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>
#include <DraoiHexWorldWeather/WeatherParameters.h>

#include <limits>

namespace
{
    using namespace Draoi::HexWorld::Weather;
    namespace WT = Draoi::HexWorld::Weather::Testing;

    constexpr float kSnowThreshold = 0.3f;
    constexpr uint32_t kCells = 1000;

    bool BuildCatalogue(InfluenceKindCatalogue& out)
    {
        const Json::Value sidecar = WT::ParseJsonText(
            "{\"format\":\"dia.value_schema\",\"version\":1,\"for\":\"draoi.weather_influence_kinds\",\"entries\":["
            "{\"key\":\"kinds[].pressure\",\"min\":-0.5,\"max\":0.5,\"default\":0.0},"
            "{\"key\":\"kinds[].temperature\",\"min\":-0.5,\"max\":0.5,\"default\":0.0},"
            "{\"key\":\"kinds[].moisture\",\"min\":-0.5,\"max\":0.5,\"default\":0.0},"
            "{\"key\":\"kinds[].water\",\"min\":-1.0,\"max\":1.0,\"default\":0.0},"
            "{\"key\":\"kinds[].preview.cloud_add\",\"min\":-1.0,\"max\":1.0,\"default\":0.0},"
            "{\"key\":\"kinds[].preview.precip_add\",\"min\":-1.0,\"max\":1.0,\"default\":0.0},"
            "{\"key\":\"kinds[].preview.cloud_scale\",\"min\":0.0,\"max\":4.0,\"default\":0.0},"
            "{\"key\":\"kinds[].preview.temp_add\",\"min\":-1.0,\"max\":1.0,\"default\":0.0}]}");
        const Json::Value data = WT::ParseJsonText(
            "{\"format\":\"draoi.weather_influence_kinds\",\"version\":1,\"kinds\":["
            "{\"id\":\"storm\",\"name\":\"Storm\",\"mode\":\"impulse\",\"preview.cloud_add\":0.5,\"preview.precip_add\":0.3}]}");
        InfluenceKindError err;
        return out.Load(data, sidecar, "fixture", err);
    }

    class CountingSource : public WT::FakeInfluenceSource
    {
    public:
        uint32_t GetCount() const override { ++counts; return WT::FakeInfluenceSource::GetCount(); }
        InfluencePreviewInfo Get(uint32_t index) const override { ++gets; return WT::FakeInfluenceSource::Get(index); }
        InfluencePreviewInfo GetHeader(uint32_t index) const override { ++headers; return WT::FakeInfluenceSource::Get(index); }
        mutable uint32_t counts = 0, gets = 0, headers = 0;
    };

    struct Rig
    {
        Rig()
            : prev(WT::MakeSmoothFields(kCells, Cell()))
            , curr(WT::MakeSmoothFields(kCells, Cell()))
        {
            smoothed.BindFields(prev, curr, kSnowThreshold, 0);
            EXPECT_TRUE(BuildCatalogue(catalogue));
            preview.Reset(kCells);
            preview.SetCatalogue(&catalogue);
        }
        static WT::SmoothCell Cell() { WT::SmoothCell c; c.cloudCover = 0.2f; c.temperature = 0.5f; return c; }
        float Cloud(uint32_t cell, float t = 0.0f) const { return preview.SampleWithPreview(smoothed, cell, t).cloudCover; }

        WeatherFields prev, curr;
        SmoothedWeather smoothed;
        InfluenceKindCatalogue catalogue;
        CountingSource source;
        InfluencePreview preview;
    };

    // A pending storm requested on day 10 with weight 1 on cell 2 and 0.5 on cell 3.
    void AddPendingStorm(Rig& r) { r.source.Add("storm", 1, 10, kNotLanded, { {2, 1.0f}, {3, 0.5f} }); }
}

// ---- Update -------------------------------------------------------------------------------------------------------

TEST(InfluencePreviewUpdate, ComposesTheFractionalDayFromDayAndDayFraction)
{
    Rig r;
    AddPendingStorm(r);
    r.preview.SetFadeInDays(1.0f);
    r.preview.Update(r.source, 10, 0.5f, 0.0f);   // 0.5 day into a 1 day fade: half strength
    EXPECT_FLOAT_EQ(r.Cloud(2), 0.2f + 0.5f * 0.5f);
    r.preview.Update(r.source, 10, 0.0f, 0.0f);
    EXPECT_FLOAT_EQ(r.Cloud(2), 0.2f);            // at the request instant: zero
}

TEST(InfluencePreviewUpdate, MatchesRebuildAtTheSameFractionalDay)
{
    Rig a;
    Rig b;
    AddPendingStorm(a);
    AddPendingStorm(b);
    a.preview.SetFadeInDays(2.0f);
    a.preview.Update(a.source, 10, 0.75f, 0.0f);
    b.preview.Rebuild(b.source, b.catalogue, 10.75, 0.0f, 2.0f);
    for (uint32_t c = 0; c < 6; ++c) { EXPECT_EQ(a.Cloud(c), b.Cloud(c)); }
}

// ---- AC 24: pending fade ------------------------------------------------------------------------------------------

TEST(InfluencePreviewFade, DefaultFadeIsOneDay)
{
    InfluencePreview preview;
    EXPECT_FLOAT_EQ(preview.GetFadeInDays(), 1.0f);
}

TEST(InfluencePreviewFade, RisesZeroToOneOverTheFadeAtTheRangeEndsAndTheDefault)
{
    const float fades[3] = { 0.25f, 1.0f, 3.0f };
    for (float fade : fades)
    {
        Rig r;
        AddPendingStorm(r);
        WeatherParameters p = WT::MakeTestParams();
        p.influencePreviewFadeDays = fade;                    // the latched snapshot member
        r.preview.SetFadeInDays(p.influencePreviewFadeDays);
        EXPECT_FLOAT_EQ(r.preview.GetFadeInDays(), fade);
        r.preview.Update(r.source, 10, 0.0f, 0.0f);
        EXPECT_FLOAT_EQ(r.Cloud(2), 0.2f) << fade;
        const double half = 0.5 * fade;                        // halfway through the fade
        r.preview.Update(r.source, 10 + static_cast<uint64_t>(half), static_cast<float>(half - static_cast<uint64_t>(half)), 0.0f);
        EXPECT_NEAR(r.Cloud(2), 0.2f + 0.25f, 1e-5f) << fade;
        const double end = static_cast<double>(fade);
        r.preview.Update(r.source, 10 + static_cast<uint64_t>(end), static_cast<float>(end - static_cast<uint64_t>(end)), 0.0f);
        EXPECT_FLOAT_EQ(r.Cloud(2), 0.7f) << fade;             // full at the end
        r.preview.Update(r.source, 40, 0.9f, 0.0f);
        EXPECT_FLOAT_EQ(r.Cloud(2), 0.7f) << fade;             // then holds
    }
}

TEST(InfluencePreviewFade, ADivisorOfZeroOrBelowIsClampedAboveZero)
{
    const float bad[3] = { 0.0f, -2.0f, std::numeric_limits<float>::quiet_NaN() };
    for (float v : bad)
    {
        Rig r;
        AddPendingStorm(r);
        r.preview.SetFadeInDays(v);
        EXPECT_GT(r.preview.GetFadeInDays(), 0.0f);
        r.preview.Update(r.source, 10, 0.0f, 0.0f);
        const float atRequest = r.Cloud(2);
        EXPECT_TRUE(atRequest == atRequest);                   // not NaN
        EXPECT_FLOAT_EQ(atRequest, 0.2f);
        r.preview.Update(r.source, 11, 0.0f, 0.0f);
        EXPECT_FLOAT_EQ(r.Cloud(2), 0.7f);
    }
}

// ---- AC 22: counting hook -----------------------------------------------------------------------------------------

TEST(InfluencePreviewCost, NoActivePreviewDoesNoWorkAndReadsNoWeights)
{
    Rig r;
    r.preview.Update(r.source, 10, 0.5f, 0.0f);
    r.preview.Update(r.source, 10, 0.6f, 0.0f);
    EXPECT_EQ(r.preview.GetLastUpdateWorkCount(), 0u);
    EXPECT_EQ(r.preview.GetActiveCount(), 0u);
    EXPECT_EQ(r.source.gets, 0u);
    EXPECT_EQ(r.source.headers, 0u);
}

TEST(InfluencePreviewCost, WorkIsProportionalToTheTouchedCellsNotTheGrid)
{
    Rig r;
    AddPendingStorm(r);
    r.preview.Update(r.source, 10, 0.2f, 0.0f);
    EXPECT_EQ(r.preview.GetTouchedCount(), 2u);
    r.preview.Update(r.source, 10, 0.4f, 0.0f);
    EXPECT_EQ(r.preview.GetLastUpdateWorkCount(), 2u);   // 2 touched cells of 1000, steady state
    EXPECT_LT(r.preview.GetLastUpdateWorkCount(), kCells / 100);
}

TEST(InfluencePreviewCost, UpdateTwiceInAFrameDoesTheWorkPerCall)
{
    Rig r;
    AddPendingStorm(r);
    r.preview.Update(r.source, 10, 0.2f, 0.0f);
    r.preview.Update(r.source, 10, 0.2f, 0.0f);
    EXPECT_EQ(r.preview.GetLastUpdateWorkCount(), 2u);
    r.preview.Update(r.source, 10, 0.2f, 0.0f);
    EXPECT_EQ(r.preview.GetLastUpdateWorkCount(), 2u);
    EXPECT_EQ(r.source.headers, 3u);                       // each call probed the source
    EXPECT_EQ(r.source.gets, 1u);                          // the weight list was read once, for the new id
}

TEST(InfluencePreviewCost, RemovingTheInfluenceClearsOnlyItsCells)
{
    Rig r;
    AddPendingStorm(r);
    r.preview.Update(r.source, 10, 0.5f, 0.0f);
    r.source.RemoveAll();
    r.preview.Update(r.source, 10, 0.6f, 0.0f);
    EXPECT_EQ(r.preview.GetLastUpdateWorkCount(), 2u);
    EXPECT_EQ(r.preview.GetTouchedCount(), 0u);
    r.preview.Update(r.source, 10, 0.7f, 0.0f);
    EXPECT_EQ(r.preview.GetLastUpdateWorkCount(), 0u);
}
