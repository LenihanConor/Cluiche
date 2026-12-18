#include <DraoiHexWorldWeather/StormGenesis.h>

#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Profile/DiaProfile.h>
#include <DraoiHexWorldWeather/InfluenceKindCatalogue.h>
#include <DraoiHexWorldWeather/WeatherHash.h>

#include <algorithm>
#include <cstring>
#include <utility>
#include <vector>

namespace Draoi {
namespace HexWorld {
namespace Weather {

namespace
{
    // Fixed ids hashed for the per-group storm count: well above any real cell index, so they never collide with a cell score.
    constexpr uint64_t kGroupSalt = 0xFFFF0000ull;
    constexpr int32_t  kHalfYear = static_cast<int32_t>(StormGenesis::kDaysPerYear / 2u);

    constexpr Dia::Observation::Profile::ProfileCategory kWeatherCategory = Dia::Observation::Profile::Category::kDiaDeferredStep;

    const Dia::Core::StringCRC kStormKind("storm");
    const Dia::Core::StringCRC kWeatherSource("weather");

    // 1 at the peak day, 0 half a year away, smoothstep between (arithmetic only: the same on every platform).
    double SeasonalWeight(uint64_t stepDay, int32_t peakDay, int32_t shiftDays)
    {
        const int32_t year = static_cast<int32_t>(StormGenesis::kDaysPerYear);
        const int32_t day = static_cast<int32_t>(stepDay % StormGenesis::kDaysPerYear);
        int32_t peak = (peakDay + shiftDays) % year;
        if (peak < 0) peak += year;
        int32_t away = day > peak ? day - peak : peak - day;
        if (away > kHalfYear) away = year - away;
        const double u = static_cast<double>(away) / static_cast<double>(kHalfYear);
        return 1.0 - u * u * (3.0 - 2.0 * u);
    }

    uint32_t Steps(const Dia::Geometry2D::HexTopology& topo, uint32_t a, uint32_t b)
    {
        return Dia::Geometry2D::HexTopology::Distance(topo.ToCoord(a), topo.ToCoord(b));
    }
}

void StormGenesis::Evaluate(const WeatherFields& committed, const WeatherTerrain& terrain, const WeatherParameters& params,
                            uint64_t stepDay, uint64_t worldSeed,
                            const Dia::Core::Containers::DynamicArray<InfluenceInfo>& live,
                            Dia::Core::Containers::DynamicArray<InfluenceDesc>& out)
{
    out.RemoveAll();
    if (!params.stormGenesisEnabled || !terrain.IsConsistent()) return;
    const uint32_t width = terrain.width, height = terrain.height, n = width * height;
    if (committed.CellCount() != n) return;

    // Live storms: they count against the cap and set the spacing.
    std::vector<uint32_t> centres;
    uint32_t active = 0;
    for (uint32_t i = 0; i < live.Size(); ++i)
    {
        const InfluenceInfo& info = live[i];
        if (info.desc.kind != kStormKind) continue;
        ++active;
        if (info.desc.region.isCircle && info.desc.region.centre < n) centres.push_back(info.desc.region.centre);
    }
    const int32_t maxActive = params.stormMaxActive;
    if (maxActive <= 0 || active >= static_cast<uint32_t>(maxActive)) return;
    uint32_t room = static_cast<uint32_t>(maxActive) - active;

    // One group on a flat map. In split mode the rows north of storm.equator_latitude (a fraction of map height) and the rows
    // south of it are two groups, the south peaking half a year later, each carrying its share of the map's rate.
    const bool split = params.stormHemisphereMode == StormHemisphereMode::Split;
    const uint32_t groupCount = split ? 2u : 1u;
    auto RowFraction = [height](uint32_t y) { return height > 1u ? static_cast<float>(y) / static_cast<float>(height - 1u) : 0.0f; };
    auto GroupOfRow = [&](uint32_t y) -> uint32_t
    {
        return (split && RowFraction(y) >= params.stormEquatorLatitude) ? 1u : 0u;
    };

    uint32_t rowsInGroup[2] = { 0u, 0u };
    for (uint32_t y = 0; y < height; ++y) ++rowsInGroup[GroupOfRow(y)];

    uint32_t wanted[2] = { 0u, 0u };
    bool anyWanted = false;
    for (uint32_t g = 0; g < groupCount; ++g)
    {
        if (rowsInGroup[g] == 0u) continue;
        const double weight = SeasonalWeight(stepDay, params.stormPeakDay, g == 1u ? kHalfYear : 0);
        const double rate = static_cast<double>(params.stormRateCalm)
                          + (static_cast<double>(params.stormRateStormy) - static_cast<double>(params.stormRateCalm)) * weight;
        const double share = static_cast<double>(rowsInGroup[g]) / static_cast<double>(height);
        const double expected = rate * share;
        if (expected <= 0.0) continue;
        const double frac = WeatherHashUnit(worldSeed, stepDay, kGroupSalt + g);
        const double count = expected + frac;
        wanted[g] = count < 1.0 ? 0u : static_cast<uint32_t>(count);
        anyWanted = anyWanted || wanted[g] > 0u;
    }
    if (!anyWanted) return;

    // Candidates for the groups that want storms, ordered by hash score (ties by cell index).
    const int32_t margin = params.stormEdgeMargin < 0 ? 0 : params.stormEdgeMargin;
    std::vector<std::pair<double, uint32_t>> candidates[2];
    for (uint32_t g = 0; g < groupCount; ++g)
        if (wanted[g] > 0u) candidates[g].reserve(n);   // one allocation per step, no growth inside the per-cell scan
    for (uint32_t c = 0; c < n; ++c)
    {
        const int32_t x = static_cast<int32_t>(c % width), y = static_cast<int32_t>(c / width);
        if (x < margin || y < margin || x + margin >= static_cast<int32_t>(width) || y + margin >= static_cast<int32_t>(height)) continue;
        if (terrain.waterSource[c] != WaterSource::Ocean) continue;
        if (committed.temperature[c] < params.stormMinTemperature) continue;
        if (committed.moisture[c] < params.stormMinMoisture) continue;
        const uint32_t g = GroupOfRow(static_cast<uint32_t>(y));
        if (wanted[g] == 0u) continue;
        candidates[g].emplace_back(WeatherHashUnit(worldSeed, stepDay, c), c);
    }

    const Dia::Geometry2D::HexTopology topo(static_cast<int>(width), static_cast<int>(height));
    const int32_t spacing = params.stormMinSpacing;
    const uint32_t radius = params.stormRadius < 0 ? 0u : static_cast<uint32_t>(params.stormRadius);
    for (uint32_t g = 0; g < groupCount && room > 0u; ++g)
    {
        std::sort(candidates[g].begin(), candidates[g].end());
        uint32_t taken = 0;
        for (size_t i = 0; i < candidates[g].size() && taken < wanted[g] && room > 0u; ++i)
        {
            const uint32_t cell = candidates[g][i].second;
            bool clear = true;
            for (size_t k = 0; k < centres.size() && clear; ++k)
                clear = spacing <= 0 || Steps(topo, cell, centres[k]) >= static_cast<uint32_t>(spacing);
            if (!clear) continue;

            InfluenceDesc desc;
            desc.kind = kStormKind;
            desc.source.system = kWeatherSource;
            desc.source.entity = 0;
            desc.region.isCircle = true;
            desc.region.centre = cell;
            desc.region.radius = static_cast<uint16_t>(radius);
            desc.strength = params.stormStrength;
            desc.lifetimeWeeks = 1;
            desc.falloff = InfluenceFalloff::Smooth;
            if (out.Size() >= out.Capacity()) out.Reserve(out.Capacity() + 8u);
            out.Add(desc);
            centres.push_back(cell);
            ++taken;
            --room;
        }
    }
}

uint64_t StormGenesis::SeedFor(const WeatherTerrain& terrain)
{
    if (terrain.worldSeed != 0u) return terrain.worldSeed;
    constexpr uint64_t kOffset = 14695981039346656037ull, kPrime = 1099511628211ull;
    uint64_t h = kOffset;
    auto Mix = [&h](uint32_t v) { for (int b = 0; b < 4; ++b) { h ^= (v >> (8 * b)) & 0xFFu; h *= kPrime; } };
    Mix(terrain.width);
    Mix(terrain.height);
    for (uint32_t i = 0; i < terrain.elevation.Size(); ++i)
    {
        const float e = terrain.elevation[i];
        uint32_t bits;
        static_assert(sizeof(bits) == sizeof(e), "float is 32 bits");
        std::memcpy(&bits, &e, sizeof(bits));
        Mix(bits);
    }
    return h != 0u ? h : 1u;
}

StormGenesis::StepResult StormGenesis::AddForStep(InfluenceBook& book, const InfluenceKindCatalogue& catalogue,
                                                  const WeatherFields& committed, const WeatherTerrain& terrain,
                                                  const WeatherParameters& params, uint64_t stepDay, uint32_t addedDay, bool ready)
{
    StepResult result;
    if (!params.stormGenesisEnabled) return result;
    DIA_PROFILE_SCOPE("Weather.StormGenesis", kWeatherCategory);

    Dia::Core::Containers::DynamicArray<InfluenceInfo> live;
    book.List(live);
    for (uint32_t i = 0; i < live.Size(); ++i)
    {
        if (live[i].desc.source.system == kWeatherSource && live[i].addedDay == addedDay)
        {
            result.skippedAlreadyFired = true;
            return result;
        }
    }

    Dia::Core::Containers::DynamicArray<InfluenceDesc> picks;
    Evaluate(committed, terrain, params, stepDay, SeedFor(terrain), live, picks);
    const InfluenceRules rules = RulesFrom(params);
    const uint32_t cellCount = terrain.width * terrain.height;
    for (uint32_t i = 0; i < picks.Size(); ++i)
    {
        const InfluenceResult added = book.Add(picks[i], addedDay, rules, catalogue, cellCount, ready);
        if (added.Ok())
        {
            ++result.added;
        }
        else
        {
            if (result.rejected == 0u) result.firstReject = added.reason;
            ++result.rejected;
        }
    }
    if (result.added > 0u)
        DIA_LOG_INFO("Weather", "StormGenesis: %u storm(s) started on step day %llu (%u refused)", result.added,
                     static_cast<unsigned long long>(stepDay), result.rejected);
    return result;
}

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
