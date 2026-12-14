// A4 Living Weather row 5: StormGenesis::Evaluate, the pure choice of where and when the sim starts its own storms.
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/living-weather.md (section 2, AC 4, AC 6)
#include <gtest/gtest.h>

#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DraoiHexWorldWeather/StormGenesis.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>
#include <DraoiHexWorldWeather/WeatherInfluence.h>

#include <set>
#include <vector>

namespace
{
    using namespace Draoi::HexWorld;
    using namespace Draoi::HexWorld::Weather;
    namespace WT = Draoi::HexWorld::Weather::Testing;
    using Dia::Core::Containers::DynamicArray;
    using Dia::Geometry2D::CellCoord;
    using Dia::Geometry2D::HexTopology;

    constexpr uint32_t kW = 40;
    constexpr uint32_t kH = 30;

    // A wide ocean everywhere except a land strip down the east edge, warm and moist so every ocean cell is a candidate.
    struct World
    {
        WeatherTerrain terrain;
        WeatherFields  fields;
        WeatherParameters params;
        DynamicArray<InfluenceInfo> live{ 64 };

        explicit World(uint32_t waterColumns = kW - 4)
        {
            WT::HexTerrainOptions o;
            o.waterColumns = waterColumns;
            terrain = WT::MakeHexTerrain(kW, kH, o);
            fields.Resize(kW * kH);
            for (uint32_t i = 0; i < kW * kH; ++i) { fields.temperature[i] = 0.5f; fields.moisture[i] = 0.8f; }
            params = WT::MakeTestParams();
            params.stormGenesisEnabled = true;
            params.stormRateCalm = 0.5f;
            params.stormRateStormy = 0.5f;   // flat rate: weight does not matter unless a test says so
            params.stormPeakDay = 273;
            params.stormMaxActive = 6;
            params.stormMinSpacing = 6;
            params.stormEdgeMargin = 4;
            params.stormMinTemperature = 0.35f;
            params.stormMinMoisture = 0.6f;
            params.stormStrength = 1.0f;
            params.stormRadius = 4;
            params.stormHemisphereMode = StormHemisphereMode::Flat;
            params.stormEquatorLatitude = 0.5f;
        }

        void Run(uint64_t day, uint64_t seed, DynamicArray<InfluenceDesc>& out) const
        {
            StormGenesis::Evaluate(fields, terrain, params, day, seed, live, out);
        }

        void AddLive(uint32_t centre)
        {
            InfluenceInfo info;
            info.id = live.Size() + 1;
            info.desc.kind = Dia::Core::StringCRC("storm");
            info.desc.region.isCircle = true;
            info.desc.region.centre = centre;
            info.desc.region.radius = 4;
            info.state = InfluenceState::Active;
            live.Add(info);
        }
    };

    uint32_t Steps(uint32_t a, uint32_t b)
    {
        const HexTopology topo(kW, kH);
        return HexTopology::Distance(topo.ToCoord(a), topo.ToCoord(b));
    }

    // Total storms started over `days` consecutive step days of one season window.
    uint32_t CountOver(const World& w, uint64_t firstDay, uint32_t days, uint64_t seed, uint32_t stepStride = 7)
    {
        uint32_t total = 0;
        for (uint32_t i = 0; i < days; ++i)
        {
            DynamicArray<InfluenceDesc> out(16);
            w.Run(firstDay + uint64_t(i) * stepStride, seed, out);
            total += out.Size();
        }
        return total;
    }
}

TEST(WeatherStormGenesis, DisabledReturnsNothing)
{
    World w;
    w.params.stormGenesisEnabled = false;
    w.params.stormRateCalm = w.params.stormRateStormy = 5.0f;
    DynamicArray<InfluenceDesc> out(16);
    w.Run(273, 7, out);
    EXPECT_EQ(out.Size(), 0u);
}

TEST(WeatherStormGenesis, AHighRateStartsStormsWithTheConfiguredShape)
{
    World w;
    w.params.stormRateCalm = w.params.stormRateStormy = 3.0f;
    DynamicArray<InfluenceDesc> out(16);
    w.Run(273, 7, out);
    ASSERT_GT(out.Size(), 0u);
    for (uint32_t i = 0; i < out.Size(); ++i)
    {
        const InfluenceDesc& d = out[i];
        EXPECT_EQ(d.kind, Dia::Core::StringCRC("storm"));
        EXPECT_EQ(d.source.system, Dia::Core::StringCRC("weather"));
        EXPECT_TRUE(d.region.isCircle);
        EXPECT_EQ(d.region.radius, 4u);
        EXPECT_FLOAT_EQ(d.strength, 1.0f);
        EXPECT_EQ(d.lifetimeWeeks, 1u);
        EXPECT_EQ(d.falloff, InfluenceFalloff::Smooth);
    }
}

TEST(WeatherStormGenesis, EveryPickIsAnEligibleOceanCellAwayFromTheEdge)
{
    World w;
    w.params.stormRateCalm = w.params.stormRateStormy = 3.0f;
    // Cool a block of ocean and dry another so most of the sea is ineligible.
    for (uint32_t i = 0; i < kW * kH; ++i)
    {
        if (i % kW < 12) w.fields.temperature[i] = 0.2f;
        else if (i % kW < 20) w.fields.moisture[i] = 0.3f;
    }
    for (uint64_t day = 0; day < 40 * 7; day += 7)
    {
        DynamicArray<InfluenceDesc> out(16);
        w.Run(day, 11, out);
        for (uint32_t i = 0; i < out.Size(); ++i)
        {
            const uint32_t c = out[i].region.centre;
            ASSERT_LT(c, kW * kH);
            const uint32_t x = c % kW, y = c / kW;
            EXPECT_EQ(w.terrain.waterSource[c], WaterSource::Ocean);
            EXPECT_GE(w.fields.temperature[c], w.params.stormMinTemperature);
            EXPECT_GE(w.fields.moisture[c], w.params.stormMinMoisture);
            EXPECT_GE(x, uint32_t(w.params.stormEdgeMargin));
            EXPECT_GE(y, uint32_t(w.params.stormEdgeMargin));
            EXPECT_LT(x + uint32_t(w.params.stormEdgeMargin), kW);
            EXPECT_LT(y + uint32_t(w.params.stormEdgeMargin), kH);
        }
    }
}

TEST(WeatherStormGenesis, PicksKeepTheirDistanceFromEachOtherAndFromLiveStorms)
{
    World w;
    w.params.stormRateCalm = w.params.stormRateStormy = 6.0f;
    w.params.stormMaxActive = 20;
    const uint32_t liveCentre = 15 * kW + 15;
    w.AddLive(liveCentre);
    for (uint64_t day = 0; day < 30 * 7; day += 7)
    {
        DynamicArray<InfluenceDesc> out(32);
        w.Run(day, 5, out);
        for (uint32_t i = 0; i < out.Size(); ++i)
        {
            EXPECT_GE(Steps(out[i].region.centre, liveCentre), uint32_t(w.params.stormMinSpacing));
            for (uint32_t j = i + 1; j < out.Size(); ++j)
                EXPECT_GE(Steps(out[i].region.centre, out[j].region.centre), uint32_t(w.params.stormMinSpacing));
        }
    }
}

TEST(WeatherStormGenesis, TheCapCountsLiveStormsAndIsNeverExceeded)
{
    World w;
    w.params.stormRateCalm = w.params.stormRateStormy = 6.0f;
    w.params.stormMaxActive = 3;
    w.AddLive(10 * kW + 10);
    w.AddLive(20 * kW + 10);
    for (uint64_t day = 0; day < 20 * 7; day += 7)
    {
        DynamicArray<InfluenceDesc> out(32);
        w.Run(day, 3, out);
        EXPECT_LE(out.Size() + w.live.Size(), 3u);
    }
    w.params.stormMaxActive = 2;   // already at the cap with two live storms
    DynamicArray<InfluenceDesc> out(32);
    w.Run(7, 3, out);
    EXPECT_EQ(out.Size(), 0u);
}

TEST(WeatherStormGenesis, SameInputsGiveTheSameStormsInTheSameOrder)
{
    World w;
    w.params.stormRateCalm = w.params.stormRateStormy = 3.0f;
    DynamicArray<InfluenceDesc> a(16), b(16);
    w.Run(280, 99, a);
    w.Run(280, 99, b);
    ASSERT_EQ(a.Size(), b.Size());
    for (uint32_t i = 0; i < a.Size(); ++i) EXPECT_EQ(a[i].region.centre, b[i].region.centre);
}

TEST(WeatherStormGenesis, DifferentSeedsGiveDifferentStorms)
{
    World w;
    w.params.stormRateCalm = w.params.stormRateStormy = 1.0f;
    std::set<uint64_t> signature;   // (day, cell) pairs over a year, per seed
    auto Collect = [&](uint64_t seed)
    {
        std::vector<uint64_t> v;
        for (uint64_t day = 0; day < 52 * 7; day += 7)
        {
            DynamicArray<InfluenceDesc> out(16);
            w.Run(day, seed, out);
            for (uint32_t i = 0; i < out.Size(); ++i) v.push_back(day * 100000u + out[i].region.centre);
        }
        return v;
    };
    const std::vector<uint64_t> s1 = Collect(1), s2 = Collect(2);
    EXPECT_FALSE(s1.empty());
    EXPECT_NE(s1, s2);
}

TEST(WeatherStormGenesis, RateFollowsTheSeasonalWeightAndPeaksAtThePeakDay)
{
    World w;
    w.params.stormRateCalm = 0.05f;
    w.params.stormRateStormy = 0.6f;
    w.params.stormMaxActive = 64;
    // The exact peak day vs the exact opposite day, over 200 game years (a 364-day stride keeps the seasonal weight fixed
    // and changes only the hash): expectation 120 storms at the peak, 10 at the trough.
    const uint32_t atPeak = CountOver(w, 273, 200, 4, 364);
    const uint32_t atTrough = CountOver(w, (273 + 182) % 364, 200, 4, 364);
    EXPECT_GT(atPeak, atTrough * 3u);
    EXPECT_GT(atPeak, 60u);
}

TEST(WeatherStormGenesis, ExpectedRateTracksTheConfiguredRateOverManyWeeks)
{
    World w;
    w.params.stormRateCalm = w.params.stormRateStormy = 0.5f;
    w.params.stormMaxActive = 64;
    const uint32_t total = CountOver(w, 0, 400, 21);   // 400 weeks, no live storms ever added
    EXPECT_GT(total, 150u);   // expectation 200
    EXPECT_LT(total, 250u);
}

TEST(WeatherStormGenesis, SplitModeShiftsTheSouthernPeakByHalfAYear)
{
    World w;
    w.params.stormRateCalm = 0.0f;
    w.params.stormRateStormy = 1.0f;
    w.params.stormMaxActive = 64;
    w.params.stormMinSpacing = 1;

    // The exact day over 60 game years (a 364-day stride keeps the weight fixed and changes only the hash).
    auto northSouth = [&](uint64_t firstDay)
    {
        uint32_t north = 0, south = 0;
        for (uint32_t i = 0; i < 60; ++i)
        {
            DynamicArray<InfluenceDesc> out(32);
            w.Run(firstDay + uint64_t(i) * 364, 8, out);
            for (uint32_t k = 0; k < out.Size(); ++k)
            {
                const float frac = float(out[k].region.centre / kW) / float(kH - 1);
                (frac < w.params.stormEquatorLatitude ? north : south)++;
            }
        }
        return std::pair<uint32_t, uint32_t>(north, south);
    };

    w.params.stormHemisphereMode = StormHemisphereMode::Flat;
    const auto flat = northSouth(273);
    EXPECT_GT(flat.first, 0u);
    EXPECT_GT(flat.second, 0u);   // flat: both halves storm at the one global peak

    w.params.stormHemisphereMode = StormHemisphereMode::Split;
    const auto atNorthPeak = northSouth(273);
    const auto atSouthPeak = northSouth((273 + 182) % 364);
    EXPECT_GT(atNorthPeak.first, atNorthPeak.second * 3u);   // the north peaks at the peak day
    EXPECT_GT(atSouthPeak.second, atSouthPeak.first * 3u);   // the south peaks half a year later
}

TEST(WeatherStormGenesis, NoEligibleCellsStartsNothing)
{
    World w;
    w.params.stormRateCalm = w.params.stormRateStormy = 6.0f;
    for (uint32_t i = 0; i < kW * kH; ++i) w.fields.temperature[i] = 0.1f;
    DynamicArray<InfluenceDesc> out(16);
    w.Run(273, 7, out);
    EXPECT_EQ(out.Size(), 0u);
}
