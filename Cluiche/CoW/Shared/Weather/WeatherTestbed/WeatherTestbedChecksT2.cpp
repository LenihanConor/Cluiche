#include <Shared/Weather/WeatherTestbed/WeatherTestbedChecksT2.h>

#include <DiaGeometry2D/Grid/HexTopology.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace CoW {
namespace WeatherTestbed {
namespace ChecksT2 {

namespace SR = Draoi::HexWorld::SimRunner;
namespace HW = Draoi::HexWorld;
using Dia::Geometry2D::kNoCell;

namespace
{
const char* const kShadowPresentId = "weather_testbed.t2.shadow_present";
const char* const kWindwardGtLeewardId = "weather_testbed.t2.windward_gt_leeward";
const char* const kShadowRepeatableId = "weather_testbed.t2.shadow_repeatable";

struct CrestMeans
{
    uint32_t cell = 0;
    double   windward = 0.0;
    double   leeward = 0.0;
};

// Mean precipitation over up to `steps` cells from `cell` along `dir`, over every week of the trace that has the layer.
// Cells ascend along the walk, weeks ascending within a cell, accumulated in double. Returns false with no cells or weeks.
bool FlankMean(const IWeatherTrace& trace, const Dia::Geometry2D::HexTopology& topo, uint32_t cell, uint32_t dir,
               uint32_t steps, uint32_t& weeksUsed, double& mean)
{
    const SR::LayerId precip = IdOf(WeatherLayer::Precipitation);
    double sum = 0.0;
    uint32_t cells = 0;
    weeksUsed = 0;
    uint32_t cur = cell;
    for (uint32_t s = 0; s < steps; ++s)
    {
        const uint32_t next = topo.NeighbourAt(cur, dir);
        if (next == kNoCell) break;
        uint32_t weeks = 0;
        for (uint32_t w = 1; w <= trace.WeekCount(); ++w)
        {
            if (!trace.Has(precip, w)) continue;
            sum += static_cast<double>(trace.Cell(precip, w, next));
            ++weeks;
        }
        weeksUsed = weeks;
        ++cells;
        cur = next;
    }
    if (cells == 0 || weeksUsed == 0) return false;
    mean = sum / (static_cast<double>(cells) * static_cast<double>(weeksUsed));
    return true;
}

// Crests of the trace's terrain with their flank means. Returns false when the terrain is unusable.
bool CollectCrests(const IWeatherTrace& trace, const T2Thresholds& t, std::vector<CrestMeans>& out, bool& hasPrecip)
{
    out.clear();
    hasPrecip = false;
    const HW::Weather::WeatherTerrain& terrain = trace.Terrain();
    Dia::Core::Containers::DynamicArray<uint32_t> crests;
    if (!FindCrestCells(trace, t.crestElevation, crests)) return false;
    const SR::LayerId windLayer = IdOf(WeatherLayer::WindDirection);
    const uint32_t finalWeek = trace.WeekCount();
    const Dia::Geometry2D::HexTopology topo(static_cast<int>(terrain.width), static_cast<int>(terrain.height));
    hasPrecip = true;
    for (uint32_t i = 0; i < crests.Size(); ++i)
    {
        const uint32_t c = crests[i];
        const uint32_t dir = HW::Weather::SnapWindDirection(trace.Cell(windLayer, finalWeek, c), c % terrain.width);
        CrestMeans m;
        m.cell = c;
        uint32_t wWeeks = 0, lWeeks = 0;
        const bool okW = FlankMean(trace, topo, c, (dir + 3) % 6, t.flankSteps, wWeeks, m.windward);
        const bool okL = FlankMean(trace, topo, c, dir, t.flankSteps, lWeeks, m.leeward);
        if (!okW || !okL) { hasPrecip = false; return true; }
        out.push_back(m);
    }
    return true;
}

bool IsShadow(const CrestMeans& m, const T2Thresholds& t)
{
    // A crest with no windward rain has nothing to shadow.
    return m.windward > 0.0 && m.leeward <= static_cast<double>(t.shadowRatio) * m.windward;
}

SR::CheckResult Base(const SR::ICheck& c)
{
    SR::CheckResult r;
    r.id = c.Id();
    r.test = c.Test();
    r.kind = c.Kind();
    r.measured = std::numeric_limits<double>::quiet_NaN();
    return r;
}

SR::CheckResult Invalid(const SR::ICheck& c, const char* why)
{
    SR::CheckResult r = Base(c);
    r.state = SR::CheckState::InvalidWorld;
    r.detail.SetText(why);
    return r;
}

SR::CheckRequirements Req(bool comparison)
{
    SR::CheckRequirements req;
    req.layers.Add(IdOf(WeatherLayer::Precipitation));
    req.layers.Add(IdOf(WeatherLayer::WindDirection));
    req.minWeeks = 13;
    req.firstWeek = 1;
    req.needsComparison = comparison;
    return req;
}

// Shared prologue: crest set and means, or an InvalidWorld result when unusable.
bool Prepare(const SR::ICheck& check, const IWeatherTrace& trace, const T2Thresholds& t, std::vector<CrestMeans>& crests,
             SR::CheckResult& invalid)
{
    bool hasPrecip = false;
    if (!CollectCrests(trace, t, crests, hasPrecip))
    {
        invalid = Invalid(check, "cannot find crest cells: inconsistent terrain or no weather.wind_direction in the final week");
        return false;
    }
    if (crests.empty() && hasPrecip)
    {
        invalid = Invalid(check, "crest band is empty: no land cell is a local maximum along the wind line at the crest elevation");
        return false;
    }
    if (!hasPrecip)
    {
        invalid = Invalid(check, "no weather.precipitation weeks available on the crest flanks");
        return false;
    }
    return true;
}

void ShadowList(const std::vector<CrestMeans>& crests, const T2Thresholds& t, std::vector<uint32_t>& out)
{
    out.clear();
    for (const CrestMeans& m : crests) if (IsShadow(m, t)) out.push_back(m.cell);   // crests are ascending
}
}  // namespace

bool FindCrestCells(const IWeatherTrace& trace, float crestElevation, Dia::Core::Containers::DynamicArray<uint32_t>& out)
{
    out.RemoveAll();
    const HW::Weather::WeatherTerrain& terrain = trace.Terrain();
    if (!terrain.IsConsistent()) return false;
    const uint32_t finalWeek = trace.WeekCount();
    const SR::LayerId wind = IdOf(WeatherLayer::WindDirection);
    if (finalWeek == 0 || !trace.Has(wind, finalWeek)) return false;
    const Dia::Geometry2D::HexTopology topo(static_cast<int>(terrain.width), static_cast<int>(terrain.height));
    const uint32_t n = topo.CellCount();
    out.Reserve(n);
    for (uint32_t c = 0; c < n; ++c)
    {
        if (terrain.waterSource[c] != HW::WaterSource::None) continue;
        const float e = terrain.elevation[c];
        if (!(e >= crestElevation)) continue;
        const float angle = trace.Cell(wind, finalWeek, c);
        if (!std::isfinite(angle)) continue;   // no direction at this cell (T8 skips it the same way)
        const uint32_t dir = HW::Weather::SnapWindDirection(angle, c % terrain.width);
        const uint32_t down = topo.NeighbourAt(c, dir);
        const uint32_t up = topo.NeighbourAt(c, (dir + 3) % 6);
        if (down == kNoCell || up == kNoCell) continue;
        const float eu = terrain.elevation[up], ed = terrain.elevation[down];
        if (e >= eu && e >= ed && (e > eu || e > ed)) out.Add(c);
    }
    return true;
}

// --- t2.shadow_present ----------------------------------------------------------------------------------------------

Dia::Core::StringCRC ShadowPresent::Id() const { return Dia::Core::StringCRC(kShadowPresentId); }
SR::CheckRequirements ShadowPresent::Requirements() const { return Req(false); }

SR::CheckResult ShadowPresent::EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace*, const SR::CheckInputs&) const
{
    std::vector<CrestMeans> crests;
    SR::CheckResult r = Base(*this);
    if (!Prepare(*this, primary, mT, crests, r)) return r;
    std::vector<uint32_t> shadow;
    ShadowList(crests, mT, shadow);
    r.measured = static_cast<double>(shadow.size());
    r.threshold = static_cast<double>(mT.minShadowCrests);
    const bool pass = shadow.size() >= mT.minShadowCrests;
    r.state = pass ? SR::CheckState::Pass : SR::CheckState::Fail;
    r.detail.Format("%u of %u crest cells have leeward <= %.2f x windward (need %u)", static_cast<unsigned>(shadow.size()),
                    static_cast<unsigned>(crests.size()), static_cast<double>(mT.shadowRatio),
                    static_cast<unsigned>(mT.minShadowCrests));
    if (!pass) r.reopenSection.SetText(kReopen);
    return r;
}

// --- t2.windward_gt_leeward -----------------------------------------------------------------------------------------

Dia::Core::StringCRC WindwardGtLeeward::Id() const { return Dia::Core::StringCRC(kWindwardGtLeewardId); }
SR::CheckRequirements WindwardGtLeeward::Requirements() const { return Req(false); }

SR::CheckResult WindwardGtLeeward::EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace*, const SR::CheckInputs&) const
{
    std::vector<CrestMeans> crests;
    SR::CheckResult r = Base(*this);
    if (!Prepare(*this, primary, mT, crests, r)) return r;
    double wind = 0.0, lee = 0.0;
    for (const CrestMeans& m : crests) { wind += m.windward; lee += m.leeward; }
    r.measured = wind - lee;
    r.threshold = 0.0;
    const bool pass = wind > lee;
    r.state = pass ? SR::CheckState::Pass : SR::CheckState::Fail;
    r.detail.Format("over %u crest cells: windward sum %.4f, leeward sum %.4f", static_cast<unsigned>(crests.size()), wind, lee);
    if (!pass) r.reopenSection.SetText(kReopen);
    return r;
}

// --- t2.shadow_repeatable -------------------------------------------------------------------------------------------

Dia::Core::StringCRC ShadowRepeatable::Id() const { return Dia::Core::StringCRC(kShadowRepeatableId); }
SR::CheckRequirements ShadowRepeatable::Requirements() const { return Req(true); }

SR::CheckResult ShadowRepeatable::EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace* comparison,
                                                  const SR::CheckInputs&) const
{
    SR::CheckResult r = Base(*this);
    if (comparison == nullptr)
    {
        r.state = SR::CheckState::Pending;
        r.detail.SetText("needs a comparison run");
        return r;
    }
    std::vector<CrestMeans> a, b;
    if (!Prepare(*this, primary, mT, a, r)) return r;
    if (!Prepare(*this, *comparison, mT, b, r)) return r;
    std::vector<uint32_t> sa, sb;
    ShadowList(a, mT, sa);
    ShadowList(b, mT, sb);

    uint32_t diffs = 0;
    bool haveFirst = false;
    uint32_t firstCell = 0;
    bool firstInA = false;
    size_t i = 0, j = 0;
    while (i < sa.size() || j < sb.size())
    {
        uint32_t cell;
        bool inA;
        if (j >= sb.size() || (i < sa.size() && sa[i] < sb[j])) { cell = sa[i++]; inA = true; }
        else if (i >= sa.size() || sb[j] < sa[i]) { cell = sb[j++]; inA = false; }
        else { ++i; ++j; continue; }
        ++diffs;
        if (!haveFirst) { haveFirst = true; firstCell = cell; firstInA = inA; }
    }
    r.measured = static_cast<double>(diffs);
    r.threshold = 0.0;
    if (diffs == 0)
    {
        r.state = SR::CheckState::Pass;
        r.detail.Format("shadow crest sets identical (%u cells)", static_cast<unsigned>(sa.size()));
    }
    else
    {
        r.state = SR::CheckState::Fail;
        r.detail.Format("%u cells differ (A %u, B %u); first: cell %u is a shadow crest in run %s only", diffs,
                        static_cast<unsigned>(sa.size()), static_cast<unsigned>(sb.size()), firstCell, firstInA ? "A" : "B");
        r.reopenSection.SetText(kReopen);
    }
    return r;
}

const std::vector<const SR::ICheck*>& All()
{
    static const ShadowPresent sPresent;
    static const WindwardGtLeeward sGt;
    static const ShadowRepeatable sRepeat;
    static const std::vector<const SR::ICheck*> sAll = {&sPresent, &sGt, &sRepeat};
    return sAll;
}

}  // namespace ChecksT2
}  // namespace WeatherTestbed
}  // namespace CoW
