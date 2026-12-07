// Weather testbed storm tracker and dry spells (Feature 2, pure helpers).
// Spec: docs/specs/applications/cow/systems/weathertestbed/weather-checks.md ("Helpers (pure)", AC 4).
#pragma once

#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DraoiHexWorldSimRunner/WorldSimTrace.h>
#include <Shared/Weather/Debug/IPrecipitationHistory.h>

#include <cstdint>
#include <vector>

namespace CoW {
namespace WeatherTestbed {

constexpr float    kStormPressure = 0.3f;    // a cell is stormy below this (StormDetector's default)
constexpr uint32_t kStormLinkSteps = 6;      // clusters link week to week within this many hex steps
constexpr uint32_t kStormMaxGapWeeks = 1;    // a track survives this many missing weeks; one more starts a new track
constexpr float    kDryThreshold = 0.02f;    // precipitation strictly below this is dry (DroughtDetector's rule)

// One week of a track: the cluster centroid snapped to a cell.
struct StormTrackPoint
{
    uint32_t week = 0;   // 1-based
    uint32_t cell = 0;
};

// Depth-weighted centroid of one cluster, snapped to the nearest cell (ties to the lowest index). The weight of a
// cell is its storm depth (stormPressure - pressure), so the deepest cells dominate; a cluster whose weights sum to
// zero uses equal weights. `cells` are the cluster's cells.
uint32_t StormCentroidCell(const uint32_t* cells, uint32_t count, const float* pressure, uint32_t width, uint32_t height,
                           float stormPressure = kStormPressure);

// Follows storm clusters across weeks. Feed AddWeek once per week in ascending order.
class StormTracker
{
public:
    StormTracker(uint32_t width, uint32_t height, float stormPressure = kStormPressure);

    // `pressure` has width*height entries. Clusters come from CoW::Weather::StormDetector::FindRegions.
    void AddWeek(uint32_t week, const float* pressure);

    // Tracks in order of first appearance; the id of track i is i + 1. Points ascend by week.
    uint32_t                TrackCount() const { return static_cast<uint32_t>(mTracks.size()); }
    uint32_t                TrackId(uint32_t track) const { return track + 1u; }
    uint32_t                PointCount(uint32_t track) const { return static_cast<uint32_t>(mTracks[track].size()); }
    const StormTrackPoint&  Point(uint32_t track, uint32_t i) const { return mTracks[track][i]; }

private:
    uint32_t mWidth;
    uint32_t mHeight;
    float    mStormPressure;
    Dia::Core::Containers::DynamicArray<uint32_t>   mNeighbours;   // cellCount * 6, kNoCell off the grid
    std::vector<std::vector<StormTrackPoint>> mTracks;   // private storage only; the public API is POD accessors
};

// Tracks the whole trace into `tracker` (a fresh StormTracker of the same width and height): reads layer
// weather.pressure of weeks 1..WeekCount(). Returns false (nothing added) when the layer is missing in any week or
// width*height differs from the trace's cell count.
bool TrackStorms(const Draoi::HexWorld::SimRunner::IWorldSimTrace& trace, uint32_t width, uint32_t height,
                 StormTracker& tracker);

// IPrecipitationHistory over weather.precipitation of weeks 1..newestWeek of a trace (weeksAgo 0 = newestWeek).
class TracePrecipitationHistory final : public CoW::Weather::IPrecipitationHistory
{
public:
    TracePrecipitationHistory(const Draoi::HexWorld::SimRunner::IWorldSimTrace& trace, uint32_t newestWeek);

    bool     IsTracked() const override;
    uint32_t RetainedWeeks() const override;
    uint32_t CellCount() const override;
    bool     ReadWeek(uint32_t weeksAgo, float* out, uint32_t n) const override;

private:
    const Draoi::HexWorld::SimRunner::IWorldSimTrace& mTrace;
    uint32_t mNewest;
};

// Dry spell of one region of the trace's region map.
struct DrySpellRegion
{
    uint32_t region = 0;
    uint32_t cellCount = 0;       // 0 = empty band: no cell belongs to the region
    uint32_t currentWeeks = 0;    // weeks up to the last week with at least one cell dry in every one of them
    uint32_t longestWeeks = 0;    // maximum of that over all weeks
    uint32_t longestEndWeek = 0;  // first week at which longestWeeks was reached (0 when longestWeeks is 0)
};

enum class DrySpellStatus : uint8_t { Ok = 0, NoPrecipitation, NoWeeks };

// Per region, the consecutive-dry-week counter, built on CoW::Weather::DroughtDetector (dry = precipitation strictly
// below dryThreshold). A region is in a spell of N weeks at week W while at least one of its cells was dry in each of
// the last N weeks (the detector's own definition). Regions 0..Regions().RegionCount()-1 are all reported, ascending;
// the first 255 are checked (the detector's region ids are 8 bit and 0 means none).
DrySpellStatus ComputeDrySpells(const Draoi::HexWorld::SimRunner::IWorldSimTrace& trace,
                                Dia::Core::Containers::DynamicArray<DrySpellRegion>& out,
                                float dryThreshold = kDryThreshold);

}  // namespace WeatherTestbed
}  // namespace CoW
