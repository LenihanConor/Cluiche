#include <Testbeds/WeatherTestbed/WeatherTestbedChecksT3.h>

#include <Testbeds/WeatherTestbed/WeatherTestbedStorms.h>
#include <Testbeds/WeatherTestbed/WeatherTestbedReopen.h>

#include <DiaGeometry2D/Grid/HexTopology.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

namespace CoW {
namespace WeatherTestbed {

namespace {

using namespace Draoi::HexWorld::SimRunner;
using Dia::Geometry2D::HexTopology;
using Dia::Geometry2D::kNoCell;

constexpr double kPi = 3.14159265358979323846;
constexpr double kAngleEpsilonDeg = 1e-3;   // float rounding of the wind angle at the +-60 boundary

CheckResult BaseResult(const ICheck& c)
{
    CheckResult r;
    r.id = c.Id();
    r.test = c.Test();
    r.kind = c.Kind();
    r.measured = std::numeric_limits<double>::quiet_NaN();
    return r;
}

void Detail(CheckResult& r, const char* fmt, double a = 0.0, double b = 0.0, double c = 0.0)
{
    char buf[256];
    std::snprintf(buf, sizeof(buf), fmt, a, b, c);
    r.detail.SetText(buf);
}

CheckResult Finish(CheckResult r, CheckState state, const char* detail, double a = 0.0, double b = 0.0, double c = 0.0)
{
    r.state = state;
    Detail(r, detail, a, b, c);
    if (state == CheckState::Fail && r.kind == CheckKind::Hard) { r.reopenSection.SetText(Reopen::kA4S2); }
    return r;
}

struct Cluster
{
    uint32_t centroid = kNoCell;
    float    minPressure = 0.0f;
    uint32_t size = 0;
};

// Connected cells with pressure < kStormPressure in ascending first-cell order; clusterOf gets the cluster index per cell
// (-1 = not stormy).
std::vector<Cluster> ClustersOf(const std::vector<float>& pressure, const HexTopology& topo, uint32_t width,
                                uint32_t height, std::vector<int>& clusterOf)
{
    const uint32_t n = width * height;
    clusterOf.assign(n, -1);
    std::vector<Cluster> out;
    std::vector<uint32_t> cells, stack;
    for (uint32_t start = 0; start < n; ++start)
    {
        if (clusterOf[start] != -1 || !(pressure[start] < kStormPressure)) { continue; }
        const int id = static_cast<int>(out.size());
        cells.clear();
        stack.assign(1, start);
        clusterOf[start] = id;
        float minP = pressure[start];
        while (!stack.empty())
        {
            const uint32_t c = stack.back();
            stack.pop_back();
            cells.push_back(c);
            minP = std::min(minP, pressure[c]);
            for (uint32_t d = 0; d < 6; ++d)
            {
                const uint32_t nb = topo.NeighbourAt(c, d);
                if (nb == kNoCell || clusterOf[nb] != -1 || !(pressure[nb] < kStormPressure)) { continue; }
                clusterOf[nb] = id;
                stack.push_back(nb);
            }
        }
        Cluster cl;
        cl.centroid = StormCentroidCell(cells.data(), static_cast<uint32_t>(cells.size()), pressure.data(), width, height);
        cl.minPressure = minP;
        cl.size = static_cast<uint32_t>(cells.size());
        out.push_back(cl);
    }
    return out;
}

// The tracked storm of a run, from release to the last week.
struct Storm
{
    enum class Status { Ok, Pending, Invalid } status = Status::Ok;
    std::string reason;
    uint32_t release = 0;
    uint32_t weeks = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t>  present;   // [week], weeks 0..weeks
    std::vector<uint32_t> cell;      // centroid cell per week
    std::vector<float>    minP;      // cluster minimum pressure per week
    std::vector<uint32_t> size;      // cluster cell count per week

    bool Has(uint32_t w) const { return w <= weeks && present[w] != 0; }
};

Storm BuildStorm(const IWeatherTrace& trace, uint32_t neededWeeksAfterRelease)
{
    Storm s;
    const WeatherSetupInfo& setup = trace.Setup();
    s.release = setup.stormReleaseWeek;
    s.weeks = trace.WeekCount();
    s.width = trace.Terrain().width;
    s.height = trace.Terrain().height;
    const uint32_t n = s.width * s.height;
    if (s.release == 0)
    {
        s.status = Storm::Status::Invalid;
        s.reason = "setup has no storm release week (stormReleaseWeek is 0): the storm setup failed";
        return s;
    }
    if (n == 0 || trace.World().CellCount() != n)
    {
        s.status = Storm::Status::Invalid;
        s.reason = "terrain size does not match the trace";
        return s;
    }
    if (s.weeks < s.release + neededWeeksAfterRelease)
    {
        s.status = Storm::Status::Pending;
        s.reason = "trace has " + std::to_string(s.weeks) + " weeks, needs release week " + std::to_string(s.release) +
                   " + " + std::to_string(neededWeeksAfterRelease);
        return s;
    }
    const LayerId layer = IdOf(WeatherLayer::Pressure);
    for (uint32_t w = 1; w <= s.weeks; ++w)
    {
        if (!trace.Has(layer, w))
        {
            s.status = Storm::Status::Pending;
            s.reason = "weather.pressure missing in week " + std::to_string(w);
            return s;
        }
    }

    StormTracker tracker(s.width, s.height);
    TrackStorms(trace, s.width, s.height, tracker);
    const HexTopology topo(static_cast<int>(s.width), static_cast<int>(s.height));

    auto pressureOf = [&](uint32_t w) {
        std::vector<float> p(n);
        for (uint32_t c = 0; c < n; ++c) { p[c] = trace.Cell(layer, w, c); }
        return p;
    };

    std::vector<int> clusterOf;
    const std::vector<float> atRelease = pressureOf(s.release);
    const std::vector<Cluster> clusters = ClustersOf(atRelease, topo, s.width, s.height, clusterOf);
    if (clusters.empty())
    {
        s.status = Storm::Status::Invalid;
        s.reason = "no storm cluster at release week " + std::to_string(s.release) + ": the storm did not form";
        return s;
    }
    // The cluster containing the spawn cell, else the one whose centroid is nearest (lowest index on a tie).
    size_t chosen = 0;
    const uint32_t spawn = setup.stormSpawnCell;
    if (spawn < n && clusterOf[spawn] >= 0)
    {
        chosen = static_cast<size_t>(clusterOf[spawn]);
    }
    else
    {
        uint32_t best = 0xFFFFFFFFu;
        for (size_t i = 0; i < clusters.size(); ++i)
        {
            const uint32_t d = (spawn < n) ? HexTopology::Distance(topo.ToCoord(spawn), topo.ToCoord(clusters[i].centroid)) : 0u;
            if (d < best) { best = d; chosen = i; }
        }
    }
    const uint32_t startCell = clusters[chosen].centroid;

    // The track that has that centroid at the release week (lowest track on a tie).
    int track = -1;
    for (uint32_t t = 0; t < tracker.TrackCount() && track < 0; ++t)
    {
        for (uint32_t i = 0; i < tracker.PointCount(t); ++i)
        {
            const StormTrackPoint& p = tracker.Point(t, i);
            if (p.week == s.release && p.cell == startCell) { track = static_cast<int>(t); break; }
        }
    }
    if (track < 0)
    {
        s.status = Storm::Status::Invalid;
        s.reason = "the storm at release is not on a tracked path";
        return s;
    }

    s.present.assign(s.weeks + 1, 0);
    s.cell.assign(s.weeks + 1, kNoCell);
    s.minP.assign(s.weeks + 1, 0.0f);
    s.size.assign(s.weeks + 1, 0);
    for (uint32_t i = 0; i < tracker.PointCount(static_cast<uint32_t>(track)); ++i)
    {
        const StormTrackPoint& p = tracker.Point(static_cast<uint32_t>(track), i);
        if (p.week < s.release || p.week > s.weeks) { continue; }
        const std::vector<Cluster> cl = ClustersOf(pressureOf(p.week), topo, s.width, s.height, clusterOf);
        for (const Cluster& c : cl)
        {
            if (c.centroid == p.cell)
            {
                s.present[p.week] = 1;
                s.cell[p.week] = p.cell;
                s.minP[p.week] = c.minPressure;
                s.size[p.week] = c.size;
                break;
            }
        }
    }
    return s;
}

CheckResult NotReady(const CheckResult& base, const Storm& s)
{
    CheckResult r = base;
    r.state = (s.status == Storm::Status::Pending) ? CheckState::Pending : CheckState::InvalidWorld;
    r.detail.SetText(s.reason.c_str());
    return r;
}

CheckRequirements PressureRequirements(uint32_t minWeeks, bool wind)
{
    CheckRequirements r;
    r.layers.Add(IdOf(WeatherLayer::Pressure));
    if (wind) { r.layers.Add(IdOf(WeatherLayer::WindDirection)); }
    r.minWeeks = minWeeks;
    r.firstWeek = 1;
    r.needsComparison = false;
    return r;
}

uint32_t HexSteps(const Storm& s, uint32_t a, uint32_t b)
{
    const HexTopology topo(static_cast<int>(s.width), static_cast<int>(s.height));
    return HexTopology::Distance(topo.ToCoord(a), topo.ToCoord(b));
}

}  // namespace

// ---- centre_moves ------------------------------------------------------------------------------------------------

CheckRequirements T3CentreMoves::Requirements() const { return PressureRequirements(mT.minWeeks, false); }

CheckResult T3CentreMoves::EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace*, const CheckInputs&) const
{
    const CheckResult base = BaseResult(*this);
    const Storm s = BuildStorm(primary, mT.moveWeeks);
    if (s.status != Storm::Status::Ok) { return NotReady(base, s); }
    uint32_t first = kNoCell, tracked = 0;
    bool moved = false;
    for (uint32_t w = s.release + 1; w <= s.release + mT.moveWeeks; ++w)
    {
        if (!s.Has(w)) { continue; }
        ++tracked;
        if (first == kNoCell) { first = s.cell[w]; }
        else if (s.cell[w] != first) { moved = true; }
    }
    if (moved)
    {
        return Finish(base, CheckState::Pass, "centroid moved within the %.0f weeks after release (%.0f weeks tracked)",
                      mT.moveWeeks, tracked);
    }
    return Finish(base, CheckState::Fail, "centroid never changed in the %.0f weeks after release (%.0f weeks tracked)",
                  mT.moveWeeks, tracked);
}

// ---- wind_converges ----------------------------------------------------------------------------------------------

CheckRequirements T3WindConverges::Requirements() const { return PressureRequirements(mT.minWeeks, true); }

CheckResult T3WindConverges::EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace*, const CheckInputs&) const
{
    const CheckResult base = BaseResult(*this);
    const Storm s = BuildStorm(primary, 1);
    if (s.status != Storm::Status::Ok) { return NotReady(base, s); }
    uint32_t peak = 0;
    for (uint32_t w = s.release + 1; w <= s.weeks; ++w)
    {
        if (s.Has(w) && (peak == 0 || s.minP[w] < s.minP[peak])) { peak = w; }   // strict: ties keep the earliest
    }
    if (peak == 0)
    {
        return Finish(base, CheckState::Fail, "the storm was gone in every week after release (release week %.0f)", s.release);
    }
    const LayerId wind = IdOf(WeatherLayer::WindDirection);
    if (!primary.Has(wind, peak))
    {
        CheckResult r = base;
        r.state = CheckState::Pending;
        r.detail.SetText("weather.wind_direction missing in the peak week");
        return r;
    }
    const HexTopology topo(static_cast<int>(s.width), static_cast<int>(s.height));
    uint32_t converging = 0;
    for (uint32_t d = 0; d < 6; ++d)
    {
        const uint32_t nb = topo.NeighbourAt(s.cell[peak], d);
        if (nb == kNoCell) { continue; }
        const double towardDeg = 30.0 + 60.0 * double((d + 3) % 6);   // neighbour d lies in direction d from the centre
        const double windDeg = double(primary.Cell(wind, peak, nb)) * 180.0 / kPi;
        double diff = std::fmod(std::fabs(windDeg - towardDeg), 360.0);
        if (diff > 180.0) { diff = 360.0 - diff; }
        if (diff <= double(mT.convergeHalfAngleDeg) + kAngleEpsilonDeg) { ++converging; }
    }
    if (converging >= mT.convergeMinNeighbours)
    {
        return Finish(base, CheckState::Pass, "%.0f of 6 neighbours point at the centre in peak week %.0f (need %.0f)",
                      converging, peak, mT.convergeMinNeighbours);
    }
    return Finish(base, CheckState::Fail, "only %.0f of 6 neighbours point at the centre in peak week %.0f (need %.0f)",
                  converging, peak, mT.convergeMinNeighbours);
}

// ---- not_stationary ----------------------------------------------------------------------------------------------

CheckRequirements T3NotStationary::Requirements() const { return PressureRequirements(mT.minWeeks, false); }

CheckResult T3NotStationary::EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace*, const CheckInputs&) const
{
    const CheckResult base = BaseResult(*this);
    const Storm s = BuildStorm(primary, mT.stationaryWeeks);
    if (s.status != Storm::Status::Ok) { return NotReady(base, s); }
    uint32_t farthest = 0;
    bool allTracked = true;
    for (uint32_t w = s.release + 1; w <= s.release + mT.stationaryWeeks; ++w)
    {
        if (!s.Has(w)) { allTracked = false; continue; }
        farthest = std::max(farthest, HexSteps(s, s.cell[s.release], s.cell[w]));
    }
    if (!allTracked)
    {
        return Finish(base, CheckState::Pass, "the storm ended inside the %.0f weeks after release (farthest %.0f cells)",
                      mT.stationaryWeeks, farthest);
    }
    if (farthest > mT.stationaryRadius)
    {
        return Finish(base, CheckState::Pass, "the centroid left the %.0f-cell radius (farthest %.0f cells in %.0f weeks)",
                      mT.stationaryRadius, farthest, mT.stationaryWeeks);
    }
    return Finish(base, CheckState::Fail, "the centroid stayed within %.0f cell(s) of the release centre for %.0f weeks (farthest %.0f)",
                  mT.stationaryRadius, mT.stationaryWeeks, farthest);
}

// ---- ends_or_intensifies -----------------------------------------------------------------------------------------

CheckRequirements T3EndsOrIntensifies::Requirements() const { return PressureRequirements(mT.minWeeks, false); }

CheckResult T3EndsOrIntensifies::EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace*, const CheckInputs&) const
{
    const CheckResult base = BaseResult(*this);
    const Storm s = BuildStorm(primary, 1);
    if (s.status != Storm::Status::Ok) { return NotReady(base, s); }
    if (!s.Has(s.weeks))
    {
        return Finish(base, CheckState::Pass, "the storm had dissipated (size 0) by the last week %.0f", s.weeks);
    }
    const double atRelease = double(s.minP[s.release]);
    const double atEnd = double(s.minP[s.weeks]);
    if (atEnd < atRelease)
    {
        return Finish(base, CheckState::Pass, "intensified: minimum pressure %.4f at the last week vs %.4f at release", atEnd,
                      atRelease);
    }
    return Finish(base, CheckState::Fail, "alive and not intensified: minimum pressure %.4f at the last week vs %.4f at release",
                  atEnd, atRelease);
}

// ---- travel_5_cells ----------------------------------------------------------------------------------------------

CheckRequirements T3Travel5Cells::Requirements() const { return PressureRequirements(mT.minWeeks, false); }

CheckResult T3Travel5Cells::EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace*, const CheckInputs&) const
{
    CheckResult base = BaseResult(*this);
    base.threshold = double(mT.travelCells);
    const Storm s = BuildStorm(primary, 1);
    if (s.status != Storm::Status::Ok) { return NotReady(base, s); }
    // The window follows the storm's own life: the carried anomaly decays, so a storm may be gone before travelWeeks. The window
    // is the unbroken run of tracked weeks after release (at most travelWeeks), and the bar scales with it at the spec's rate
    // of travelCells per travelWeeks, rounded up.
    uint32_t life = 0;
    while (life < mT.travelWeeks && s.release + life + 1 <= s.weeks && s.Has(s.release + life + 1)) { ++life; }
    if (life < mT.travelWeeks && s.release + life >= s.weeks)
    {
        CheckResult r = base;   // the trace ends while the storm is still alive: the window cannot be judged yet
        r.state = CheckState::Pending;
        r.detail.SetText(("trace has " + std::to_string(s.weeks) + " weeks, needs release week " + std::to_string(s.release) + " + " +
                          std::to_string(mT.travelWeeks)).c_str());
        return r;
    }
    if (life == 0)
    {
        CheckResult r = base;
        r.measured = 0.0;
        return Finish(r, CheckState::MagnitudeMiss, "the storm was gone the week after release (needs %.0f cells over %.0f weeks)",
                      mT.travelCells, mT.travelWeeks);
    }
    const uint32_t needed = (mT.travelCells * life + mT.travelWeeks - 1) / mT.travelWeeks;
    const uint32_t later = s.release + life;
    const double dist = double(HexSteps(s, s.cell[s.release], s.cell[later]));
    CheckResult r = base;
    r.measured = dist;
    r.threshold = double(needed);
    if (dist >= double(needed))
    {
        return Finish(r, CheckState::Pass, "centroid travelled %.0f cells in the storm's %.0f weeks (needs %.0f)", dist, life, needed);
    }
    return Finish(r, CheckState::MagnitudeMiss, "centroid travelled only %.0f cells in the storm's %.0f weeks (needs %.0f)", dist, life,
                  needed);
}

namespace ChecksT3 {

const std::vector<const ICheck*>& All()
{
    static const T3CentreMoves centreMoves;
    static const T3WindConverges windConverges;
    static const T3NotStationary notStationary;
    static const T3EndsOrIntensifies endsOrIntensifies;
    static const T3Travel5Cells travel;
    static const std::vector<const ICheck*> all = {&centreMoves, &windConverges, &notStationary, &endsOrIntensifies, &travel};
    return all;
}

}  // namespace ChecksT3
}  // namespace WeatherTestbed
}  // namespace CoW
