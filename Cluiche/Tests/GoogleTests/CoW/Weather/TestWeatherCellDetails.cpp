// A4 Weather-Debug Task 7: ExplainCell tests (AC 10).
#include <gtest/gtest.h>

#include <Shared/Weather/Debug/ExplainCell.h>
#include <Shared/World/WorldSimNames.h>
#include <DraoiHexWorld/WorldCellFields.h>
#include <DraoiHexWorldWeather/WeatherPipeline.h>
#include <DraoiHexWorldWeather/WeatherTypes.h>
#include <DraoiHexWorldWeather/WindDirection.h>
#include <DiaGeometry2D/Grid/HexTopology.h>

#include <cmath>

namespace
{
using CoW::Weather::CellExplainer;
using CoW::Weather::CellExplanation;
using CoW::Weather::kDistanceUnknown;
namespace FN = CoW::Weather::FieldName;
using Draoi::HexWorld::WorldCellFields;
using Draoi::HexWorld::FieldReader;
using Draoi::HexWorld::WaterSource;
using Draoi::HexWorld::Weather::WeatherTerrain;
using Draoi::HexWorld::Weather::WeatherFields;
using Draoi::HexWorld::Weather::GridTables;
using Draoi::HexWorld::Weather::WesterlyBand;

constexpr float kPi = 3.14159265358979f;

class WeatherCellDetailsExplain : public ::testing::Test
{
protected:
    static constexpr uint32_t kWidth = 8;
    static constexpr uint32_t kHeight = 6;
    static constexpr uint32_t kCells = kWidth * kHeight;
    static constexpr uint32_t kFieldCount = 10;

    void SetUp() override
    {
        mTerrain.width = kWidth;
        mTerrain.height = kHeight;
        mTerrain.elevation.Reserve(kCells);
        mTerrain.latitude.Reserve(kCells);
        mTerrain.waterSource.Reserve(kCells);
        mTerrain.biome.Reserve(kCells);
        mBaseline.Reserve(kCells);
        for (uint32_t i = 0; i < kCells; ++i)
        {
            mTerrain.elevation.Add(0.5f);
            mTerrain.latitude.Add(0.4f);
            mTerrain.waterSource.Add(WaterSource::None);
            mTerrain.biome.Add(0);
            mBaseline.Add(0.5f);
        }

        mNeighbours.Reserve(kCells * 6);
        Dia::Geometry2D::HexTopology topo(static_cast<int>(kWidth), static_cast<int>(kHeight));
        for (uint32_t c = 0; c < kCells; ++c)
            for (uint32_t d = 0; d < 6; ++d) mNeighbours.Add(topo.NeighbourAt(c, d));

        mCommitted.Resize(kCells);

        // Register all ten weather fields, each backed by its own per-cell array.
        const char* names[kFieldCount] = { FN::kMoisture, FN::kPressure, FN::kTemperature, FN::kPrecipitation,
                                           FN::kSnowPack, FN::kCloudCover, FN::kWaterToGround, FN::kWindDirection,
                                           FN::kWindSpeed, FN::kPressureAnomaly };
        for (uint32_t f = 0; f < kFieldCount; ++f)
        {
            mValues[f].Reserve(kCells);
            for (uint32_t i = 0; i < kCells; ++i) mValues[f].Add(0.0f);
            FieldReader reader;
            reader.getFloat = [](const void* ctx, uint32_t cell) -> float
            {
                return (*static_cast<const Dia::Core::Containers::DynamicArray<float>*>(ctx))[cell];
            };
            reader.ctx = &mValues[f];
            mCellFields.Register(Dia::Core::StringCRC(CoW::World::kWeather), Dia::Core::StringCRC(names[f]), reader);
        }
    }

    enum Field { kMoisture, kPressure, kTemperature, kPrecipitation, kSnowPack, kCloudCover, kWaterToGround,
                 kWindDirection, kWindSpeed, kPressureAnomaly };

    CellExplainer Make(const float* orographicFactor = nullptr)
    {
        return CellExplainer(mCellFields, mTerrain, mCommitted, &mNeighbours[0], &mBaseline[0], mBand, orographicFactor);
    }

    // Plants a wind (angle, speed) at `cell` in WorldCellFields.
    void PlantWind(uint32_t cell, float angle, float speed)
    {
        mValues[kWindDirection][cell] = angle;
        mValues[kWindSpeed][cell] = speed;
    }

    WeatherTerrain mTerrain;
    WeatherFields mCommitted;
    WesterlyBand mBand;
    WorldCellFields mCellFields;
    Dia::Core::Containers::DynamicArray<uint32_t> mNeighbours;
    Dia::Core::Containers::DynamicArray<float> mBaseline;
    Dia::Core::Containers::DynamicArray<float> mValues[kFieldCount];
};

TEST_F(WeatherCellDetailsExplain, AllTenCommittedValuesComeFromWorldCellFields)
{
    for (uint32_t f = 0; f < kFieldCount; ++f) mValues[f][10] = 0.1f + 0.05f * static_cast<float>(f);
    mValues[kWindDirection][10] = 4.5f;

    CellExplainer explainer = Make();
    const CellExplanation e = explainer.Explain(10);

    EXPECT_FLOAT_EQ(0.10f, e.moisture);
    EXPECT_FLOAT_EQ(0.15f, e.pressure);
    EXPECT_FLOAT_EQ(0.20f, e.temperature);
    EXPECT_FLOAT_EQ(0.25f, e.precipitation);
    EXPECT_FLOAT_EQ(0.30f, e.snowPack);
    EXPECT_FLOAT_EQ(0.35f, e.cloudCover);
    EXPECT_FLOAT_EQ(0.40f, e.waterToGround);
    EXPECT_FLOAT_EQ(4.5f, e.windDirection);
    EXPECT_FLOAT_EQ(0.50f, e.windSpeed);
    EXPECT_FLOAT_EQ(0.55f, e.pressureAnomaly);
}

TEST_F(WeatherCellDetailsExplain, ValuesComeFromWorldCellFieldsNotTheSimFields)
{
    // The committed WeatherFields hold different numbers; the explanation must report the planted ones.
    mCommitted.moisture[10] = 0.9f;
    mCommitted.temperature[10] = 0.8f;
    mCommitted.windSpeed[10] = 0.7f;
    mValues[kMoisture][10] = 0.123f;
    mValues[kTemperature][10] = 0.234f;
    mValues[kWindSpeed][10] = 0.345f;

    CellExplainer explainer = Make();
    const CellExplanation e = explainer.Explain(10);

    EXPECT_FLOAT_EQ(0.123f, e.moisture);
    EXPECT_FLOAT_EQ(0.234f, e.temperature);
    EXPECT_FLOAT_EQ(0.345f, e.windSpeed);
}

TEST_F(WeatherCellDetailsExplain, BiomeAndSeasonalBaselinePassThrough)
{
    mTerrain.biome[12] = 7;
    mBaseline[12] = 0.3125f;
    CellExplainer explainer = Make();
    const CellExplanation e = explainer.Explain(12);
    EXPECT_EQ(7u, static_cast<uint32_t>(e.biome));
    EXPECT_FLOAT_EQ(0.3125f, e.seasonalBaselineTemp);
}

TEST_F(WeatherCellDetailsExplain, PrevailingDirectionMatchesPipelineHelper)
{
    const float lats[] = { 0.0f, 0.1f, 0.3f, 0.4f, 0.5f, 0.7f, 0.9f, 1.0f };
    for (float lat : lats)
    {
        mTerrain.latitude[10] = lat;
        CellExplainer explainer = Make();
        const CellExplanation e = explainer.Explain(10);
        EXPECT_FLOAT_EQ(Draoi::HexWorld::Weather::PrevailingDirection(lat, mBand), e.prevailingWindAngle) << "lat " << lat;
    }
}

TEST_F(WeatherCellDetailsExplain, SnappedDirectionMatchesPipelineHelperForCommittedWind)
{
    const uint32_t cells[] = { 0, 1, 10, 11, 27, 46 };
    const float angles[] = { 0.0f, 0.5f, 1.2f, kPi, 3.9f, 5.5f };
    for (uint32_t cell : cells)
    {
        for (float angle : angles)
        {
            mValues[kWindDirection][cell] = angle;
            CellExplainer explainer = Make();
            const CellExplanation e = explainer.Explain(cell);
            EXPECT_EQ(Draoi::HexWorld::Weather::SnapWindDirection(angle, cell % kWidth), e.snappedDirectionIndex)
                << "cell " << cell << " angle " << angle;
        }
    }
}

TEST_F(WeatherCellDetailsExplain, OrographicLiftDecisionMatchesPassRules)
{
    const uint32_t cell = 19;   // interior
    PlantWind(cell, 1.0f, 0.5f);
    CellExplainer probe = Make();
    const uint32_t dir = probe.Explain(cell).snappedDirectionIndex;
    const uint32_t up = mNeighbours[cell * 6 + (dir + 3) % 6];
    ASSERT_NE(Dia::Geometry2D::kNoCell, up);

    // Upwind lower: lift, exact diff.
    mTerrain.elevation[cell] = 0.75f;
    mTerrain.elevation[up] = 0.25f;
    {
        CellExplainer ex = Make();
        const CellExplanation e = ex.Explain(cell);
        EXPECT_TRUE(e.orographicLiftApplies);
        EXPECT_FLOAT_EQ(0.5f, e.upwindElevationDiff);
        EXPECT_FLOAT_EQ(0.5f, e.orographicGain);
    }
    // Upwind equal: no lift.
    mTerrain.elevation[up] = 0.75f;
    {
        CellExplainer ex = Make();
        const CellExplanation e = ex.Explain(cell);
        EXPECT_FALSE(e.orographicLiftApplies);
        EXPECT_FLOAT_EQ(0.0f, e.upwindElevationDiff);
    }
    // Upwind higher: no lift, signed diff.
    mTerrain.elevation[up] = 1.0f;
    {
        CellExplainer ex = Make();
        const CellExplanation e = ex.Explain(cell);
        EXPECT_FALSE(e.orographicLiftApplies);
        EXPECT_FLOAT_EQ(-0.25f, e.upwindElevationDiff);
    }
    // Calm wind: no lift even with a lower upwind.
    mTerrain.elevation[up] = 0.25f;
    PlantWind(cell, 1.0f, 0.0f);
    {
        CellExplainer ex = Make();
        EXPECT_FALSE(ex.Explain(cell).orographicLiftApplies);
    }
}

TEST_F(WeatherCellDetailsExplain, OrographicFactorScalesGainOnly)
{
    const uint32_t cell = 19;
    PlantWind(cell, 1.0f, 0.5f);
    CellExplainer probe = Make();
    const uint32_t dir = probe.Explain(cell).snappedDirectionIndex;
    const uint32_t up = mNeighbours[cell * 6 + (dir + 3) % 6];
    mTerrain.elevation[cell] = 0.75f;
    mTerrain.elevation[up] = 0.25f;

    Dia::Core::Containers::DynamicArray<float> factor(kCells);
    for (uint32_t i = 0; i < kCells; ++i) factor.Add(1.0f);
    factor[cell] = 2.0f;
    CellExplainer ex = Make(&factor[0]);
    const CellExplanation e = ex.Explain(cell);
    EXPECT_TRUE(e.orographicLiftApplies);
    EXPECT_FLOAT_EQ(0.5f, e.upwindElevationDiff);
    EXPECT_FLOAT_EQ(1.0f, e.orographicGain);
}

TEST_F(WeatherCellDetailsExplain, NoOrographicLiftWhenUpwindIsOffTheGrid)
{
    // Find an edge cell and a committed wind angle whose upwind neighbour is kNoCell.
    bool found = false;
    for (uint32_t cell = 0; cell < kCells && !found; ++cell)
    {
        for (uint32_t step = 0; step < 6 && !found; ++step)
        {
            const float angle = (static_cast<float>(step) + 0.5f) * (2.0f * kPi / 6.0f);
            PlantWind(cell, angle, 0.5f);
            CellExplainer probe = Make();
            const uint32_t dir = probe.Explain(cell).snappedDirectionIndex;
            if (mNeighbours[cell * 6 + (dir + 3) % 6] != Dia::Geometry2D::kNoCell) continue;
            found = true;
            mTerrain.elevation[cell] = 1.0f;
            CellExplainer ex = Make();
            const CellExplanation e = ex.Explain(cell);
            EXPECT_FALSE(e.orographicLiftApplies);
            EXPECT_FLOAT_EQ(0.0f, e.upwindElevationDiff);
            EXPECT_FLOAT_EQ(0.0f, e.orographicGain);
        }
    }
    EXPECT_TRUE(found);
}

TEST_F(WeatherCellDetailsExplain, PressurePerturbationMatchesGradientOnCommittedPressure)
{
    // A planted low at cell 19: every neighbour is higher.
    for (uint32_t i = 0; i < kCells; ++i) mCommitted.pressure[i] = 0.5f;
    mCommitted.pressure[19] = 0.2f;
    mCommitted.pressure[mNeighbours[19 * 6 + 1]] = 0.9f;   // break the symmetry

    GridTables tables;
    tables.neighbours.Reserve(kCells * 6);
    for (uint32_t i = 0; i < kCells * 6; ++i) tables.neighbours.Add(mNeighbours[i]);
    tables.cellCount = kCells;
    const auto g = Draoi::HexWorld::Weather::PressureGradient(19, mCommitted, tables);
    const float expected = std::sqrt(g.x * g.x + g.y * g.y);
    ASSERT_GT(expected, 0.0f);

    CellExplainer ex = Make();
    EXPECT_FLOAT_EQ(expected, ex.Explain(19).pressurePerturbMagnitude);

    // A uniform field has no perturbation.
    for (uint32_t i = 0; i < kCells; ++i) mCommitted.pressure[i] = 0.5f;
    EXPECT_FLOAT_EQ(0.0f, ex.Explain(19).pressurePerturbMagnitude);
}

TEST_F(WeatherCellDetailsExplain, DistanceToWater)
{
    // No water anywhere.
    {
        CellExplainer ex = Make();
        EXPECT_EQ(kDistanceUnknown, ex.Explain(10).distanceToWater);
    }

    const uint32_t water = 19;
    mTerrain.waterSource[water] = WaterSource::Lake;
    CellExplainer ex = Make();
    EXPECT_EQ(0u, ex.Explain(water).distanceToWater);
    for (uint32_t d = 0; d < 6; ++d)
    {
        const uint32_t nb = mNeighbours[water * 6 + d];
        ASSERT_NE(Dia::Geometry2D::kNoCell, nb);
        EXPECT_EQ(1u, ex.Explain(nb).distanceToWater);
    }
    // Distance 2: a neighbour of a neighbour that is not itself the water cell or a neighbour of it.
    const uint32_t nb1 = mNeighbours[water * 6 + 0];
    bool checked = false;
    for (uint32_t d = 0; d < 6 && !checked; ++d)
    {
        const uint32_t n2 = mNeighbours[nb1 * 6 + d];
        if (n2 == Dia::Geometry2D::kNoCell || n2 == water) continue;
        bool adjacentToWater = false;
        for (uint32_t k = 0; k < 6; ++k) adjacentToWater |= (mNeighbours[water * 6 + k] == n2);
        if (adjacentToWater) continue;
        EXPECT_EQ(2u, ex.Explain(n2).distanceToWater);
        checked = true;
    }
    EXPECT_TRUE(checked);

    // Far cell: the exact hex-step count by an independent flood from the water cell.
    const uint32_t far = kCells - 1;
    Dia::Core::Containers::DynamicArray<uint32_t> dist(kCells);
    for (uint32_t i = 0; i < kCells; ++i) dist.Add(kDistanceUnknown);
    Dia::Core::Containers::DynamicArray<uint32_t> q(kCells);
    q.Add(water);
    dist[water] = 0;
    for (uint32_t h = 0; h < q.Size(); ++h)
        for (uint32_t d = 0; d < 6; ++d)
        {
            const uint32_t nb = mNeighbours[q[h] * 6 + d];
            if (nb == Dia::Geometry2D::kNoCell || dist[nb] != kDistanceUnknown) continue;
            dist[nb] = dist[q[h]] + 1;
            q.Add(nb);
        }
    EXPECT_EQ(dist[far], ex.Explain(far).distanceToWater);
    EXPECT_GE(dist[far], 3u);
}

}  // namespace
