#include <Modules/WeatherDebug/WeatherLayerSource.h>

#include <cmath>

namespace CoW {
namespace WeatherDebug {

const char* WeatherFieldName(WeatherField field)
{
    namespace FN = Weather::FieldName;
    switch (field)
    {
    case WeatherField::Moisture:        return FN::kMoisture;
    case WeatherField::Pressure:        return FN::kPressure;
    case WeatherField::Temperature:     return FN::kTemperature;
    case WeatherField::Precipitation:   return FN::kPrecipitation;
    case WeatherField::SnowPack:        return FN::kSnowPack;
    case WeatherField::CloudCover:      return FN::kCloudCover;
    case WeatherField::WaterToGround:   return FN::kWaterToGround;
    case WeatherField::WindDirection:   return FN::kWindDirection;
    case WeatherField::WindSpeed:       return FN::kWindSpeed;
    case WeatherField::PressureAnomaly: return FN::kPressureAnomaly;
    case WeatherField::ClimateOffset:   return FN::kClimateOffset;
    case WeatherField::WindEast:        return FN::kWindEast;
    case WeatherField::WindNorth:       return FN::kWindNorth;
    default:                            return "";
    }
}

namespace {
const float* Data(const Dia::Core::Containers::DynamicArray<float>& a)
{
    return a.Size() > 0 ? &a[0u] : nullptr;
}
}

// Recomputes the derived arrays when the committed data changed: the stage's commit counter moved, a different sim
// is readable (spin-up finished, a new world) or the cell count changed. Cheap compare otherwise.
void StageLayerSource::Sync() const
{
    const Weather::WeatherSnapshot snap = mStage.GetSnapshot();
    const uint64_t commits = mStage.CommitCount();
    if (snap.fields == mFields && snap.cellCount == mCellCount && commits == mCommitCount) { return; }

    mFields = snap.fields;
    mCellCount = snap.fields != nullptr ? snap.cellCount : 0;
    mCommitCount = commits;
    ++mVersion;

    mWindEast.assign(mCellCount, 0.0f);
    mWindNorth.assign(mCellCount, 0.0f);
    // climate_offset: the latched climate-cycle tempOffset is Feature 8's and is not built, so no cycle is ever active
    // and the layer is all zero. When Feature 8 lands, read the latched offset here instead.
    mZeros.assign(mCellCount, 0.0f);
    if (mFields == nullptr) { return; }
    for (uint32_t c = 0; c < mCellCount; ++c)
    {
        const float speed = mFields->windSpeed[c];
        const float dir = mFields->windDirection[c];   // counter-clockwise on screen, radians, 0 = east
        mWindEast[c] = speed * std::cos(dir);
        mWindNorth[c] = speed * std::sin(dir);
    }
}

uint32_t StageLayerSource::CellCount() const
{
    Sync();
    return mCellCount;
}

uint64_t StageLayerSource::Version() const
{
    Sync();
    return mVersion;
}

const float* StageLayerSource::Field(WeatherField field) const
{
    Sync();
    if (mFields == nullptr || mCellCount == 0) { return nullptr; }
    switch (field)
    {
    case WeatherField::Moisture:        return Data(mFields->moisture);
    case WeatherField::Pressure:        return Data(mFields->pressure);
    case WeatherField::Temperature:     return Data(mFields->temperature);
    case WeatherField::Precipitation:   return Data(mFields->precipitation);
    case WeatherField::SnowPack:        return Data(mFields->snowPack);
    case WeatherField::CloudCover:      return Data(mFields->cloudCover);
    case WeatherField::WaterToGround:   return Data(mFields->waterToGround);
    case WeatherField::WindDirection:   return Data(mFields->windDirection);
    case WeatherField::WindSpeed:       return Data(mFields->windSpeed);
    case WeatherField::PressureAnomaly: return Data(mFields->pressureAnomaly);
    case WeatherField::ClimateOffset:   return mZeros.data();
    case WeatherField::WindEast:        return mWindEast.data();
    case WeatherField::WindNorth:       return mWindNorth.data();
    default:                            return nullptr;
    }
}

} // namespace WeatherDebug
} // namespace CoW
