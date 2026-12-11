// Test builder: a trace whose per-week values a test states for named cell sets.
// Unscripted cells read kDefaultValue (0.0f). Has() is false only for removed layers/weeks, weeks past WeekCount(),
// or layer ids the trace was not built with.
#pragma once

#include <DraoiHexWorldSimRunner/Testing/InMemoryWorldView.h>
#include <DraoiHexWorldSimRunner/WorldSimTrace.h>

#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <string>
#include <vector>

namespace Draoi::HexWorld::SimRunner::Testing
{
    class ScriptedTrace final : public IWorldSimTrace
    {
    public:
        static constexpr float kDefaultValue = 0.0f;

        // Default layers: test.a, test.b, test.c, test.d.
        ScriptedTrace(uint32_t cellCount, uint32_t weeks)
            : ScriptedTrace(cellCount, weeks, {"test.a", "test.b", "test.c", "test.d"}) {}

        ScriptedTrace(uint32_t cellCount, uint32_t weeks, std::initializer_list<const char*> layerNames)
            : mCellCount(cellCount), mWeeks(weeks), mWorld(cellCount)
        {
            for (const char* name : layerNames)
            {
                mIds.push_back(LayerId(name));
                mNames.push_back(name);
                mValues.emplace_back(static_cast<size_t>(cellCount) * weeks, kDefaultValue);
                mHas.emplace_back(weeks, true);
            }
            mRegions.mRegionOf.assign(cellCount, 0);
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

        ScriptedTrace& Set(LayerId layer, const std::string& set, uint32_t week, float value)
        {
            return SetRange(layer, set, week, week, value);
        }
        ScriptedTrace& SetRange(LayerId layer, const std::string& set, uint32_t firstWeek, uint32_t lastWeek, float value)
        {
            for (uint32_t w = firstWeek; w <= lastWeek; ++w) Write(layer, set, w, value);
            return *this;
        }
        // Linear ramp from `from` at firstWeek to `to` at lastWeek (inclusive).
        ScriptedTrace& Ramp(LayerId layer, const std::string& set, uint32_t firstWeek, uint32_t lastWeek, float from, float to)
        {
            for (uint32_t w = firstWeek; w <= lastWeek; ++w)
            {
                const double t = (lastWeek == firstWeek) ? 1.0 : double(w - firstWeek) / double(lastWeek - firstWeek);
                Write(layer, set, w, static_cast<float>(double(from) + (double(to) - double(from)) * t));
            }
            return *this;
        }

        // Has() false for the layer in every week.
        ScriptedTrace& RemoveLayer(LayerId layer)
        {
            const int i = IndexOf(layer);
            if (i >= 0) mHas[i].assign(mWeeks, false);
            return *this;
        }
        // Has() false for one layer in one week.
        ScriptedTrace& RemoveWeek(LayerId layer, uint32_t week)
        {
            const int i = IndexOf(layer);
            if (i >= 0 && week >= 1 && week <= mWeeks) mHas[i][week - 1] = false;
            return *this;
        }
        // Drop every week after `weeks`.
        ScriptedTrace& Truncate(uint32_t weeks)
        {
            if (weeks >= mWeeks) return *this;
            for (size_t l = 0; l < mValues.size(); ++l)
            {
                mValues[l].resize(static_cast<size_t>(mCellCount) * weeks);
                mHas[l].resize(weeks);
            }
            mWeeks = weeks;
            return *this;
        }
        // Move one value up by exactly one ULP.
        ScriptedTrace& Perturb(LayerId layer, uint32_t week, uint32_t cell)
        {
            const int i = IndexOf(layer);
            if (i < 0) return *this;
            float& v = mValues[i][Index(week, cell)];
            v = std::nextafter(v, INFINITY);
            return *this;
        }
        ScriptedTrace& SetRegion(uint32_t cell, uint32_t region)
        {
            mRegions.mRegionOf[cell] = region;
            if (region + 1 > mRegions.mCount) mRegions.mCount = region + 1;
            return *this;
        }
        InMemoryWorldView& MutableWorld() { return mWorld; }

        // IWorldSimTrace
        Dia::Core::StringCRC SimKind() const override { return Dia::Core::StringCRC("sim.scripted"); }
        uint32_t WeekCount() const override { return mWeeks; }
        bool Has(LayerId layer, uint32_t week) const override
        {
            const int i = IndexOf(layer);
            return i >= 0 && week >= 1 && week <= mWeeks && mHas[i][week - 1];
        }
        float Cell(LayerId layer, uint32_t week, uint32_t cell) const override
        {
            const int i = IndexOf(layer);
            if (i < 0 || week < 1 || week > mWeeks || cell >= mCellCount) return kDefaultValue;
            return mValues[i][Index(week, cell)];
        }
        const char* LayerName(LayerId layer) const override
        {
            const int i = IndexOf(layer);
            return i >= 0 ? mNames[i].c_str() : "?";
        }
        const IWorldView& World() const override { return mWorld; }
        const IRegionMap& Regions() const override { return mRegions; }

    private:
        class Regions_ final : public IRegionMap
        {
        public:
            uint32_t RegionCount() const override { return mCount; }
            uint32_t RegionOf(uint32_t cell) const override { return cell < mRegionOf.size() ? mRegionOf[cell] : 0; }
            uint32_t mCount = 1;
            std::vector<uint32_t> mRegionOf;
        };

        int IndexOf(const LayerId& layer) const
        {
            for (size_t i = 0; i < mIds.size(); ++i)
                if (mIds[i] == layer) return static_cast<int>(i);
            return -1;
        }
        size_t Index(uint32_t week, uint32_t cell) const { return static_cast<size_t>(week - 1) * mCellCount + cell; }
        void Write(const LayerId& layer, const std::string& set, uint32_t week, float value)
        {
            const int i = IndexOf(layer);
            if (i < 0 || week < 1 || week > mWeeks) return;
            for (uint32_t c : mSets.at(set))
                if (c < mCellCount) mValues[i][Index(week, c)] = value;
        }

        uint32_t mCellCount;
        uint32_t mWeeks;
        std::vector<LayerId>      mIds;
        std::vector<std::string>  mNames;
        std::vector<std::vector<float>> mValues;
        std::vector<std::vector<bool>>  mHas;
        std::map<std::string, std::vector<uint32_t>> mSets;
        Regions_ mRegions;
        InMemoryWorldView mWorld;
    };
}
