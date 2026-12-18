#include <Testbeds/WeatherTestbed/WeatherTestbedChecksT1.h>

#include <Testbeds/WeatherTestbed/WeatherTestbedAggregates.h>
#include <Testbeds/WeatherTestbed/WeatherTestbedDistance.h>
#include <Testbeds/WeatherTestbed/WeatherTestbedReopen.h>

#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DraoiHexWorldWeather/WindDirection.h>

#include <cmath>
#include <cstdio>
#include <limits>

namespace CoW {
namespace WeatherTestbed {

using namespace Draoi::HexWorld::SimRunner;
using Dia::Core::Containers::DynamicArray;
using Draoi::HexWorld::WaterSource;

namespace {

constexpr const char* kReopen = Reopen::kA4S3ToS4;

struct Bands
{
    DynamicArray<uint32_t> ocean, coast, inland;
};

CheckResult Begin(const T1Check& c)
{
    CheckResult r;
    r.id = c.Id();
    r.test = c.Test();
    r.kind = c.Kind();
    r.state = CheckState::Pass;
    r.measured = std::numeric_limits<double>::quiet_NaN();
    r.threshold = 0.0;
    return r;
}

// Defence in depth: the guards return Pending before Evaluate, but a direct call with short data must never Fail.
bool ShortData(const T1Check& c, const IWeatherTrace& trace, const T1Thresholds& t, WeatherLayer layer, CheckResult& out)
{
    char reason[96];
    if (trace.WeekCount() < t.lastWeek)
        std::snprintf(reason, sizeof reason, "needs weeks %u..%u, have %u", t.firstWeek, t.lastWeek, trace.WeekCount());
    else
    {
        uint32_t missing = 0;
        for (uint32_t w = t.firstWeek; w <= t.lastWeek && missing == 0; ++w)
            if (!trace.Has(IdOf(layer), w)) missing = w;
        if (missing == 0) return false;
        std::snprintf(reason, sizeof reason, "needs layer %s in week %u", NameOf(layer), missing);
    }
    out = Begin(c);
    out.state = CheckState::Pending;
    out.detail.FormatArgs("%s", reason);
    return true;
}

CheckResult Invalid(const T1Check& c, const char* what)
{
    CheckResult r = Begin(c);
    r.state = CheckState::InvalidWorld;
    r.detail.FormatArgs("%s", what);
    return r;
}

// Fills the three bands in ascending cell order. False when the terrain is inconsistent.
bool BuildBands(const IWeatherTrace& trace, const T1Thresholds& t, Bands& out)
{
    const Draoi::HexWorld::Weather::WeatherTerrain& terrain = trace.Terrain();
    DynamicArray<uint32_t> dist;
    if (!ComputeDistance(terrain, SourcePredicate::OceanOnly, dist)) return false;
    const uint32_t n = terrain.width * terrain.height;
    out.ocean.Reserve(n);
    out.coast.Reserve(n);
    out.inland.Reserve(n);
    for (uint32_t c = 0; c < n; ++c)
    {
        const uint32_t d = dist[c];
        if (d == kUnreachable) continue;
        if (d == 0) { out.ocean.Add(c); continue; }
        if (terrain.waterSource[c] != WaterSource::None) continue;   // lakes and rivers are not land bands
        if (d >= t.coastMinDistance && d <= t.coastMaxDistance) out.coast.Add(c);
        else if (d >= t.inlandMinDistance) out.inland.Add(c);
    }
    return true;
}

// True when walking upwind from `cell` (against the snapped wind of `week`) reaches an ocean cell within `steps` steps.
bool UpwindReachesOcean(const IWeatherTrace& trace, const Dia::Geometry2D::HexTopology& topo, uint32_t cell, uint32_t week,
                        uint32_t steps)
{
    const Draoi::HexWorld::Weather::WeatherTerrain& terrain = trace.Terrain();
    const float angle = trace.Cell(IdOf(WeatherLayer::WindDirection), week, cell);
    if (!std::isfinite(angle)) return false;   // no direction this week
    const uint32_t up = (Draoi::HexWorld::Weather::SnapWindDirection(angle, cell % terrain.width) + 3u) % 6u;
    uint32_t cur = cell;
    for (uint32_t s = 0; s < steps; ++s)
    {
        cur = topo.NeighbourAt(cur, up);
        if (cur == Dia::Geometry2D::kNoCell) return false;
        if (terrain.waterSource[cur] == WaterSource::Ocean) return true;
    }
    return false;
}

// precip_weeks bands: the coast cells that are windward in at least windwardMinShare of the weeks, and the inland cells at
// least inlandWaterMinDistance from any water. False when the terrain is inconsistent.
bool BuildPrecipBands(const IWeatherTrace& trace, const T1Thresholds& t, Bands& out)
{
    Bands all;
    if (!BuildBands(trace, t, all)) return false;
    const Draoi::HexWorld::Weather::WeatherTerrain& terrain = trace.Terrain();
    DynamicArray<uint32_t> anyWater;
    if (!ComputeDistance(terrain, SourcePredicate::AnyWater, anyWater)) return false;
    const Dia::Geometry2D::HexTopology topo(static_cast<int>(terrain.width), static_cast<int>(terrain.height));
    const uint32_t weeks = t.lastWeek - t.firstWeek + 1;
    out.coast.Reserve(all.coast.Size());
    for (uint32_t i = 0; i < all.coast.Size(); ++i)
    {
        const uint32_t c = all.coast[i];
        uint32_t windward = 0;
        for (uint32_t w = t.firstWeek; w <= t.lastWeek; ++w)
            if (UpwindReachesOcean(trace, topo, c, w, t.coastMaxDistance)) ++windward;
        if (static_cast<double>(windward) >= t.windwardMinShare * static_cast<double>(weeks)) out.coast.Add(c);
    }
    out.inland.Reserve(all.inland.Size());
    for (uint32_t i = 0; i < all.inland.Size(); ++i)
        if (anyWater[all.inland[i]] >= t.inlandWaterMinDistance) out.inland.Add(all.inland[i]);
    return true;
}

// Mean over weeks firstWeek..lastWeek of the band's per-week mean, in double.
double BandMoisture(const IWeatherTrace& trace, const T1Thresholds& t, const DynamicArray<uint32_t>& cells)
{
    const LayerId layer = IdOf(WeatherLayer::Moisture);
    double sum = 0.0;
    for (uint32_t w = t.firstWeek; w <= t.lastWeek; ++w) sum += MeanOverCells(trace, layer, w, cells);
    return sum / static_cast<double>(t.lastWeek - t.firstWeek + 1);
}

// Mean per-cell count of weeks with precipitation strictly above the wet threshold.
double BandWetWeeks(const IWeatherTrace& trace, const T1Thresholds& t, const DynamicArray<uint32_t>& cells)
{
    const LayerId layer = IdOf(WeatherLayer::Precipitation);
    const uint32_t n = trace.World().CellCount();
    double total = 0.0;
    uint32_t used = 0;
    for (uint32_t i = 0; i < cells.Size(); ++i)
    {
        const uint32_t c = cells[i];
        if (c >= n) continue;
        uint32_t wet = 0;
        for (uint32_t w = t.firstWeek; w <= t.lastWeek; ++w)
            if (static_cast<double>(trace.Cell(layer, w, c)) > t.precipWetThreshold) ++wet;
        total += static_cast<double>(wet);
        ++used;
    }
    return used == 0 ? 0.0 : total / static_cast<double>(used);
}

CheckResult Judge(const T1Check& check, double measured, double threshold, bool atLeast, const char* name)
{
    CheckResult r = Begin(check);
    r.measured = measured;
    r.threshold = threshold;
    const bool ok = atLeast ? measured >= threshold : measured <= threshold;
    r.state = ok ? CheckState::Pass : CheckState::MagnitudeMiss;
    r.detail.FormatArgs("%s band mean moisture %.4f, needs %s %.4f", name, measured, atLeast ? ">=" : "<=", threshold);
    return r;
}

}  // namespace

CheckRequirements T1Check::Requirements() const
{
    CheckRequirements req;
    req.layers.Add(IdOf(mLayer));
    req.minWeeks = mThresholds.lastWeek;
    req.firstWeek = mThresholds.firstWeek;
    req.needsComparison = false;
    return req;
}

CheckRequirements PrecipWeeksCheck::Requirements() const
{
    CheckRequirements req = T1Check::Requirements();
    req.layers.Add(IdOf(WeatherLayer::WindDirection));
    return req;
}

CheckResult MoistureMonotonicCheck::EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace*, const CheckInputs&) const
{
    CheckResult pending;
    if (ShortData(*this, primary, mThresholds, WeatherLayer::Moisture, pending)) return pending;
    Bands b;
    if (!BuildBands(primary, mThresholds, b)) return Invalid(*this, "terrain is inconsistent");
    if (b.ocean.Size() == 0) return Invalid(*this, "ocean band is empty");
    if (b.coast.Size() == 0) return Invalid(*this, "coast band is empty");
    if (b.inland.Size() == 0) return Invalid(*this, "inland band is empty");
    const double o = BandMoisture(primary, mThresholds, b.ocean);
    const double c = BandMoisture(primary, mThresholds, b.coast);
    const double i = BandMoisture(primary, mThresholds, b.inland);

    CheckResult r = Begin(*this);
    const double gapOC = o - c, gapCI = c - i;
    r.measured = gapOC < gapCI ? gapOC : gapCI;   // the smaller gap; positive means strictly monotonic
    r.threshold = 0.0;
    const bool oceanOk = o > c;
    const bool inlandOk = c > i;
    if (oceanOk && inlandOk)
    {
        r.state = CheckState::Pass;
        r.detail.FormatArgs("ocean %.2f > coast %.2f > inland %.2f", o, c, i);
        return r;
    }
    r.state = CheckState::Fail;
    r.reopenSection.SetText(kReopen);
    if (!oceanOk && !inlandOk)
        r.detail.FormatArgs("coast %.2f >= ocean %.2f and inland %.2f >= coast %.2f", c, o, i, c);
    else if (!oceanOk)
        r.detail.FormatArgs("coast %.2f >= ocean %.2f (inland %.2f)", c, o, i);
    else
        r.detail.FormatArgs("inland %.2f >= coast %.2f (ocean %.2f)", i, c, o);
    return r;
}

CheckResult PrecipWeeksCheck::EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace*, const CheckInputs&) const
{
    CheckResult pending;
    if (ShortData(*this, primary, mThresholds, WeatherLayer::Precipitation, pending)) return pending;
    if (ShortData(*this, primary, mThresholds, WeatherLayer::WindDirection, pending)) return pending;
    Bands b;
    if (!BuildPrecipBands(primary, mThresholds, b)) return Invalid(*this, "terrain is inconsistent");
    if (b.coast.Size() == 0) return Invalid(*this, "windward coast band is empty");
    if (b.inland.Size() == 0) return Invalid(*this, "inland band (away from lakes and rivers) is empty");
    const double coast = BandWetWeeks(primary, mThresholds, b.coast);
    const double inland = BandWetWeeks(primary, mThresholds, b.inland);
    CheckResult r = Begin(*this);
    r.measured = coast - inland;
    r.threshold = 0.0;
    if (coast > inland)
    {
        r.state = CheckState::Pass;
        r.detail.FormatArgs("wet weeks per cell: windward coast %.2f > inland %.2f (%u and %u cells)", coast, inland,
                            b.coast.Size(), b.inland.Size());
    }
    else
    {
        r.state = CheckState::Fail;
        r.reopenSection.SetText(kReopen);
        r.detail.FormatArgs("wet weeks per cell: windward coast %.2f <= inland %.2f (%u and %u cells)", coast, inland,
                            b.coast.Size(), b.inland.Size());
    }
    return r;
}

CheckResult OceanMoistureCheck::EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace*, const CheckInputs&) const
{
    CheckResult pending;
    if (ShortData(*this, primary, mThresholds, WeatherLayer::Moisture, pending)) return pending;
    Bands b;
    if (!BuildBands(primary, mThresholds, b)) return Invalid(*this, "terrain is inconsistent");
    if (b.ocean.Size() == 0) return Invalid(*this, "ocean band is empty");
    return Judge(*this, BandMoisture(primary, mThresholds, b.ocean), mThresholds.oceanMoistureMin, true, "ocean");
}

CheckResult CoastMoistureCheck::EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace*, const CheckInputs&) const
{
    CheckResult pending;
    if (ShortData(*this, primary, mThresholds, WeatherLayer::Moisture, pending)) return pending;
    Bands b;
    if (!BuildBands(primary, mThresholds, b)) return Invalid(*this, "terrain is inconsistent");
    if (b.coast.Size() == 0) return Invalid(*this, "coast band is empty");
    return Judge(*this, BandMoisture(primary, mThresholds, b.coast), mThresholds.coastMoistureMin, true, "coast");
}

CheckResult InlandMoistureCheck::EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace*, const CheckInputs&) const
{
    CheckResult pending;
    if (ShortData(*this, primary, mThresholds, WeatherLayer::Moisture, pending)) return pending;
    Bands b;
    if (!BuildBands(primary, mThresholds, b)) return Invalid(*this, "terrain is inconsistent");
    if (b.inland.Size() == 0) return Invalid(*this, "inland band is empty");
    return Judge(*this, BandMoisture(primary, mThresholds, b.inland), mThresholds.inlandMoistureMax, false, "inland");
}

namespace ChecksT1 {
const std::vector<const ICheck*>& All()
{
    static const MoistureMonotonicCheck sMonotonic;
    static const PrecipWeeksCheck       sPrecip;
    static const OceanMoistureCheck     sOcean;
    static const CoastMoistureCheck     sCoast;
    static const InlandMoistureCheck    sInland;
    static const std::vector<const ICheck*> sAll = {&sMonotonic, &sPrecip, &sOcean, &sCoast, &sInland};
    return sAll;
}
}  // namespace ChecksT1

}  // namespace WeatherTestbed
}  // namespace CoW
