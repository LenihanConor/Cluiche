#include <Shared/Weather/WeatherTestbed/WeatherTestbedChecksT1.h>

#include <Shared/Weather/WeatherTestbed/WeatherTestbedAggregates.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedDistance.h>

#include <cstdio>
#include <limits>

namespace CoW {
namespace WeatherTestbed {

using namespace Draoi::HexWorld::SimRunner;
using Dia::Core::Containers::DynamicArray;
using Draoi::HexWorld::WaterSource;

namespace {

constexpr const char* kReopen = "A4 \xC2\xA7" "3\xE2\x80\x93\xC2\xA7" "4";   // the spec's "A4 sec 3-4" with section signs and an en dash as UTF-8 bytes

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
    Bands b;
    if (!BuildBands(primary, mThresholds, b)) return Invalid(*this, "terrain is inconsistent");
    if (b.coast.Size() == 0) return Invalid(*this, "coast band is empty");
    if (b.inland.Size() == 0) return Invalid(*this, "inland band is empty");
    const double coast = BandWetWeeks(primary, mThresholds, b.coast);
    const double inland = BandWetWeeks(primary, mThresholds, b.inland);
    CheckResult r = Begin(*this);
    r.measured = coast - inland;
    r.threshold = 0.0;
    if (coast > inland)
    {
        r.state = CheckState::Pass;
        r.detail.FormatArgs("wet weeks per cell: coast %.2f > inland %.2f", coast, inland);
    }
    else
    {
        r.state = CheckState::Fail;
        r.reopenSection.SetText(kReopen);
        r.detail.FormatArgs("wet weeks per cell: coast %.2f <= inland %.2f", coast, inland);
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
