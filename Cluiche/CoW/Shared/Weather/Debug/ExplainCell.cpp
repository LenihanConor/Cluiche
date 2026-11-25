#include "ExplainCell.h"

#include <DiaGeometry2D/Grid/HexTopology.h>
#include <Shared/World/WorldSimNames.h>

#include <cmath>

namespace CoW {
namespace Weather {

namespace HW = Draoi::HexWorld;
namespace HWW = Draoi::HexWorld::Weather;

CellExplainer::CellExplainer(
    HW::WorldCellFields& cellFields,
    const HWW::WeatherTerrain& terrain,
    const HWW::WeatherFields& committed,
    const uint32_t* neighbours,
    const float* seasonBaseline,
    const HWW::WesterlyBand& westerlyBand,
    const float* orographicFactor)
    : mCellFields(cellFields)
    , mTerrain(terrain)
    , mCommitted(committed)
    , mSeasonBaseline(seasonBaseline)
    , mOrographicFactor(orographicFactor)
    , mWesterlyBand(westerlyBand)
    , mCellCount(terrain.elevation.Size())
    , mStamp(terrain.elevation.Size())
    , mQueue(terrain.elevation.Size())
    , mDist(terrain.elevation.Size())
{
    constexpr uint32_t kDirs = Dia::Geometry2D::kHexDirections;
    mTables.cellCount = mCellCount;
    mTables.neighbours.Reserve(mCellCount * kDirs);
    for (uint32_t i = 0; i < mCellCount * kDirs; ++i) mTables.neighbours.Add(neighbours[i]);
    for (uint32_t i = 0; i < mCellCount; ++i)
    {
        mStamp.Add(0);
        mDist.Add(0);
    }
}

uint32_t CellExplainer::DistanceToWater(uint32_t cell)
{
    constexpr uint32_t kDirs = Dia::Geometry2D::kHexDirections;
    if (mTerrain.waterSource[cell] != HW::WaterSource::None) return 0;

    ++mStampValue;
    mQueue.RemoveAll();
    mQueue.Add(cell);
    mStamp[cell] = mStampValue;
    mDist[cell] = 0;

    for (uint32_t head = 0; head < mQueue.Size(); ++head)
    {
        const uint32_t c = mQueue[head];
        for (uint32_t d = 0; d < kDirs; ++d)
        {
            const uint32_t nb = mTables.neighbours[c * kDirs + d];
            if (nb == Dia::Geometry2D::kNoCell || mStamp[nb] == mStampValue) continue;
            mStamp[nb] = mStampValue;
            mDist[nb] = mDist[c] + 1;
            if (mTerrain.waterSource[nb] != HW::WaterSource::None) return mDist[nb];
            mQueue.Add(nb);   // each cell is queued at most once (stamped), so capacity cellCount suffices
        }
    }
    return kDistanceUnknown;
}

CellExplanation CellExplainer::Explain(uint32_t cell)
{
    constexpr uint32_t kDirs = Dia::Geometry2D::kHexDirections;
    CellExplanation e;

    // Committed values: WorldCellFields slot 'weather', never the simulation.
    mCellFields.SetCell(cell);
    const Dia::Core::StringCRC slot(World::kWeather);
    auto read = [&](const char* field) { return mCellFields.GetFloat(slot, Dia::Core::StringCRC(field)); };
    e.moisture        = read(FieldName::kMoisture);
    e.pressure        = read(FieldName::kPressure);
    e.temperature     = read(FieldName::kTemperature);
    e.precipitation   = read(FieldName::kPrecipitation);
    e.snowPack        = read(FieldName::kSnowPack);
    e.cloudCover      = read(FieldName::kCloudCover);
    e.waterToGround   = read(FieldName::kWaterToGround);
    e.windDirection   = read(FieldName::kWindDirection);
    e.windSpeed       = read(FieldName::kWindSpeed);
    e.pressureAnomaly = read(FieldName::kPressureAnomaly);

    e.biome = mTerrain.biome[cell];
    e.seasonalBaselineTemp = mSeasonBaseline[cell];

    // Prevailing angle: pass 3 uses the latitude minus the climate windShift (Feature 8, absent here), clamped to [0, 1].
    float effLat = mTerrain.latitude[cell];
    effLat = effLat < 0.0f ? 0.0f : (effLat > 1.0f ? 1.0f : effLat);
    e.prevailingWindAngle = HWW::PrevailingDirection(effLat, mWesterlyBand);

    // Pressure perturbation: the pass-3 gradient on the committed pressure.
    const HWW::WindVector g = HWW::PressureGradient(cell, mCommitted, mTables);
    e.pressurePerturbMagnitude = std::sqrt(g.x * g.x + g.y * g.y);

    // Snapped direction: pass 3 snaps the (committed) wind angle by column c % width.
    e.snappedDirectionIndex = HWW::SnapWindDirection(e.windDirection, cell % mTerrain.width);

    // Orographic decision: RunOrographicPass, verbatim.
    const uint32_t up = mTables.neighbours[cell * kDirs + (e.snappedDirectionIndex + 3) % kDirs];
    if (up != Dia::Geometry2D::kNoCell)
    {
        e.upwindElevationDiff = mTerrain.elevation[cell] - mTerrain.elevation[up];   // signed; 0 with no upwind cell
        if (e.windSpeed > 0.0f && mTerrain.elevation[up] < mTerrain.elevation[cell])
        {
            e.orographicLiftApplies = true;
            const float factor = mOrographicFactor ? mOrographicFactor[cell] : 1.0f;
            e.orographicGain = e.upwindElevationDiff * factor;
        }
    }

    e.distanceToWater = DistanceToWater(cell);
    return e;
}

}  // namespace Weather
}  // namespace CoW
