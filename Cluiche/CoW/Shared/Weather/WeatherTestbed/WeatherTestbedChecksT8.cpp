#include <Shared/Weather/WeatherTestbed/WeatherTestbedChecksT8.h>

#include <Shared/Weather/WeatherTestbed/WeatherTestbedAggregates.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedDistance.h>

#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DraoiHexWorldWeather/WindDirection.h>

#include <cmath>
#include <limits>

namespace CoW {
namespace WeatherTestbed {
namespace ChecksT8 {

namespace SR = Draoi::HexWorld::SimRunner;
namespace HW = Draoi::HexWorld;
using Dia::Geometry2D::kNoCell;

namespace
{
const char* const kToggleId = "weather_testbed.t8.toggle_effective";
const char* const kGtId = "weather_testbed.t8.edge_on_gt_off";
const char* const kInteriorId = "weather_testbed.t8.interior_tolerance";

SR::CheckResult Base(const SR::ICheck& c)
{
    SR::CheckResult r;
    r.id = c.Id();
    r.test = c.Test();
    r.kind = c.Kind();
    r.measured = std::numeric_limits<double>::quiet_NaN();
    return r;
}

SR::CheckResult WithState(const SR::ICheck& c, SR::CheckState s, const char* why)
{
    SR::CheckResult r = Base(c);
    r.state = s;
    r.detail.SetText(why);
    return r;
}

SR::CheckRequirements Req(const T8Thresholds& t)
{
    SR::CheckRequirements req;
    req.layers.Add(IdOf(WeatherLayer::Moisture));
    req.layers.Add(IdOf(WeatherLayer::WindDirection));
    req.minWeeks = t.lastWeek;
    req.firstWeek = t.firstWeek;
    req.needsComparison = true;
    return req;
}

// Weeks in [firstWeek, lastWeek] where both runs have moisture, ascending.
void CommonWeeks(const IWeatherTrace& on, const IWeatherTrace& off, const T8Thresholds& t, std::vector<uint32_t>& weeks)
{
    const SR::LayerId m = IdOf(WeatherLayer::Moisture);
    weeks.clear();
    for (uint32_t w = t.firstWeek; w <= t.lastWeek; ++w)
        if (w <= on.WeekCount() && w <= off.WeekCount() && on.Has(m, w) && off.Has(m, w)) weeks.push_back(w);
}

// Mean over `cells` of the per-week means, weeks ascending, accumulated in double.
double MeanOverWeeks(const IWeatherTrace& trace, const std::vector<uint32_t>& weeks,
                     const Dia::Core::Containers::DynamicArray<uint32_t>& cells)
{
    double sum = 0.0;
    for (uint32_t w : weeks) sum += MeanOverCells(trace, IdOf(WeatherLayer::Moisture), w, cells);
    return sum / static_cast<double>(weeks.size());
}

struct Context
{
    std::vector<uint32_t> weeks;
    Dia::Core::Containers::DynamicArray<uint32_t> edge;
};

// Shared prologue for the two upwind-edge checks. Returns false with `out` set to the result to return.
bool PrepareEdge(const SR::ICheck& check, const IWeatherTrace& on, const IWeatherTrace* off, const T8Thresholds& t,
                 Context& ctx, SR::CheckResult& out)
{
    if (off == nullptr) { out = WithState(check, SR::CheckState::Pending, "needs a comparison run (edge_inflow off)"); return false; }
    CommonWeeks(on, *off, t, ctx.weeks);
    if (ctx.weeks.empty())
    {
        out = WithState(check, SR::CheckState::InvalidWorld, "no weather.moisture weeks 27..52 present in both runs");
        return false;
    }
    if (on.Terrain().width != off->Terrain().width || on.Terrain().height != off->Terrain().height)
    {
        out = WithState(check, SR::CheckState::InvalidWorld, "on and off runs have different map sizes");
        return false;
    }
    if (!FindUpwindEdgeCells(on, t.edgeBand, ctx.edge))
    {
        out = WithState(check, SR::CheckState::InvalidWorld,
                        "cannot find upwind-edge cells: inconsistent terrain or no weather.wind_direction in the final week");
        return false;
    }
    if (ctx.edge.Size() == 0)
    {
        out = WithState(check, SR::CheckState::InvalidWorld, "upwind-edge band is empty: no cell near the edge has an off-map upwind neighbour");
        return false;
    }
    return true;
}
}  // namespace

bool FindUpwindEdgeCells(const IWeatherTrace& onRun, uint32_t edgeBand, Dia::Core::Containers::DynamicArray<uint32_t>& out)
{
    out.RemoveAll();
    const HW::Weather::WeatherTerrain& terrain = onRun.Terrain();
    if (!terrain.IsConsistent()) return false;
    const uint32_t finalWeek = onRun.WeekCount();
    const SR::LayerId wind = IdOf(WeatherLayer::WindDirection);
    if (finalWeek == 0 || !onRun.Has(wind, finalWeek)) return false;
    Dia::Core::Containers::DynamicArray<uint32_t> dist;
    if (!ComputeDistance(terrain, SourcePredicate::MapEdge, dist)) return false;
    const Dia::Geometry2D::HexTopology topo(static_cast<int>(terrain.width), static_cast<int>(terrain.height));
    const uint32_t n = topo.CellCount();
    out.Reserve(n);
    for (uint32_t c = 0; c < n; ++c)
    {
        if (dist[c] == kUnreachable || dist[c] > edgeBand) continue;
        const float angle = onRun.Cell(wind, finalWeek, c);
        if (!std::isfinite(angle)) continue;   // SnapWindDirection casts the angle to an int: a NaN is no direction at all
        const uint32_t dir = HW::Weather::SnapWindDirection(angle, c % terrain.width);
        if (topo.NeighbourAt(c, (dir + 3) % 6) == kNoCell) out.Add(c);
    }
    return true;
}

// --- t8.toggle_effective --------------------------------------------------------------------------------------------

Dia::Core::StringCRC ToggleEffective::Id() const { return Dia::Core::StringCRC(kToggleId); }
SR::CheckRequirements ToggleEffective::Requirements() const { return Req(mT); }

SR::CheckResult ToggleEffective::EvaluateWeather(const IWeatherTrace& on, const IWeatherTrace* off, const SR::CheckInputs&) const
{
    Context ctx;
    SR::CheckResult r = Base(*this);
    if (!PrepareEdge(*this, on, off, mT, ctx, r)) return r;
    const double mOn = MeanOverWeeks(on, ctx.weeks, ctx.edge);
    const double mOff = MeanOverWeeks(*off, ctx.weeks, ctx.edge);
    const double diff = std::fabs(mOn - mOff);
    r.measured = diff;
    r.threshold = mT.toggleMinDifference;
    const bool pass = diff >= mT.toggleMinDifference;
    r.state = pass ? SR::CheckState::Pass : SR::CheckState::Fail;
    r.detail.Format("%u upwind-edge cells, weeks %u..%u: moisture on %.4f, off %.4f, |diff| %.4f (need >= %.4f)",
                    static_cast<unsigned>(ctx.edge.Size()), mT.firstWeek, mT.lastWeek, mOn, mOff, diff, mT.toggleMinDifference);
    if (!pass) r.reopenSection.SetText(kReopen);
    return r;
}

// --- t8.edge_on_gt_off ----------------------------------------------------------------------------------------------

Dia::Core::StringCRC EdgeOnGtOff::Id() const { return Dia::Core::StringCRC(kGtId); }
SR::CheckRequirements EdgeOnGtOff::Requirements() const { return Req(mT); }

SR::CheckResult EdgeOnGtOff::EvaluateWeather(const IWeatherTrace& on, const IWeatherTrace* off, const SR::CheckInputs&) const
{
    Context ctx;
    SR::CheckResult r = Base(*this);
    if (!PrepareEdge(*this, on, off, mT, ctx, r)) return r;
    const double mOn = MeanOverWeeks(on, ctx.weeks, ctx.edge);
    const double mOff = MeanOverWeeks(*off, ctx.weeks, ctx.edge);
    r.measured = mOn - mOff;
    r.threshold = 0.0;
    const bool pass = mOn > mOff;
    r.state = pass ? SR::CheckState::Pass : SR::CheckState::Fail;
    r.detail.Format("%u upwind-edge cells, weeks %u..%u: moisture on %.4f vs off %.4f (on - off %.4f, need > 0)",
                    static_cast<unsigned>(ctx.edge.Size()), mT.firstWeek, mT.lastWeek, mOn, mOff, mOn - mOff);
    if (!pass) r.reopenSection.SetText(kReopen);
    return r;
}

// --- t8.interior_tolerance ------------------------------------------------------------------------------------------

Dia::Core::StringCRC InteriorTolerance::Id() const { return Dia::Core::StringCRC(kInteriorId); }
SR::CheckRequirements InteriorTolerance::Requirements() const { return Req(mT); }

SR::CheckResult InteriorTolerance::EvaluateWeather(const IWeatherTrace& on, const IWeatherTrace* off, const SR::CheckInputs&) const
{
    SR::CheckResult r = Base(*this);
    if (off == nullptr) return WithState(*this, SR::CheckState::Pending, "needs a comparison run (edge_inflow off)");
    std::vector<uint32_t> weeks;
    CommonWeeks(on, *off, mT, weeks);
    if (weeks.empty()) return WithState(*this, SR::CheckState::InvalidWorld, "no weather.moisture weeks 27..52 present in both runs");
    const HW::Weather::WeatherTerrain& terrain = on.Terrain();
    if (terrain.width != off->Terrain().width || terrain.height != off->Terrain().height)
        return WithState(*this, SR::CheckState::InvalidWorld, "on and off runs have different map sizes");
    Dia::Core::Containers::DynamicArray<uint32_t> dist;
    if (!ComputeDistance(terrain, SourcePredicate::MapEdge, dist))
        return WithState(*this, SR::CheckState::InvalidWorld, "inconsistent terrain: no edge distances");
    std::vector<uint32_t> interior;
    for (uint32_t c = 0; c < dist.Size(); ++c)
        if (dist[c] != kUnreachable && dist[c] >= mT.interiorMinDistance) interior.push_back(c);
    if (interior.empty())
        return WithState(*this, SR::CheckState::InvalidWorld, "interior band is empty: no cell is far enough from the map edge");

    const SR::LayerId m = IdOf(WeatherLayer::Moisture);
    double sum = 0.0;
    for (uint32_t w : weeks)
        for (uint32_t c : interior)
            sum += std::fabs(static_cast<double>(on.Cell(m, w, c)) - static_cast<double>(off->Cell(m, w, c)));
    const double mean = sum / (static_cast<double>(interior.size()) * static_cast<double>(weeks.size()));
    r.measured = mean;
    r.threshold = mT.interiorTolerance;
    const bool pass = mean <= mT.interiorTolerance;
    r.state = pass ? SR::CheckState::Pass : SR::CheckState::MagnitudeMiss;
    r.detail.Format("%u interior cells (>= %u from edge), weeks %u..%u: mean |on - off| moisture %.4f (limit %.4f)",
                    static_cast<unsigned>(interior.size()), mT.interiorMinDistance, mT.firstWeek, mT.lastWeek, mean,
                    mT.interiorTolerance);
    return r;
}

const std::vector<const SR::ICheck*>& All()
{
    static const ToggleEffective sToggle;
    static const EdgeOnGtOff sGt;
    static const InteriorTolerance sInterior;
    static const std::vector<const SR::ICheck*> sAll = {&sToggle, &sGt, &sInterior};
    return sAll;
}

}  // namespace ChecksT8
}  // namespace WeatherTestbed
}  // namespace CoW
