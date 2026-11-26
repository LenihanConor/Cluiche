#include <DraoiHexWorldWeather/ClimateCycles.h>

#include <DiaObservation/Log/DiaLog.h>
#include <DraoiHexWorldWeather/ClimateCycleFile.h>

#include <cmath>
#include <cstdio>

namespace Draoi {
namespace HexWorld {
namespace Weather {

double PhaseAt(const ClimateCycleDef& def, uint64_t day)
{
    if (def.periodDays == 0) { return 0.0; }
    const uint64_t period = def.periodDays;
    const uint64_t pos = ((def.hasPinned ? static_cast<uint64_t>(def.pinnedPhaseDays) : day) + def.phaseDays) % period;
    return static_cast<double>(pos) / static_cast<double>(period);
}

double WaveAtPhase(const ClimateCycleDef& def, double u)
{
    if (def.shape == CycleShape::Sine)
    {
        return std::cos(2.0 * 3.14159265358979323846 * u);
    }

    const unsigned int n = def.keyframes.Size();
    if (n == 0) { return 0.0; }
    if (u <= static_cast<double>(def.keyframes[0u].u)) { return static_cast<double>(def.keyframes[0u].value); }
    for (unsigned int i = 0; i + 1 < n; ++i)
    {
        const double u0 = static_cast<double>(def.keyframes[i].u);
        const double u1 = static_cast<double>(def.keyframes[i + 1].u);
        if (u <= u1)
        {
            const double v0 = static_cast<double>(def.keyframes[i].value);
            const double v1 = static_cast<double>(def.keyframes[i + 1].value);
            if (u == u1) { return v1; }
            return v0 + (v1 - v0) * ((u - u0) / (u1 - u0));
        }
    }
    return static_cast<double>(def.keyframes[n - 1].value);
}

double WaveAt(const ClimateCycleDef& def, uint64_t day)
{
    return WaveAtPhase(def, PhaseAt(def, day));
}

// ---- ClimateCycles (runtime) ----

namespace
{
    const uint32_t kNoWeights = 0xFFFFFFFFu;

    double ClampD(double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }
}

int ClimateCycles::IndexOf(Dia::Core::StringCRC id) const
{
    for (uint32_t i = 0; i < mSet.cycles.Size(); ++i)
    {
        if (mSet.cycles[i].id == id) { return static_cast<int>(i); }
    }
    return -1;
}

void ClimateCycles::Warn(const char* what, Dia::Core::StringCRC id)
{
    ++mWarningCount;
    DIA_LOG_WARNING("Weather", "ClimateCycles: %s: unknown cycle id '%s'", what, id.AsChar());
}

bool ClimateCycles::Initialise(const ClimateCycleSet& set, const WeatherTerrain& terrain, const ClimateStartSpec& start,
                               uint64_t worldSeed, const Dia::Core::Containers::DynamicArray<uint16_t>* regionOfCell)
{
    // Pass 1: validate everything; nothing is written to the members until it all passes.
    if (!terrain.IsConsistent())
    {
        ++mWarningCount;
        std::snprintf(mLastError, sizeof(mLastError), "terrain is not consistent");
        DIA_LOG_WARNING("Weather", "ClimateCycles::Initialise rejected: %s", mLastError);
        return false;
    }
    const uint32_t n = terrain.latitude.Size();

    for (uint32_t i = 0; i < set.cycles.Size(); ++i)
    {
        const ClimateCycleDef& d = set.cycles[i];
        if (d.pattern.type != CyclePatternType::Regions) { continue; }

        if (regionOfCell == nullptr || regionOfCell->Size() != n)
        {
            ++mWarningCount;
            std::snprintf(mLastError, sizeof(mLastError), "cycle '%s': REGIONS pattern needs regionOfCell with %u entries (got %s)",
                          d.idText, n, regionOfCell == nullptr ? "none" : "a different size");
            DIA_LOG_WARNING("Weather", "ClimateCycles::Initialise rejected: %s", mLastError);
            return false;
        }
        for (uint32_t r = 0; r < d.pattern.regionIds.Size(); ++r)
        {
            const uint16_t wanted = d.pattern.regionIds[r];
            bool found = false;
            for (uint32_t c = 0; c < n && !found; ++c) { found = ((*regionOfCell)[c] == wanted); }
            if (!found)
            {
                ++mWarningCount;
                std::snprintf(mLastError, sizeof(mLastError), "cycle '%s': region id %u is not in regionOfCell", d.idText,
                              static_cast<unsigned>(wanted));
                DIA_LOG_WARNING("Weather", "ClimateCycles::Initialise rejected: %s", mLastError);
                return false;
            }
        }
    }

    // Pass 2: commit.
    mSet = set;
    const uint32_t unmatched = ApplyClimateStart(mSet, start, worldSeed);
    if (unmatched > 0)
    {
        DIA_LOG_WARNING("Weather", "ClimateCycles::Initialise: %u climate start id(s) matched no cycle", unmatched);
    }
    mCellCount = n;
    mLastError[0] = '\0';

    uint32_t stored = 0;
    for (uint32_t i = 0; i < mSet.cycles.Size(); ++i)
    {
        if (mSet.cycles[i].pattern.type != CyclePatternType::Global) { ++stored; }
    }
    mWeights.RemoveAll();
    mWeights.Reserve(stored * n);
    mWeightOffset.RemoveAll();

    for (uint32_t i = 0; i < mSet.cycles.Size(); ++i)
    {
        const CyclePattern& p = mSet.cycles[i].pattern;
        if (p.type == CyclePatternType::Global)
        {
            mWeightOffset.Add(kNoWeights);
            continue;
        }
        mWeightOffset.Add(mWeights.Size());
        for (uint32_t c = 0; c < n; ++c)
        {
            float w = 1.0f;   // TODO task 8: CoastInland weights (1 everywhere until then)
            if (p.type == CyclePatternType::Latitude)
            {
                w = p.a + (p.b - p.a) * terrain.latitude[c];
            }
            else if (p.type == CyclePatternType::Regions)
            {
                w = 0.0f;
                const uint16_t region = (*regionOfCell)[c];
                for (uint32_t r = 0; r < p.regionIds.Size(); ++r)
                {
                    if (p.regionIds[r] == region) { w = p.a; break; }
                }
            }
            mWeights.Add(w);
        }
    }
    return true;
}

double ClimateCycles::PhaseAt(uint32_t cycleIndex, uint64_t day) const
{
    if (cycleIndex >= mSet.cycles.Size()) { return 0.0; }
    return ::Draoi::HexWorld::Weather::PhaseAt(mSet.cycles[cycleIndex], day);
}

double ClimateCycles::WaveAt(uint32_t cycleIndex, uint64_t day) const
{
    if (cycleIndex >= mSet.cycles.Size()) { return 0.0; }
    return ::Draoi::HexWorld::Weather::WaveAt(mSet.cycles[cycleIndex], day);
}

void ClimateCycles::Evaluate(uint64_t day, ClimateOffsets& out) const
{
    // Each enabled cycle's wave is computed once; disabled cycles are skipped by a branch before any multiply.
    double   ampT[kMaxClimateCycles], ampE[kMaxClimateCycles], ampW[kMaxClimateCycles], wave[kMaxClimateCycles];
    uint32_t offset[kMaxClimateCycles];
    uint32_t m = 0;
    for (uint32_t i = 0; i < mSet.cycles.Size(); ++i)
    {
        const ClimateCycleDef& d = mSet.cycles[i];
        if (!d.enabled) { continue; }
        ampT[m] = static_cast<double>(d.amplitude.temperature);
        ampE[m] = static_cast<double>(d.amplitude.evaporation);
        ampW[m] = static_cast<double>(d.amplitude.windLatitudeShift);
        wave[m] = ::Draoi::HexWorld::Weather::WaveAt(d, day);
        offset[m] = mWeightOffset[i];
        ++m;
    }

    if (m == 0 || out.tempOffset.Size() != mCellCount || out.evapMultiplier.Size() != mCellCount ||
        out.windShift.Size() != mCellCount)
    {
        out.active = false;
        return;
    }
    out.active = true;

    for (uint32_t c = 0; c < mCellCount; ++c)
    {
        double st = 0.0, se = 0.0, sw = 0.0;
        for (uint32_t k = 0; k < m; ++k)
        {
            const double w = (offset[k] == kNoWeights) ? 1.0 : static_cast<double>(mWeights[offset[k] + c]);
            st += ampT[k] * w * wave[k];
            se += ampE[k] * w * wave[k];
            sw += ampW[k] * w * wave[k];
        }
        out.tempOffset[c]     = static_cast<float>(ClampD(st, -0.3, 0.3));
        out.evapMultiplier[c] = static_cast<float>(ClampD(1.0 + se, 0.25, 2.0));
        out.windShift[c]      = static_cast<float>(ClampD(sw, -0.25, 0.25));
    }
}

bool ClimateCycles::SetEnabled(Dia::Core::StringCRC id, bool enabled)
{
    const int i = IndexOf(id);
    if (i < 0) { Warn("SetEnabled", id); return false; }
    mSet.cycles[static_cast<uint32_t>(i)].enabled = enabled;
    return true;
}

bool ClimateCycles::Pin(Dia::Core::StringCRC id, uint32_t pinnedPhaseDays)
{
    const int i = IndexOf(id);
    if (i < 0) { Warn("Pin", id); return false; }
    ClimateCycleDef& d = mSet.cycles[static_cast<uint32_t>(i)];
    d.hasPinned = true;
    d.pinnedPhaseDays = pinnedPhaseDays;
    return true;
}

bool ClimateCycles::Unpin(Dia::Core::StringCRC id)
{
    const int i = IndexOf(id);
    if (i < 0) { Warn("Unpin", id); return false; }
    mSet.cycles[static_cast<uint32_t>(i)].hasPinned = false;
    return true;
}

void ClimateCycles::DisableAll()
{
    for (uint32_t i = 0; i < mSet.cycles.Size(); ++i) { mSet.cycles[i].enabled = false; }
}

ClimatePhaseState ClimateCycles::GetPhaseState(uint32_t cycleIndex) const
{
    ClimatePhaseState s;
    if (cycleIndex >= mSet.cycles.Size()) { return s; }
    const ClimateCycleDef& d = mSet.cycles[cycleIndex];
    s.id = d.id;
    s.enabled = d.enabled;
    s.phaseDays = d.phaseDays;
    s.pinned = d.hasPinned;
    s.pinnedPhaseDays = d.pinnedPhaseDays;
    return s;
}

void ClimateCycles::RestorePhaseState(const ClimatePhaseState& state)
{
    const int i = IndexOf(state.id);
    if (i < 0) { Warn("RestorePhaseState", state.id); return; }
    ClimateCycleDef& d = mSet.cycles[static_cast<uint32_t>(i)];
    d.enabled = state.enabled;
    d.phaseDays = state.phaseDays;
    d.hasPinned = state.pinned;
    d.pinnedPhaseDays = state.pinnedPhaseDays;
}

const float* ClimateCycles::CellWeights(uint32_t cycleIndex) const
{
    if (cycleIndex >= mWeightOffset.Size() || mWeightOffset[cycleIndex] == kNoWeights) { return nullptr; }
    return &mWeights[mWeightOffset[cycleIndex]];
}

}  // namespace Weather
}  // namespace HexWorld
}  // namespace Draoi
