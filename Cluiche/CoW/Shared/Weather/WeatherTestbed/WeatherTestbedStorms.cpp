#include <Shared/Weather/WeatherTestbed/WeatherTestbedStorms.h>

#include <Shared/Weather/Debug/DroughtDetector.h>
#include <Shared/Weather/Debug/StormDetector.h>
#include <Shared/Weather/WeatherTestbed/WeatherLayerIds.h>

#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DraoiHexWorld/CellVocabulary.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace CoW {
namespace WeatherTestbed {

namespace {

using Draoi::HexWorld::SimRunner::IWorldSimTrace;
using Dia::Geometry2D::HexTopology;
using Dia::Geometry2D::kNoCell;

constexpr double kSqrt3 = 1.7320508075688772;
constexpr double kTieEpsilon = 1e-9;

// Centre of a flat-top odd-q cell in world space (size 1), the same layout as HexTopology::CellCenter in double.
void CenterOf(uint32_t cell, uint32_t width, double& x, double& y)
{
    const uint32_t col = cell % width;
    const uint32_t row = cell / width;
    x = 1.5 * double(col);
    y = kSqrt3 * (double(row) + 0.5 * double(col & 1u));
}

}  // namespace

uint32_t StormCentroidCell(const uint32_t* cells, uint32_t count, const float* pressure, uint32_t width, uint32_t height,
                           float stormPressure)
{
    if (count == 0 || width == 0 || height == 0) { return kNoCell; }
    // Weight = storm depth (threshold - pressure), so the deepest cells (the core) dominate the centre.
    auto depth = [&](uint32_t cell) { return std::max(0.0, double(stormPressure) - double(pressure[cell])); };
    double sumW = 0.0;
    for (uint32_t i = 0; i < count; ++i) { sumW += depth(cells[i]); }
    const bool equal = !(sumW > 0.0);
    double cx = 0.0, cy = 0.0, total = 0.0;
    for (uint32_t i = 0; i < count; ++i)
    {
        const double w = equal ? 1.0 : depth(cells[i]);
        double x, y;
        CenterOf(cells[i], width, x, y);
        cx += w * x;
        cy += w * y;
        total += w;
    }
    cx /= total;
    cy /= total;

    // Nearest cell: a bounded window around the centroid, scanned in ascending index so the first of a tie wins.
    const int col0 = static_cast<int>(std::lround(cx / 1.5));
    const int row0 = static_cast<int>(std::floor(cy / kSqrt3));
    const int c0 = std::max(0, col0 - 2), c1 = std::min(int(width) - 1, col0 + 2);
    const int r0 = std::max(0, row0 - 2), r1 = std::min(int(height) - 1, row0 + 2);
    uint32_t best = kNoCell;
    double bestD = 0.0;
    for (int r = r0; r <= r1; ++r)
    {
        for (int c = c0; c <= c1; ++c)
        {
            const uint32_t cell = uint32_t(r) * width + uint32_t(c);
            double x, y;
            CenterOf(cell, width, x, y);
            const double d = (x - cx) * (x - cx) + (y - cy) * (y - cy);
            if (best == kNoCell || d < bestD - kTieEpsilon) { best = cell; bestD = d; }
        }
    }
    if (best == kNoCell)
    {
        // Window fell off the grid; fall back to the whole grid.
        for (uint32_t cell = 0; cell < width * height; ++cell)
        {
            double x, y;
            CenterOf(cell, width, x, y);
            const double d = (x - cx) * (x - cx) + (y - cy) * (y - cy);
            if (best == kNoCell || d < bestD - kTieEpsilon) { best = cell; bestD = d; }
        }
    }
    return best;
}

StormTracker::StormTracker(uint32_t width, uint32_t height, float stormPressure)
    : mWidth(width), mHeight(height), mStormPressure(stormPressure)
{
    HexTopology topo(static_cast<int>(width), static_cast<int>(height));
    const uint32_t n = width * height;
    mNeighbours.Reserve(n * 6u);
    for (uint32_t c = 0; c < n; ++c)
    {
        for (uint32_t d = 0; d < Dia::Geometry2D::kHexDirections; ++d) { mNeighbours.Add(topo.NeighbourAt(c, d)); }
    }
}

void StormTracker::AddWeek(uint32_t week, const float* pressure)
{
    const uint32_t n = mWidth * mHeight;
    if (n == 0) { return; }

    // The clusters come from the existing detector; their cells are re-collected from each anchor for the centroid.
    std::vector<CoW::Weather::StormRegion> regions;
    CoW::Weather::StormDetector::FindRegions(regions, pressure, n ? &mNeighbours[0u] : nullptr, n, mWidth, mStormPressure);

    std::vector<uint32_t> centroid;
    std::vector<uint8_t>  seen(n, 0);
    std::vector<uint32_t> cells, stack;
    for (const CoW::Weather::StormRegion& region : regions)
    {
        cells.clear();
        stack.clear();
        stack.push_back(region.anchor);
        seen[region.anchor] = 1;
        while (!stack.empty())
        {
            const uint32_t c = stack.back();
            stack.pop_back();
            cells.push_back(c);
            for (uint32_t d = 0; d < 6; ++d)
            {
                const uint32_t nb = mNeighbours[c * 6u + d];
                if (nb == kNoCell || seen[nb] || !(pressure[nb] < mStormPressure)) { continue; }
                seen[nb] = 1;
                stack.push_back(nb);
            }
        }
        centroid.push_back(StormCentroidCell(cells.data(), uint32_t(cells.size()), pressure, mWidth, mHeight, mStormPressure));
    }

    // Link by nearest centroid within kStormLinkSteps; one cluster per track, shortest links first
    // (ties: lower track, then lower cluster).
    HexTopology topo(static_cast<int>(mWidth), static_cast<int>(mHeight));
    const uint32_t trackCount = TrackCount();
    std::vector<uint8_t> trackTaken(trackCount, 0), clusterTaken(centroid.size(), 0);
    for (;;)
    {
        uint32_t bestDist = kStormLinkSteps + 1, bestTrack = 0, bestCluster = 0;
        for (uint32_t t = 0; t < trackCount; ++t)
        {
            if (trackTaken[t]) { continue; }
            const StormTrackPoint& last = mTracks[t].back();
            if (last.week >= week || week - last.week > kStormMaxGapWeeks + 1) { continue; }
            for (uint32_t k = 0; k < centroid.size(); ++k)
            {
                if (clusterTaken[k]) { continue; }
                const uint32_t dist = HexTopology::Distance(topo.ToCoord(last.cell), topo.ToCoord(centroid[k]));
                if (dist < bestDist) { bestDist = dist; bestTrack = t; bestCluster = k; }
            }
        }
        if (bestDist > kStormLinkSteps) { break; }
        trackTaken[bestTrack] = 1;
        clusterTaken[bestCluster] = 1;
        StormTrackPoint p;
        p.week = week;
        p.cell = centroid[bestCluster];
        mTracks[bestTrack].push_back(p);
    }
    for (uint32_t k = 0; k < centroid.size(); ++k)
    {
        if (clusterTaken[k]) { continue; }
        StormTrackPoint p;
        p.week = week;
        p.cell = centroid[k];
        mTracks.push_back(std::vector<StormTrackPoint>(1, p));
    }
}

bool TrackStorms(const IWorldSimTrace& trace, uint32_t width, uint32_t height,
                 StormTracker& tracker)
{
    const uint32_t n = width * height;
    if (trace.World().CellCount() != n) { return false; }
    const auto layer = IdOf(WeatherLayer::Pressure);
    const uint32_t weeks = trace.WeekCount();
    for (uint32_t w = 1; w <= weeks; ++w)
    {
        if (!trace.Has(layer, w)) { return false; }
    }
    std::vector<float> pressure(n);
    for (uint32_t w = 1; w <= weeks; ++w)
    {
        for (uint32_t c = 0; c < n; ++c) { pressure[c] = trace.Cell(layer, w, c); }
        tracker.AddWeek(w, pressure.data());
    }
    return true;
}

TracePrecipitationHistory::TracePrecipitationHistory(const IWorldSimTrace& trace, uint32_t newestWeek)
    : mTrace(trace), mNewest(newestWeek)
{
}

bool TracePrecipitationHistory::IsTracked() const
{
    if (mNewest == 0 || mNewest > mTrace.WeekCount()) { return false; }
    const auto layer = IdOf(WeatherLayer::Precipitation);
    for (uint32_t w = 1; w <= mNewest; ++w)
    {
        if (!mTrace.Has(layer, w)) { return false; }
    }
    return true;
}

uint32_t TracePrecipitationHistory::RetainedWeeks() const { return IsTracked() ? mNewest : 0u; }

uint32_t TracePrecipitationHistory::CellCount() const { return mTrace.World().CellCount(); }

bool TracePrecipitationHistory::ReadWeek(uint32_t weeksAgo, float* out, uint32_t n) const
{
    if (!IsTracked() || weeksAgo >= mNewest || n != CellCount()) { return false; }
    const auto layer = IdOf(WeatherLayer::Precipitation);
    const uint32_t week = mNewest - weeksAgo;
    for (uint32_t c = 0; c < n; ++c) { out[c] = mTrace.Cell(layer, week, c); }
    return true;
}

DrySpellStatus ComputeDrySpells(const IWorldSimTrace& trace, Dia::Core::Containers::DynamicArray<DrySpellRegion>& out,
                                float dryThreshold)
{
    out.RemoveAll();
    const uint32_t weeks = trace.WeekCount();
    if (weeks == 0) { return DrySpellStatus::NoWeeks; }
    if (!TracePrecipitationHistory(trace, weeks).IsTracked()) { return DrySpellStatus::NoPrecipitation; }

    const uint32_t cells = trace.World().CellCount();
    const uint32_t regionCount = trace.Regions().RegionCount();
    // The detector's region ids are 8 bit and 0 means none, so region r is checked as r + 1 (r < 255).
    std::vector<Draoi::HexWorld::RegionId> ids(cells, Draoi::HexWorld::kNoRegion);
    std::vector<uint32_t> cellTally(regionCount, 0);
    for (uint32_t c = 0; c < cells; ++c)
    {
        const uint32_t r = trace.Regions().RegionOf(c);
        if (r < regionCount) { ++cellTally[r]; }
        if (r < 255u) { ids[c] = static_cast<Draoi::HexWorld::RegionId>(r + 1u); }
    }

    std::vector<uint32_t> current(regionCount, 0), longest(regionCount, 0), longestEnd(regionCount, 0);
    CoW::Weather::DroughtDetector detector(cells);
    for (uint32_t w = 1; w <= weeks; ++w)
    {
        const TracePrecipitationHistory history(trace, w);
        uint32_t maxPrev = 0;
        for (uint32_t r = 0; r < regionCount; ++r) { maxPrev = std::max(maxPrev, current[r]); }
        std::vector<uint32_t> next(regionCount, 0);
        // A spell lengthens by at most one week, so try the longest possible window first and walk down.
        for (uint32_t n = std::min(maxPrev + 1u, w); n >= 1; --n)
        {
            if (detector.Detect(history, ids.data(), n, dryThreshold) != CoW::Weather::DroughtError::None)
            {
                return DrySpellStatus::NoPrecipitation;
            }
            for (uint32_t i = 0; i < detector.RegionCount(); ++i)
            {
                const CoW::Weather::DroughtRegion& dr = detector.Region(i);
                if (dr.count == 0 || dr.region == Draoi::HexWorld::kNoRegion) { continue; }
                const uint32_t r = uint32_t(dr.region) - 1u;
                if (r < regionCount && next[r] == 0) { next[r] = n; }
            }
        }
        current = next;
        for (uint32_t r = 0; r < regionCount; ++r)
        {
            if (current[r] > longest[r]) { longest[r] = current[r]; longestEnd[r] = w; }
        }
    }

    out.Reserve(regionCount);
    for (uint32_t r = 0; r < regionCount; ++r)
    {
        DrySpellRegion region;
        region.region = r;
        region.cellCount = cellTally[r];
        region.currentWeeks = current[r];
        region.longestWeeks = longest[r];
        region.longestEndWeek = longestEnd[r];
        out.Add(region);
    }
    return DrySpellStatus::Ok;
}

}  // namespace WeatherTestbed
}  // namespace CoW
