#include <DraoiHexWorldHydrology/BasinCurve.h>

#include <algorithm>
#include <vector>

namespace Draoi::HexWorld::Hydrology {

void BasinCurve::Build(const HydrologyTerrain& terrain, const BasinRecord& basin, float depthScale)
{
    mDepthScale = depthScale;
    mLevel.RemoveAll();
    mVolume.RemoveAll();

    std::vector<std::pair<float, uint32_t>> beds;
    beds.reserve(basin.cellCount);
    for (uint32_t i = 0; i < basin.cellCount; ++i)
    {
        const uint32_t cell = terrain.basinCells[basin.firstCell + i];
        beds.emplace_back(terrain.bedElevation[cell], cell);
    }
    std::sort(beds.begin(), beds.end());   // by bed, ties by ascending cell index

    mLevel.Reserve(basin.cellCount + 2);
    mVolume.Reserve(basin.cellCount + 2);
    float volume = 0.0f;
    float prevLevel = 0.0f;
    for (uint32_t i = 0; i < beds.size(); ++i)
    {
        const float level = std::min(beds[i].first, basin.spillHeight);
        if (i > 0) volume += static_cast<float>(i) * (level - prevLevel) * depthScale;   // i cells below this knot
        mLevel.Add(level);
        mVolume.Add(volume);
        prevLevel = level;
    }
    if (beds.empty())
    {
        mLevel.Add(basin.spillHeight);
        mVolume.Add(0.0f);
        return;
    }
    const float top = std::max(prevLevel, basin.spillHeight);
    volume += static_cast<float>(beds.size()) * (top - prevLevel) * depthScale;
    mLevel.Add(top);
    mVolume.Add(volume);
}

float BasinCurve::Capacity() const { return mVolume.Size() ? mVolume[mVolume.Size() - 1] : 0.0f; }
float BasinCurve::LowestBed() const { return mLevel.Size() ? mLevel[0] : 0.0f; }
float BasinCurve::SpillHeight() const { return mLevel.Size() ? mLevel[mLevel.Size() - 1] : 0.0f; }

float BasinCurve::LevelForVolume(float volume) const
{
    const uint32_t n = mLevel.Size();
    if (n == 0) return 0.0f;
    if (volume <= 0.0f) return mLevel[0];
    if (volume >= mVolume[n - 1]) return mLevel[n - 1];
    // First knot with volume >= v (>= 1 because v > 0 = mVolume[0]).
    uint32_t lo = 0, hi = n - 1;
    while (lo < hi)
    {
        const uint32_t mid = (lo + hi) / 2;
        if (mVolume[mid] >= volume) hi = mid; else lo = mid + 1;
    }
    const float dV = mVolume[lo] - mVolume[lo - 1];
    if (dV <= 0.0f) return mLevel[lo];
    return mLevel[lo - 1] + (mLevel[lo] - mLevel[lo - 1]) * ((volume - mVolume[lo - 1]) / dV);
}

float BasinCurve::VolumeForLevel(float level) const
{
    const uint32_t n = mLevel.Size();
    if (n == 0) return 0.0f;
    if (level <= mLevel[0]) return 0.0f;
    if (level >= mLevel[n - 1]) return mVolume[n - 1];
    // Last knot with level <= x (< n - 1).
    uint32_t lo = 0, hi = n - 1;
    while (hi - lo > 1)
    {
        const uint32_t mid = (lo + hi) / 2;
        if (mLevel[mid] <= level) lo = mid; else hi = mid;
    }
    // Slope between knots lo and lo+1 is depthScale * (cells with bed below the segment) = depthScale * (lo + 1).
    return mVolume[lo] + (level - mLevel[lo]) * mDepthScale * static_cast<float>(lo + 1);
}

} // namespace Draoi::HexWorld::Hydrology
