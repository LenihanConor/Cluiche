// Weather testbed test builder (Feature 2): a trace whose per-week values a test states for named cell sets.
// Unscripted cells read kDefaultValue (0.0f). Has() is false only for removed layers/weeks or weeks past WeekCount().
#pragma once

#include <Shared/Weather/WeatherTestbed/WeatherTrace.h>

#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace CoW {
namespace WeatherTestbed {

class ScriptedTrace final : public IWeatherTrace
{
public:
    static constexpr float kDefaultValue = 0.0f;

    ScriptedTrace(uint32_t cellCount, uint32_t weeks)
        : mCellCount(cellCount), mWeeks(weeks)
    {
        for (uint32_t l = 0; l < kWeatherLayerCount; ++l)
        {
            mValues[l].assign(static_cast<size_t>(cellCount) * weeks, kDefaultValue);
            mHas[l].assign(weeks, true);
        }
        mRegions.mRegionOf.assign(cellCount, 0);
        mTerrain.width = cellCount;
        mTerrain.height = 1;
        mTerrain.elevation.Reserve(cellCount);
        mTerrain.latitude.Reserve(cellCount);
        mTerrain.waterSource.Reserve(cellCount);
        mTerrain.biome.Reserve(cellCount);
        for (uint32_t i = 0; i < cellCount; ++i)
        {
            mTerrain.elevation.Add(0.0f);
            mTerrain.latitude.Add(0.0f);
            mTerrain.waterSource.Add(Draoi::HexWorld::WaterSource());
            mTerrain.biome.Add(Draoi::HexWorld::BiomeIndex());
        }
    }

    // Named cell sets.
    ScriptedTrace& DefineCells(const std::string& name, std::vector<uint32_t> cells)
    {
        mSets[name] = std::move(cells);
        return *this;
    }
    ScriptedTrace& DefineCellRange(const std::string& name, uint32_t firstCell, uint32_t count)
    {
        std::vector<uint32_t> cells;
        for (uint32_t i = 0; i < count; ++i) cells.push_back(firstCell + i);
        mSets[name] = std::move(cells);
        return *this;
    }
    const std::vector<uint32_t>& Cells(const std::string& name) const { return mSets.at(name); }

    // Set one week.
    ScriptedTrace& Set(WeatherLayer layer, const std::string& set, uint32_t week, float value)
    {
        return SetRange(layer, set, week, week, value);
    }
    // Set an inclusive range of weeks to one value.
    ScriptedTrace& SetRange(WeatherLayer layer, const std::string& set, uint32_t firstWeek, uint32_t lastWeek, float value)
    {
        for (uint32_t w = firstWeek; w <= lastWeek; ++w) Write(layer, set, w, value);
        return *this;
    }
    // Linear ramp from `from` at firstWeek to `to` at lastWeek (inclusive).
    ScriptedTrace& Ramp(WeatherLayer layer, const std::string& set, uint32_t firstWeek, uint32_t lastWeek, float from, float to)
    {
        for (uint32_t w = firstWeek; w <= lastWeek; ++w)
        {
            const double t = (lastWeek == firstWeek) ? 1.0 : double(w - firstWeek) / double(lastWeek - firstWeek);
            Write(layer, set, w, static_cast<float>(double(from) + (double(to) - double(from)) * t));
        }
        return *this;
    }

    // Has() false for the layer in every week.
    ScriptedTrace& RemoveLayer(WeatherLayer layer)
    {
        mHas[static_cast<uint32_t>(layer)].assign(mWeeks, false);
        return *this;
    }
    // Has() false for one layer in one week.
    ScriptedTrace& RemoveWeek(WeatherLayer layer, uint32_t week)
    {
        if (week >= 1 && week <= mWeeks) mHas[static_cast<uint32_t>(layer)][week - 1] = false;
        return *this;
    }
    // Drop every week after `weeks`.
    ScriptedTrace& Truncate(uint32_t weeks)
    {
        if (weeks >= mWeeks) return *this;
        for (uint32_t l = 0; l < kWeatherLayerCount; ++l)
        {
            mValues[l].resize(static_cast<size_t>(mCellCount) * weeks);
            mHas[l].resize(weeks);
        }
        mWeeks = weeks;
        return *this;
    }
    // Move one value up by exactly one ULP.
    ScriptedTrace& Perturb(WeatherLayer layer, uint32_t week, uint32_t cell)
    {
        float& v = mValues[static_cast<uint32_t>(layer)][Index(week, cell)];
        v = std::nextafter(v, INFINITY);
        return *this;
    }
    ScriptedTrace& SetRegion(uint32_t cell, uint32_t region)
    {
        mRegions.mRegionOf[cell] = region;
        if (region + 1 > mRegions.mCount) mRegions.mCount = region + 1;
        return *this;
    }
    Draoi::HexWorld::Weather::WeatherTerrain& MutableTerrain() { return mTerrain; }

    // IWeatherTrace
    uint32_t WeekCount() const override { return mWeeks; }
    bool Has(WeatherLayer layer, uint32_t week) const override
    {
        return week >= 1 && week <= mWeeks && mHas[static_cast<uint32_t>(layer)][week - 1];
    }
    float Cell(WeatherLayer layer, uint32_t week, uint32_t cell) const override
    {
        if (week < 1 || week > mWeeks || cell >= mCellCount) return kDefaultValue;
        return mValues[static_cast<uint32_t>(layer)][Index(week, cell)];
    }
    const Draoi::HexWorld::Weather::WeatherTerrain&    Terrain() const override { return mTerrain; }
    const IRegionMap&                                  Regions() const override { return mRegions; }
    const Draoi::HexWorld::Weather::WeatherParameters& Parameters() const override { return mParameters; }

private:
    class Regions_ final : public IRegionMap
    {
    public:
        uint32_t RegionCount() const override { return mCount; }
        uint32_t RegionOf(uint32_t cell) const override { return cell < mRegionOf.size() ? mRegionOf[cell] : 0; }
        uint32_t mCount = 1;
        std::vector<uint32_t> mRegionOf;
    };

    size_t Index(uint32_t week, uint32_t cell) const { return static_cast<size_t>(week - 1) * mCellCount + cell; }
    void Write(WeatherLayer layer, const std::string& set, uint32_t week, float value)
    {
        if (week < 1 || week > mWeeks) return;
        for (uint32_t c : mSets.at(set))
            if (c < mCellCount) mValues[static_cast<uint32_t>(layer)][Index(week, c)] = value;
    }

    uint32_t mCellCount;
    uint32_t mWeeks;
    std::vector<float> mValues[kWeatherLayerCount];
    std::vector<bool>  mHas[kWeatherLayerCount];
    std::map<std::string, std::vector<uint32_t>> mSets;
    Regions_ mRegions;
    Draoi::HexWorld::Weather::WeatherTerrain mTerrain;
    Draoi::HexWorld::Weather::WeatherParameters mParameters;
};

}  // namespace WeatherTestbed
}  // namespace CoW
