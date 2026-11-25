// A4 weather-debug Task 11: the read-only view of the committed weather arrays that the cell layers and the
// WorldCellFields slot 'weather' read from. SimPU only. Committed state only: nothing here touches the working set.
#pragma once

#include <Shared/Weather/Debug/ExplainCell.h>
#include <Shared/Weather/WeatherStage.h>

#include <cstdint>
#include <vector>

namespace CoW {
namespace WeatherDebug {

// The thirteen per-cell arrays a reader can ask for: the ten committed sim arrays, the latched climate offset, and the
// two wind components. Order is not significant; use WeatherFieldName for the snake_case name.
enum class WeatherField : uint8_t
{
    Moisture, Pressure, Temperature, Precipitation, SnowPack, CloudCover, WaterToGround,
    WindDirection, WindSpeed, PressureAnomaly,
    ClimateOffset, WindEast, WindNorth,
    Count
};
constexpr uint32_t kWeatherFieldCount = static_cast<uint32_t>(WeatherField::Count);

// The snake_case name (the Weather::FieldName constant, so the list exists once).
const char* WeatherFieldName(WeatherField field);

class IWeatherLayerSource
{
public:
    virtual ~IWeatherLayerSource() {}
    // Active cell count; 0 before the first world is ready.
    virtual uint32_t CellCount() const = 0;
    // The committed array, CellCount() entries; null when CellCount() is 0.
    virtual const float* Field(WeatherField field) const = 0;
    // Changes when the committed values change (a commit, a restore, a preset, a new sim) and at no other time.
    virtual uint64_t Version() const = 0;
};

// The production source over WeatherStage. The wind components are derived from the committed speed and direction
// the first time they are read after the stage's commit counter moves (SimPU, so a reader never sees stale ones);
// climate_offset reads zeros until the climate cycles (Feature 8) exist. Not thread-safe: SimPU only.
class StageLayerSource : public IWeatherLayerSource
{
public:
    explicit StageLayerSource(const Weather::WeatherStage& stage) : mStage(stage) {}

    uint32_t CellCount() const override;
    const float* Field(WeatherField field) const override;
    uint64_t Version() const override;

private:
    void Sync() const;

    const Weather::WeatherStage& mStage;
    mutable const Draoi::HexWorld::Weather::WeatherFields* mFields = nullptr;
    mutable uint32_t mCellCount = 0;
    mutable uint64_t mCommitCount = 0;
    mutable uint64_t mVersion = 1;
    mutable std::vector<float> mWindEast, mWindNorth, mZeros;
};

} // namespace WeatherDebug
} // namespace CoW
