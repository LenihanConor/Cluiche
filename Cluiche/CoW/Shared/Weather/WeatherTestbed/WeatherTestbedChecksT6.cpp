#include <Shared/Weather/WeatherTestbed/WeatherTestbedChecksT6.h>

#include <Shared/Weather/WeatherTestbed/WeatherTestbedDistance.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedReopen.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedStorms.h>

#include <algorithm>
#include <cstdio>
#include <limits>
#include <string>

namespace CoW {
namespace WeatherTestbed {

namespace {

using namespace Draoi::HexWorld::SimRunner;

constexpr const char* kReopen = Reopen::kA4S4ToS6;

CheckResult BaseResult(const ICheck& c)
{
    CheckResult r;
    r.id = c.Id();
    r.test = c.Test();
    r.kind = c.Kind();
    r.measured = std::numeric_limits<double>::quiet_NaN();
    return r;
}

CheckResult Finish(CheckResult r, CheckState state, const char* fmt, double a = 0.0, double b = 0.0, double c = 0.0, double d = 0.0)
{
    r.state = state;
    char buf[256];
    std::snprintf(buf, sizeof(buf), fmt, a, b, c, d);
    r.detail.SetText(buf);
    if (state == CheckState::Fail && r.kind == CheckKind::Hard) { r.reopenSection.SetText(kReopen); }
    return r;
}

CheckResult Message(CheckResult r, CheckState state, const char* text)
{
    r.state = state;
    r.detail.SetText(text);
    return r;
}

CheckRequirements PrecipitationRequirements(uint32_t minWeeks)
{
    CheckRequirements r;
    r.layers.Add(IdOf(WeatherLayer::Precipitation));
    r.minWeeks = minWeeks;
    r.firstWeek = 1;
    r.needsComparison = false;
    return r;
}

// Null when the trace has what the checks read; otherwise the Pending reason.
const char* NotReadyReason(const IWeatherTrace& t, uint32_t minWeeks)
{
    if (t.WeekCount() < minWeeks) { return "the trace is shorter than the weeks this check needs"; }
    const LayerId layer = IdOf(WeatherLayer::Precipitation);
    for (uint32_t w = 1; w <= t.WeekCount(); ++w)
    {
        if (!t.Has(layer, w)) { return "weather.precipitation is missing in at least one week"; }
    }
    return nullptr;
}

}  // namespace

// ---- droughts_found ----------------------------------------------------------------------------------------------

CheckRequirements T6DroughtsFound::Requirements() const { return PrecipitationRequirements(mT.minWeeks); }

CheckResult T6DroughtsFound::EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace*, const CheckInputs&) const
{
    CheckResult base = BaseResult(*this);
    base.threshold = double(mT.droughtWeeks);
    if (const char* why = NotReadyReason(primary, mT.minWeeks)) { return Message(base, CheckState::Pending, why); }
    // ComputeDrySpells is DroughtDetector's own dry definition, so a region with a spell of N weeks is exactly what the
    // detector reports for an N-week window at the week the spell ends.
    Dia::Core::Containers::DynamicArray<DrySpellRegion> regions;
    if (ComputeDrySpells(primary, regions) != DrySpellStatus::Ok)
    {
        return Message(base, CheckState::Pending, "the dry-spell scan has no precipitation history");
    }
    uint64_t cells = 0;
    uint32_t longest = 0;
    for (uint32_t i = 0; i < regions.Size(); ++i)
    {
        cells += regions[i].cellCount;
        longest = std::max(longest, regions[i].longestWeeks);
    }
    if (cells == 0) { return Message(base, CheckState::InvalidWorld, "the world has no cells in any region"); }
    base.measured = double(longest);
    if (longest >= mT.droughtWeeks)
    {
        return Finish(base, CheckState::Pass, "the drought detector finds a region dry for %.0f weeks (window %.0f)", double(longest),
                      base.threshold);
    }
    return Finish(base, CheckState::Fail, "the longest dry spell is %.0f weeks; the detector window is %.0f weeks", double(longest),
                  base.threshold);
}

// ---- inland_drier ------------------------------------------------------------------------------------------------

CheckRequirements T6InlandDrier::Requirements() const { return PrecipitationRequirements(mT.minWeeks); }

CheckResult T6InlandDrier::EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace*, const CheckInputs&) const
{
    CheckResult base = BaseResult(*this);
    base.threshold = 0.0;
    if (const char* why = NotReadyReason(primary, mT.minWeeks)) { return Message(base, CheckState::Pending, why); }
    const Draoi::HexWorld::Weather::WeatherTerrain& terrain = primary.Terrain();
    Dia::Core::Containers::DynamicArray<uint32_t> dist;
    if (!ComputeDistance(terrain, SourcePredicate::AnyWater, dist) || dist.Size() != primary.World().CellCount())
    {
        return Message(base, CheckState::InvalidWorld, "the terrain is inconsistent with the trace; no water distance");
    }
    const uint32_t n = dist.Size();
    uint32_t maxDist = 0;
    uint32_t landReachable = 0;
    for (uint32_t c = 0; c < n; ++c)
    {
        if (terrain.waterSource[c] != Draoi::HexWorld::WaterSource::None || dist[c] == kUnreachable) { continue; }
        ++landReachable;
        maxDist = std::max(maxDist, dist[c]);
    }
    if (landReachable == 0) { return Message(base, CheckState::InvalidWorld, "no land cell is reachable from water; the coastal band is empty"); }
    if (maxDist <= 2u * mT.bandRadius)
    {
        return Finish(base, CheckState::InvalidWorld, "the world is too small: the farthest land is %.0f steps from water, so the inland and coastal bands overlap",
                      double(maxDist));
    }
    Dia::Core::Containers::DynamicArray<uint32_t> nearCells, farCells;
    nearCells.Reserve(n);
    farCells.Reserve(n);
    for (uint32_t c = 0; c < n; ++c)
    {
        if (terrain.waterSource[c] != Draoi::HexWorld::WaterSource::None || dist[c] == kUnreachable) { continue; }
        if (dist[c] <= mT.bandRadius) { nearCells.Add(c); }
        if (dist[c] + mT.bandRadius >= maxDist) { farCells.Add(c); }
    }
    if (nearCells.Size() == 0) { return Message(base, CheckState::InvalidWorld, "the coastal band (land within the radius of water) is empty"); }
    if (farCells.Size() == 0) { return Message(base, CheckState::InvalidWorld, "the inland band is empty"); }

    const LayerId layer = IdOf(WeatherLayer::Precipitation);
    double nearSum = 0.0, farSum = 0.0;
    for (uint32_t w = 1; w <= primary.WeekCount(); ++w)
    {
        for (uint32_t i = 0; i < nearCells.Size(); ++i) { nearSum += double(primary.Cell(layer, w, nearCells[i])); }
        for (uint32_t i = 0; i < farCells.Size(); ++i) { farSum += double(primary.Cell(layer, w, farCells[i])); }
    }
    const double weeks = double(primary.WeekCount());
    const double nearMean = nearSum / (weeks * double(nearCells.Size()));
    const double farMean = farSum / (weeks * double(farCells.Size()));
    base.measured = farMean - nearMean;
    if (farMean < nearMean)
    {
        return Finish(base, CheckState::Pass, "inland mean precipitation %.6f is below the coastal mean %.6f (%.0f weeks)", farMean, nearMean, weeks);
    }
    return Finish(base, CheckState::Fail, "inland mean precipitation %.6f is not below the coastal mean %.6f (%.0f weeks)", farMean, nearMean, weeks);
}

// ---- dry_spell_4w ------------------------------------------------------------------------------------------------

CheckRequirements T6DrySpell4w::Requirements() const { return PrecipitationRequirements(mT.minWeeks); }

CheckResult T6DrySpell4w::EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace*, const CheckInputs&) const
{
    CheckResult base = BaseResult(*this);
    base.threshold = double(mT.dryWeeksMin);
    if (const char* why = NotReadyReason(primary, mT.minWeeks)) { return Message(base, CheckState::Pending, why); }
    // The helper (ComputeDrySpells) reports only each region's overall longest spell, which can start outside the window
    // while another qualifying spell starts inside it, so the window-restricted scan is done here with the same
    // definition: one cell strictly below kDryThreshold for consecutive weeks, the cell belonging to a region.
    const LayerId layer = IdOf(WeatherLayer::Precipitation);
    const uint32_t cells = primary.World().CellCount();
    const uint32_t regionCount = primary.Regions().RegionCount();
    const uint32_t weeks = primary.WeekCount();
    uint32_t inRegions = 0;
    uint32_t best = 0;
    for (uint32_t c = 0; c < cells; ++c)
    {
        const uint32_t region = primary.Regions().RegionOf(c);
        if (region >= regionCount || region >= 255u) { continue; }
        ++inRegions;
        uint32_t run = 0, start = 0;
        for (uint32_t w = 1; w <= weeks; ++w)
        {
            if (primary.Cell(layer, w, c) < kDryThreshold)
            {
                if (run == 0) { start = w; }
                ++run;
                if (start >= mT.spellStartFirst && start <= mT.spellStartLast) { best = std::max(best, run); }
            }
            else
            {
                run = 0;
            }
        }
    }
    if (inRegions == 0) { return Message(base, CheckState::InvalidWorld, "no cell belongs to a region; there is no region to find a dry spell in"); }
    base.measured = double(best);
    if (best >= mT.dryWeeksMin)
    {
        return Finish(base, CheckState::Pass, "the longest dry spell starting in weeks %.0f-%.0f is %.0f weeks", double(mT.spellStartFirst),
                      double(mT.spellStartLast), double(best));
    }
    return Finish(base, CheckState::MagnitudeMiss, "the longest dry spell starting in weeks %.0f-%.0f is %.0f weeks, below %.0f",
                  double(mT.spellStartFirst), double(mT.spellStartLast), double(best), double(mT.dryWeeksMin));
}

namespace ChecksT6 {

const std::vector<const ICheck*>& All()
{
    static const T6DroughtsFound droughts;
    static const T6InlandDrier inland;
    static const T6DrySpell4w spell;
    static const std::vector<const ICheck*> all = {&droughts, &inland, &spell};
    return all;
}

}  // namespace ChecksT6
}  // namespace WeatherTestbed
}  // namespace CoW
