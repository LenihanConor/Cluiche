// A4 Smoothing (Feature 9) row 7a: influence preview core (strength, catalogue-driven looks, sparse storage, expiry, Clear).
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/weather-smoothing.md (ACs 25-30)
#include <gtest/gtest.h>

#include <DraoiHexWorldWeather/InfluencePreview.h>
#include <DraoiHexWorldWeather/Testing/InfluenceTestHelpers.h>
#include <DraoiHexWorldWeather/Testing/SmoothingTestStates.h>
#include <DraoiHexWorldWeather/WeatherSimulation.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string.h>
#include <string>
#include <type_traits>

namespace
{
    using namespace Draoi::HexWorld::Weather;
    namespace WT = Draoi::HexWorld::Weather::Testing;

    constexpr float kSnowThreshold = 0.3f;
    constexpr uint32_t kCells = 8;

    bool SameBits(float a, float b) { return memcmp(&a, &b, sizeof(float)) == 0; }
    bool SameSample(const SmoothedSample& a, const SmoothedSample& b)
    {
        return SameBits(a.temperature, b.temperature) && SameBits(a.cloudCover, b.cloudCover) &&
               SameBits(a.precipitationIntensity, b.precipitationIntensity) && SameBits(a.windDirection, b.windDirection) &&
               SameBits(a.windSpeed, b.windSpeed) && SameBits(a.snowPack, b.snowPack) &&
               SameBits(a.waterToGround, b.waterToGround) && a.precipitationType == b.precipitationType;
    }

    // Shipped five kinds' preview values plus a sixth fixture kind "heat_wave" (cloud +0.1, temperature +0.2).
    bool BuildPreviewCatalogue(InfluenceKindCatalogue& out)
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
            "{\"id\":\"storm\",\"name\":\"Storm\",\"mode\":\"impulse\",\"preview.cloud_add\":0.5,\"preview.precip_add\":0.3},"
            "{\"id\":\"warmer\",\"name\":\"Warmer\",\"mode\":\"sustained\",\"preview.temp_add\":0.05},"
            "{\"id\":\"cooler\",\"name\":\"Cooler\",\"mode\":\"sustained\",\"preview.temp_add\":-0.05},"
            "{\"id\":\"wetter\",\"name\":\"Wetter\",\"mode\":\"sustained\",\"preview.cloud_add\":0.25,\"preview.precip_add\":0.1},"
            "{\"id\":\"drier\",\"name\":\"Drier\",\"mode\":\"sustained\",\"preview.cloud_scale\":0.5},"
            "{\"id\":\"heat_wave\",\"name\":\"Heat wave\",\"mode\":\"sustained\",\"preview.cloud_add\":0.1,\"preview.temp_add\":0.2}]}");
        InfluenceKindError err;
        return out.Load(data, sidecar, "fixture", err);
    }

    class RecordingLog : public IPreviewLog
    {
    public:
        void Warning(const char* m) override { ++warnings; lastWarning = m; }
        void Info(const char* m) override { ++infos; lastInfo = m; }
        int warnings = 0, infos = 0;
        std::string lastWarning, lastInfo;
    };

    // 8 cells of a uniform state: cloud 0.2, precipitation 0, temperature 0.5, prev == curr so Sample ignores t.
    struct Rig
    {
        static WT::SmoothCell Cell(float cloud, float temperature)
        {
            WT::SmoothCell c; c.cloudCover = cloud; c.temperature = temperature;
            return c;
        }
        // WeatherFields is built in place (its assignment is not a safe copy).
        Rig(float cloud = 0.2f, float temperature = 0.5f)
            : prev(WT::MakeSmoothFields(kCells, Cell(cloud, temperature)))
            , curr(WT::MakeSmoothFields(kCells, Cell(cloud, temperature)))
        {
            smoothed.BindFields(prev, curr, kSnowThreshold, 0);
            EXPECT_TRUE(BuildPreviewCatalogue(catalogue));
            preview.Reset(kCells);
            preview.SetLog(&log);
        }
        // Pending influences requested on day 10, evaluated at 10 + 5 days with a 1 day fade: full strength.
        void Rebuild(double fractionalDay = 15.0, float t = 0.0f, float fade = 1.0f)
        {
            preview.Rebuild(source, catalogue, fractionalDay, t, fade);
        }
        SmoothedSample Read(uint32_t cell, float t = 0.0f) const { return preview.SampleWithPreview(smoothed, cell, t); }

        WeatherFields prev, curr;
        SmoothedWeather smoothed;
        InfluenceKindCatalogue catalogue;
        WT::FakeInfluenceSource source;
        RecordingLog log;
        InfluencePreview preview;
    };

    InfluencePreviewInfo MakeInfo(uint32_t requestDay, uint32_t landedDay)
    {
        InfluencePreviewInfo i;
        i.requestDay = requestDay; i.landedDay = landedDay;
        return i;
    }
}

// ---- AC 25: strength ---------------------------------------------------------------------------------------------

TEST(InfluencePreviewStrength, LandedIsOneMinusTWithExactEndpoints)
{
    const InfluencePreviewInfo landed = MakeInfo(3, 10);
    EXPECT_EQ(PreviewStrength(landed, 0.0f, 10.0, 1.0f), 1.0f);
    EXPECT_FLOAT_EQ(PreviewStrength(landed, 0.25f, 12.0, 1.0f), 0.75f);
    EXPECT_FLOAT_EQ(PreviewStrength(landed, 0.5f, 13.0, 1.0f), 0.5f);
    EXPECT_EQ(PreviewStrength(landed, 1.0f, 17.0, 1.0f), 0.0f);
    EXPECT_EQ(PreviewStrength(landed, 1.5f, 20.0, 1.0f), 0.0f);   // t past 1 stays exactly gone
    EXPECT_EQ(PreviewStrengthLanded(0.0f), 1.0f);
    EXPECT_EQ(PreviewStrengthLanded(0.75f), 0.25f);
}

TEST(InfluencePreviewStrength, PendingRisesOverTheFadeThenHolds)
{
    const InfluencePreviewInfo pending = MakeInfo(10, kNotLanded);
    EXPECT_EQ(PreviewStrength(pending, 0.0f, 10.0, 1.0f), 0.0f);
    EXPECT_FLOAT_EQ(PreviewStrength(pending, 0.0f, 10.5, 1.0f), 0.5f);
    EXPECT_FLOAT_EQ(PreviewStrength(pending, 0.0f, 10.5, 2.0f), 0.25f);
    EXPECT_EQ(PreviewStrength(pending, 0.0f, 11.0, 1.0f), 1.0f);
    EXPECT_EQ(PreviewStrength(pending, 0.0f, 40.0, 1.0f), 1.0f);
    EXPECT_EQ(PreviewStrength(pending, 0.0f, 9.0, 1.0f), 0.0f);   // before the request
}

TEST(InfluencePreviewStrength, ContinuousAcrossTheCommit)
{
    // Pending at full strength, then landed at t = 0: both are exactly 1.
    InfluencePreviewInfo info = MakeInfo(10, kNotLanded);
    const float before = PreviewStrength(info, 0.0f, 12.0, 1.0f);
    info.landedDay = 14;
    const float after = PreviewStrength(info, 0.0f, 14.0, 1.0f);
    EXPECT_EQ(before, 1.0f);
    EXPECT_EQ(after, 1.0f);
}

// ---- AC 26, 27: looks ----------------------------------------------------------------------------------------------

TEST(InfluencePreviewLooks, StormRaisesCloudAndPrecipitationOnlyInsideTheWeight)
{
    Rig r;
    r.source.Add("storm", 1, 10, kNotLanded, { {2, 0.5f}, {3, 1.0f} });
    r.Rebuild();
    EXPECT_FLOAT_EQ(r.Read(3).cloudCover, 0.7f);
    EXPECT_FLOAT_EQ(r.Read(3).precipitationIntensity, 0.3f);
    EXPECT_FLOAT_EQ(r.Read(2).cloudCover, 0.45f);
    EXPECT_FLOAT_EQ(r.Read(2).precipitationIntensity, 0.15f);
    EXPECT_FLOAT_EQ(r.Read(3).temperature, 0.5f);
    EXPECT_TRUE(SameSample(r.Read(0), r.smoothed.Sample(0, 0.0f)));
    EXPECT_TRUE(SameSample(r.Read(7), r.smoothed.Sample(7, 0.0f)));
}

TEST(InfluencePreviewLooks, PreviewScalesWithStrength)
{
    Rig r;
    r.source.Add("storm", 1, 10, kNotLanded, { {3, 1.0f} });
    r.Rebuild(10.5, 0.0f, 1.0f);   // pending, half faded in
    EXPECT_FLOAT_EQ(r.Read(3).cloudCover, 0.45f);
    r.source.Land(1, 12);
    r.Rebuild(12.0, 0.25f, 1.0f);  // landed, s = 0.75
    EXPECT_FLOAT_EQ(r.Read(3, 0.25f).cloudCover, 0.575f);
}

TEST(InfluencePreviewLooks, WetterAddsItsOwnCatalogueValues)
{
    Rig r;
    r.source.Add("wetter", 1, 10, kNotLanded, { {1, 1.0f} });
    r.Rebuild();
    EXPECT_FLOAT_EQ(r.Read(1).cloudCover, 0.45f);
    EXPECT_FLOAT_EQ(r.Read(1).precipitationIntensity, 0.1f);
}

TEST(InfluencePreviewLooks, DrierScalesCloudAndNeverGoesBelowZero)
{
    Rig r(0.6f);
    r.source.Add("drier", 1, 10, kNotLanded, { {1, 1.0f}, {2, 0.5f} });
    r.Rebuild();
    EXPECT_FLOAT_EQ(r.Read(1).cloudCover, 0.3f);
    EXPECT_FLOAT_EQ(r.Read(2).cloudCover, 0.45f);
    EXPECT_FLOAT_EQ(r.Read(1).precipitationIntensity, 0.0f);
    EXPECT_FLOAT_EQ(r.Read(1).temperature, 0.5f);

    Rig clear(0.0f);
    clear.source.Add("drier", 1, 10, kNotLanded, { {1, 1.0f} });
    clear.Rebuild();
    EXPECT_EQ(clear.Read(1).cloudCover, 0.0f);
}

TEST(InfluencePreviewLooks, WarmerAndCoolerChangeTemperatureOnly)
{
    Rig r;
    r.source.Add("warmer", 1, 10, kNotLanded, { {1, 1.0f} });
    r.source.Add("cooler", 2, 10, kNotLanded, { {2, 1.0f} });
    r.Rebuild();
    EXPECT_FLOAT_EQ(r.Read(1).temperature, 0.55f);
    EXPECT_FLOAT_EQ(r.Read(2).temperature, 0.45f);
    EXPECT_FLOAT_EQ(r.Read(1).cloudCover, 0.2f);
    EXPECT_FLOAT_EQ(r.Read(2).precipitationIntensity, 0.0f);
}

TEST(InfluencePreviewLooks, OverlappingInfluencesAddThenClamp)
{
    Rig r;
    r.source.Add("storm", 1, 10, kNotLanded, { {3, 1.0f} });
    r.source.Add("storm", 2, 10, kNotLanded, { {3, 1.0f}, {4, 0.5f} });
    r.source.Add("wetter", 3, 10, kNotLanded, { {4, 0.5f} });
    r.Rebuild();
    EXPECT_EQ(r.Read(3).cloudCover, 1.0f);                      // 0.2 + 0.5 + 0.5 clamps
    EXPECT_FLOAT_EQ(r.Read(3).precipitationIntensity, 0.6f);    // adds, inside range
    EXPECT_FLOAT_EQ(r.Read(4).cloudCover, 0.575f);              // 0.2 + 0.25 + 0.125
    EXPECT_FLOAT_EQ(r.Read(4).precipitationIntensity, 0.2f);    // 0.15 + 0.05
}

TEST(InfluencePreviewLooks, TemperatureClampsToTheFieldRange)
{
    Rig low(0.2f, 0.02f);
    low.source.Add("cooler", 1, 10, kNotLanded, { {1, 1.0f} });
    low.Rebuild();
    EXPECT_EQ(low.Read(1).temperature, 0.0f);

    Rig high(0.2f, 0.98f);
    high.source.Add("warmer", 1, 10, kNotLanded, { {1, 1.0f} });
    high.Rebuild();
    EXPECT_EQ(high.Read(1).temperature, 1.0f);
}

TEST(InfluencePreviewLooks, SixthFixtureKindPreviewsWithNoCodeChange)
{
    Rig r;
    r.source.Add("heat_wave", 1, 10, kNotLanded, { {5, 1.0f} });
    r.Rebuild();
    EXPECT_FLOAT_EQ(r.Read(5).cloudCover, 0.3f);
    EXPECT_FLOAT_EQ(r.Read(5).temperature, 0.7f);
    EXPECT_FLOAT_EQ(r.Read(5).precipitationIntensity, 0.0f);
    EXPECT_EQ(r.log.warnings, 0);
}

TEST(InfluencePreviewLooks, UnknownKindWarnsOnceAndChangesNothing)
{
    Rig r;
    r.source.Add("no_such_kind", 1, 10, kNotLanded, { {2, 1.0f} });
    r.Rebuild();
    r.Rebuild();
    r.Rebuild();
    EXPECT_EQ(r.log.warnings, 1);
    EXPECT_TRUE(SameSample(r.Read(2), r.smoothed.Sample(2, 0.0f)));
}

// ---- AC 30, storage and no-work paths ----------------------------------------------------------------------------

TEST(InfluencePreviewStorage, NoActiveInfluenceMeansSampleWithPreviewEqualsSampleBitForBit)
{
    Rig r;
    r.Rebuild();
    EXPECT_EQ(r.preview.GetActiveCount(), 0u);
    EXPECT_EQ(r.preview.GetLastUpdateWorkCount(), 0u);
    for (uint32_t c = 0; c < kCells; ++c) { EXPECT_TRUE(SameSample(r.Read(c, 0.4f), r.smoothed.Sample(c, 0.4f))); }
    r.Rebuild();
    EXPECT_EQ(r.preview.GetLastUpdateWorkCount(), 0u);
}

TEST(InfluencePreviewStorage, ReadWithoutRebuildOrResetIsAPassThrough)
{
    InfluencePreview fresh;
    WeatherFields f = WT::MakeSmoothFields(kCells);
    SmoothedWeather s;
    s.BindFields(f, f, kSnowThreshold, 0);
    EXPECT_TRUE(SameSample(fresh.SampleWithPreview(s, 3, 0.5f), s.Sample(3, 0.5f)));
    EXPECT_EQ(fresh.GetActiveCount(), 0u);
}

TEST(InfluencePreviewStorage, TouchedCellsAreSortedAndDeDuplicated)
{
    Rig r;
    r.source.Add("storm", 1, 10, kNotLanded, { {5, 1.0f}, {2, 1.0f} });
    r.source.Add("wetter", 2, 10, kNotLanded, { {2, 0.5f}, {7, 0.5f} });
    r.Rebuild();
    ASSERT_EQ(r.preview.GetTouchedCount(), 3u);
    EXPECT_EQ(r.preview.GetTouchedCell(0), 2u);
    EXPECT_EQ(r.preview.GetTouchedCell(1), 5u);
    EXPECT_EQ(r.preview.GetTouchedCell(2), 7u);
    EXPECT_EQ(r.preview.GetLastUpdateWorkCount(), 3u);
    EXPECT_EQ(r.preview.GetActiveCount(), 2u);
}

TEST(InfluencePreviewStorage, SteadyStateWorkEqualsTouchedCells)
{
    Rig r;
    r.source.Add("storm", 1, 10, kNotLanded, { {1, 1.0f}, {2, 1.0f}, {3, 1.0f} });
    r.Rebuild();
    EXPECT_EQ(r.preview.GetLastUpdateWorkCount(), 3u);
    r.Rebuild(15.5);
    EXPECT_EQ(r.preview.GetLastUpdateWorkCount(), 3u);
}

TEST(InfluencePreviewStorage, SparseListIsBuiltOnceForANewId)
{
    Rig r;
    r.source.Add("storm", 1, 10, kNotLanded, { {1, 1.0f} });
    r.Rebuild();
    // The source now hands different weights for the same id; the preview keeps the list it built.
    r.source.Remove(1);
    r.source.Add("storm", 1, 10, kNotLanded, { {4, 1.0f} });
    r.Rebuild();
    EXPECT_FLOAT_EQ(r.Read(1).cloudCover, 0.7f);
    EXPECT_FLOAT_EQ(r.Read(4).cloudCover, 0.2f);
    // A different id gets its own list.
    r.source.Add("storm", 2, 10, kNotLanded, { {6, 1.0f} });
    r.Rebuild();
    EXPECT_FLOAT_EQ(r.Read(6).cloudCover, 0.7f);
}

TEST(InfluencePreviewStorage, RemovedInfluenceClearsOnlyItsCellsWithoutAFullGridFill)
{
    Rig r;
    r.source.Add("storm", 1, 10, kNotLanded, { {1, 1.0f}, {2, 1.0f}, {3, 1.0f} });
    r.Rebuild();
    r.source.Land(1, 12);
    r.Rebuild(12.0, 0.0f);
    r.source.Remove(1);
    r.Rebuild(12.0, 0.0f);
    EXPECT_EQ(r.preview.GetLastUpdateWorkCount(), 3u);   // not kCells
    EXPECT_EQ(r.preview.GetActiveCount(), 0u);
    EXPECT_EQ(r.preview.GetTouchedCount(), 0u);
    for (uint32_t c = 0; c < kCells; ++c) { EXPECT_TRUE(SameSample(r.Read(c), r.smoothed.Sample(c, 0.0f))); }
    r.Rebuild(12.0, 0.0f);
    EXPECT_EQ(r.preview.GetLastUpdateWorkCount(), 0u);
}

TEST(InfluencePreviewStorage, ClearedCellsInTheSharedFootprintStayCorrect)
{
    Rig r;
    r.source.Add("storm", 1, 10, kNotLanded, { {1, 1.0f}, {2, 1.0f} });
    r.source.Add("wetter", 2, 10, kNotLanded, { {2, 1.0f}, {3, 1.0f} });
    r.Rebuild();
    r.source.Remove(1);
    r.Rebuild();
    EXPECT_TRUE(SameSample(r.Read(1), r.smoothed.Sample(1, 0.0f)));
    EXPECT_FLOAT_EQ(r.Read(2).cloudCover, 0.45f);    // wetter only
    EXPECT_FLOAT_EQ(r.Read(3).cloudCover, 0.45f);
    EXPECT_EQ(r.preview.GetLastUpdateWorkCount(), 3u);   // cell 1 cleared, cells 2 and 3 recomputed
}

TEST(InfluencePreviewStorage, WeightsOutsideTheGridAndZeroWeightsAreIgnored)
{
    Rig r;
    r.source.Add("storm", 1, 10, kNotLanded, { {2, 0.0f}, {99, 1.0f}, {3, 1.0f} });
    r.Rebuild();
    EXPECT_EQ(r.preview.GetTouchedCount(), 1u);
    EXPECT_EQ(r.preview.GetTouchedCell(0), 3u);
}

// ---- AC 28, 29: expiry, Clear, restart -----------------------------------------------------------------------------

TEST(InfluencePreviewExpiry, PendingInfluenceThatVanishesDropsAtOnceAndLogsOnce)
{
    Rig r;
    r.source.Add("storm", 1, 10, kNotLanded, { {3, 1.0f} });
    r.Rebuild();
    EXPECT_EQ(r.preview.GetActiveCount(), 1u);
    r.source.Remove(1);
    r.Rebuild();
    EXPECT_EQ(r.preview.GetActiveCount(), 0u);
    EXPECT_TRUE(SameSample(r.Read(3), r.smoothed.Sample(3, 0.0f)));
    EXPECT_EQ(r.log.infos, 1);
    r.Rebuild();
    EXPECT_EQ(r.log.infos, 1);
}

TEST(InfluencePreviewExpiry, LandedInfluenceThatVanishesDropsWithoutAnInfoLog)
{
    Rig r;
    r.source.Add("storm", 1, 10, 12, { {3, 1.0f} });
    r.Rebuild(12.0, 0.5f);
    r.source.Remove(1);
    r.Rebuild(12.0, 0.5f);
    EXPECT_EQ(r.preview.GetActiveCount(), 0u);
    EXPECT_EQ(r.log.infos, 0);
}

TEST(InfluencePreviewExpiry, ClearDropsEverythingAndTouchesOnlyItsCells)
{
    Rig r;
    r.source.Add("storm", 1, 10, kNotLanded, { {1, 1.0f}, {2, 1.0f} });
    r.Rebuild();
    r.preview.Clear();
    EXPECT_EQ(r.preview.GetActiveCount(), 0u);
    EXPECT_EQ(r.preview.GetTouchedCount(), 0u);
    for (uint32_t c = 0; c < kCells; ++c) { EXPECT_TRUE(SameSample(r.Read(c), r.smoothed.Sample(c, 0.0f))); }
    EXPECT_EQ(r.log.infos, 0);   // a Clear is not an expiry
}

TEST(InfluencePreviewExpiry, AfterClearPendingPreviewsAppearAtFullStrengthWithNoFadeIn)
{
    Rig r;
    r.source.Add("storm", 1, 10, kNotLanded, { {3, 1.0f} });
    r.Rebuild(10.1, 0.0f, 1.0f);
    EXPECT_FLOAT_EQ(r.Read(3).cloudCover, 0.25f);   // s = 0.1 while fading in
    r.preview.Clear();
    r.Rebuild(10.1, 0.0f, 1.0f);                    // load: same pending influence, restarted
    EXPECT_FLOAT_EQ(r.Read(3).cloudCover, 0.7f);    // full strength at once
    // An influence that appears later still fades in.
    r.source.Add("storm", 2, 10, kNotLanded, { {5, 1.0f} });
    r.Rebuild(10.1, 0.0f, 1.0f);
    EXPECT_FLOAT_EQ(r.Read(5).cloudCover, 0.25f);
    EXPECT_FLOAT_EQ(r.Read(3).cloudCover, 0.7f);
}

TEST(InfluencePreviewExpiry, ResetSizesNeutralArraysAndDropsTracking)
{
    Rig r;
    r.source.Add("storm", 1, 10, kNotLanded, { {3, 1.0f} });
    r.Rebuild();
    r.preview.Reset(kCells);
    EXPECT_EQ(r.preview.GetActiveCount(), 0u);
    EXPECT_EQ(r.preview.GetCellCount(), kCells);
    EXPECT_TRUE(SameSample(r.Read(3), r.smoothed.Sample(3, 0.0f)));
}

// ---- AC 31: isolation ----------------------------------------------------------------------------------------------

TEST(InfluencePreviewIsolation, ReadTakesOnlyConstViews)
{
    using ReadFn = SmoothedSample (InfluencePreview::*)(const SmoothedWeather&, uint32_t, float) const;
    static_assert(std::is_same<decltype(&InfluencePreview::SampleWithPreview), ReadFn>::value, "read path must be const");
    EXPECT_TRUE((std::is_same<decltype(&InfluencePreview::SampleWithPreview), ReadFn>::value));
}

// ---- Feature 9 row 17: exhaustive pass, edge cases -----------------------------------------------------------------

TEST(InfluencePreviewEdges, SixtyFourLivePreviewsOnOneCellAddUpAndLeaveOneTouchedCell)
{
    Rig r;
    const float w = 1.0f / 64.0f;   // dyadic, so the sum is exact
    for (InfluenceId id = 1; id <= 64; ++id) { r.source.Add("storm", id, 10, kNotLanded, { {3, w} }); }
    r.Rebuild();
    EXPECT_EQ(64u, r.preview.GetActiveCount());
    EXPECT_EQ(1u, r.preview.GetTouchedCount());
    EXPECT_EQ(1u, r.preview.GetLastUpdateWorkCount());
    EXPECT_FLOAT_EQ(0.7f, r.Read(3).cloudCover);               // 0.2 + 64 * (0.5 / 64)
    EXPECT_NEAR(0.3f, r.Read(3).precipitationIntensity, 1e-5f); // 64 * (0.3 / 64)
    EXPECT_TRUE(SameSample(r.Read(2), r.smoothed.Sample(2, 0.0f)));
    r.source.RemoveAll();
    r.Rebuild();
    EXPECT_EQ(0u, r.preview.GetActiveCount());
    EXPECT_EQ(1u, r.preview.GetLastUpdateWorkCount());
    EXPECT_TRUE(SameSample(r.Read(3), r.smoothed.Sample(3, 0.0f)));
}

TEST(InfluencePreviewEdges, AnInfluenceAddedAndRemovedWithinOneDayLeavesNoTrace)
{
    Rig r;
    // Added and removed between two rebuilds: the preview never sees it.
    r.source.Add("storm", 1, 10, kNotLanded, { {3, 1.0f} });
    r.source.Remove(1);
    r.Rebuild();
    EXPECT_EQ(0u, r.preview.GetActiveCount());
    EXPECT_EQ(0u, r.preview.GetLastUpdateWorkCount());
    EXPECT_EQ(0, r.log.infos);
    // Seen for one rebuild, then removed: its one cell is restored bit for bit and the expiry logs once.
    r.source.Add("storm", 2, 10, kNotLanded, { {3, 1.0f} });
    r.Rebuild(10.5);
    EXPECT_FLOAT_EQ(0.2f + 0.5f * 0.5f, r.Read(3).cloudCover);   // strength 0.5 half a day in
    r.source.Remove(2);
    r.Rebuild(10.75);
    EXPECT_EQ(0u, r.preview.GetActiveCount());
    EXPECT_EQ(1u, r.preview.GetLastUpdateWorkCount());
    EXPECT_TRUE(SameSample(r.Read(3), r.smoothed.Sample(3, 0.0f)));
    EXPECT_EQ(1, r.log.infos);
}

TEST(InfluencePreviewEdges, UpdateWithADayEarlierThanTheLastScalesTheFadeDownWithoutDamage)
{
    Rig r;
    r.preview.SetCatalogue(&r.catalogue);
    r.source.Add("storm", 1, 10, kNotLanded, { {3, 1.0f} });
    r.preview.Update(r.source, 12, 0.5f, 0.0f);
    EXPECT_FLOAT_EQ(0.7f, r.Read(3).cloudCover);    // past the one-day fade: full
    r.preview.Update(r.source, 10, 0.5f, 0.0f);     // time went backwards
    EXPECT_FLOAT_EQ(0.45f, r.Read(3).cloudCover);   // strength 0.5
    r.preview.Update(r.source, 9, 0.0f, 0.0f);      // before the request: strength 0, never negative
    EXPECT_FLOAT_EQ(0.2f, r.Read(3).cloudCover);
    EXPECT_FLOAT_EQ(0.0f, r.Read(3).precipitationIntensity);
    r.preview.Update(r.source, 12, 0.0f, 0.0f);     // and forward again recovers
    EXPECT_FLOAT_EQ(0.7f, r.Read(3).cloudCover);
    EXPECT_EQ(1u, r.preview.GetActiveCount());
}

TEST(InfluencePreviewEdges, WeightOfExactlyOneIsFullAndAOneCellWorldWorks)
{
    WeatherFields f = WT::MakeSmoothFields(1, Rig::Cell(0.25f, 0.5f));
    SmoothedWeather smoothed;
    smoothed.BindFields(f, f, kSnowThreshold, 0);
    InfluenceKindCatalogue catalogue;
    ASSERT_TRUE(BuildPreviewCatalogue(catalogue));
    WT::FakeInfluenceSource source;
    source.Add("storm", 1, 10, kNotLanded, { {0, 1.0f}, {1, 1.0f} });   // cell 1 is outside the one-cell grid
    InfluencePreview preview;
    preview.Reset(1);
    preview.Rebuild(source, catalogue, 15.0, 0.0f, 1.0f);
    EXPECT_EQ(1u, preview.GetTouchedCount());
    EXPECT_EQ(0.75f, preview.SampleWithPreview(smoothed, 0, 0.0f).cloudCover);   // 0.25 + 0.5
    EXPECT_FLOAT_EQ(0.3f, preview.SampleWithPreview(smoothed, 0, 0.0f).precipitationIntensity);
}

TEST(InfluencePreviewIsolation, UpdateAndRebuildTakeOnlyConstReferencesAndTheHeaderDoesNotIncludeTheSimulation)
{
    static_assert(std::is_same<decltype(&InfluencePreview::Update),
                               void (InfluencePreview::*)(const IInfluencePreviewSource&, uint64_t, float, float)>::value,
                  "Update reads the source through a const reference");
    static_assert(std::is_same<decltype(&InfluencePreview::Rebuild),
                               void (InfluencePreview::*)(const IInfluencePreviewSource&, const InfluenceKindCatalogue&, double,
                                                          float, float)>::value,
                  "Rebuild reads the source and catalogue through const references");
    static_assert(!std::is_convertible<InfluencePreview*, WeatherSimulation*>::value, "no relation to the simulation");
    // The header text itself: no include of the simulation anywhere.
    std::error_code ec;
    std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
    std::string text;
    while (!dir.empty())
    {
        const std::filesystem::path candidate = dir / "Draoi/HexWorld/DraoiHexWorldWeather/InfluencePreview.h";
        if (std::filesystem::is_regular_file(candidate, ec))
        {
            std::ifstream in(candidate, std::ios::binary);
            std::stringstream ss;
            ss << in.rdbuf();
            text = ss.str();
            break;
        }
        const std::filesystem::path parent = dir.parent_path();
        if (parent == dir) { break; }
        dir = parent;
    }
    ASSERT_FALSE(text.empty()) << "InfluencePreview.h not found";
    EXPECT_NE(std::string::npos, text.find("#include <DraoiHexWorldWeather/SmoothedWeather.h>"));   // the read-side includes are seen
    EXPECT_EQ(std::string::npos, text.find("WeatherSimulation"));
}
