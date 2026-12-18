#include <World/Hydrology/Debug/FloodEpisodeDetector.h>

#include <DiaPathfinding/GridSearch.h>
#include <DiaPathfinding/HexNeighbours.h>

#include <algorithm>
#include <vector>

namespace CoW {
namespace Hydrology {

namespace {

constexpr uint32_t kNoRegion = 0xFFFFFFFFu;

struct Region
{
    uint32_t size = 0;
    uint32_t anchor = 0;
    float    peakRatio = 0.0f;
    uint32_t primaryId = 0;       // oldest overlapped id, 0 = none
    uint32_t primaryOverlap = 0;  // cells shared with primaryId
    uint32_t id = 0;              // final id
    bool     isNew = false;
    bool     valid = false;
};

}  // namespace

FloodEpisodeDetector::FloodEpisodeDetector(uint32_t width, uint32_t height)
    : mWidth(width), mHeight(height), mTopology(static_cast<int>(width), static_cast<int>(height))
{
    Reset();
}

void FloodEpisodeDetector::Reset()
{
    const uint32_t n = CellCount();
    mNextId = 1;
    mPrevId.RemoveAll();
    mPrevId.Reserve(n + 8);
    for (uint32_t i = 0; i < n; ++i) mPrevId.Add(0);
    mEpisodes.RemoveAll();
}

void FloodEpisodeDetector::Detect(Dia::Core::Containers::DynamicArray<FloodStart>& starts,
                                  Dia::Core::Containers::DynamicArray<FloodEnd>& ends, const uint8_t* flooded,
                                  const float* ratio, const FloodEpisodeConfig& config)
{
    const uint32_t n = CellCount();
    starts.RemoveAll();
    ends.RemoveAll();
    if (starts.Capacity() < n + 1) starts.Reserve(n + 1);
    if (ends.Capacity() < n + 1) ends.Reserve(n + 1);

    // Connected flooded sets on the hex grid.
    std::vector<uint32_t> label(n), sizes(n);
    Dia::Pathfinding::GridSearchScratch scratch;
    Dia::Pathfinding::HexNeighbours graph(mTopology);
    const uint32_t regionCount = Dia::Pathfinding::ConnectedComponents(
        graph, [flooded](uint32_t c) { return flooded[c] != 0; }, label.data(), sizes.data(), scratch);

    const uint32_t minSize = config.minSize == 0 ? 1 : config.minSize;
    std::vector<Region> regions(regionCount);
    for (uint32_t r = 0; r < regionCount; ++r)
    {
        regions[r].size = sizes[r];
        regions[r].valid = sizes[r] >= minSize;
    }

    // Anchor (highest ratio, ties lowest index) and overlap tallies, cell order.
    std::vector<uint8_t> anchored(regionCount, 0);
    std::vector<std::pair<uint32_t, uint32_t>> pairs;   // (region, previous id)
    for (uint32_t c = 0; c < n; ++c)
    {
        const uint32_t r = label[c];
        if (r == Dia::Pathfinding::kUnreached || !regions[r].valid) continue;
        Region& reg = regions[r];
        const float v = ratio ? ratio[c] : 0.0f;
        if (!anchored[r] || v > reg.peakRatio)
        {
            anchored[r] = 1;
            reg.anchor = c;
            reg.peakRatio = v;
        }
        if (mPrevId[c] != 0) pairs.emplace_back(r, mPrevId[c]);
    }
    std::sort(pairs.begin(), pairs.end());

    // Primary id per region: the oldest previous id it overlaps (merge keeps the older id).
    for (size_t i = 0; i < pairs.size();)
    {
        size_t j = i;
        while (j < pairs.size() && pairs[j] == pairs[i]) ++j;
        Region& reg = regions[pairs[i].first];
        if (reg.primaryId == 0 || pairs[i].second < reg.primaryId)
        {
            reg.primaryId = pairs[i].second;
            reg.primaryOverlap = static_cast<uint32_t>(j - i);
        }
        i = j;
    }

    // Split: of the regions claiming one id, the largest overlap keeps it (ties: larger region, then lower index).
    std::vector<uint32_t> winner(mNextId, kNoRegion);   // indexed by previous id
    for (uint32_t r = 0; r < regionCount; ++r)
    {
        const Region& reg = regions[r];
        if (!reg.valid || reg.primaryId == 0) continue;
        uint32_t& w = winner[reg.primaryId];
        if (w == kNoRegion) { w = r; continue; }
        const Region& cur = regions[w];
        if (reg.primaryOverlap > cur.primaryOverlap || (reg.primaryOverlap == cur.primaryOverlap && reg.size > cur.size))
            w = r;
    }

    // Episodes continue (carry id) or start (new id); carried episodes keep ascending id order.
    Dia::Core::Containers::DynamicArray<Episode> next;
    next.Reserve(mEpisodes.Size() + regionCount + 8);
    std::vector<uint8_t> carried(mEpisodes.Size(), 0);
    auto episodeIndex = [this](uint32_t id) -> uint32_t {
        uint32_t lo = 0, hi = mEpisodes.Size();
        while (lo < hi)
        {
            const uint32_t mid = (lo + hi) / 2;
            if (mEpisodes[mid].id < id) lo = mid + 1; else hi = mid;
        }
        return lo;
    };
    for (uint32_t r = 0; r < regionCount; ++r)
    {
        Region& reg = regions[r];
        if (!reg.valid) continue;
        if (reg.primaryId != 0 && winner[reg.primaryId] == r)
        {
            reg.id = reg.primaryId;
            const uint32_t e = episodeIndex(reg.id);
            carried[e] = 1;
            Episode ep = mEpisodes[e];
            ep.weeks += 1;
            ep.peakSize = std::max(ep.peakSize, reg.size);
            next.Add(ep);
        }
    }
    // Ends: previous episodes with no successor (finished, or absorbed by a merge), ascending id.
    for (uint32_t e = 0; e < mEpisodes.Size(); ++e)
    {
        if (carried[e]) continue;
        FloodEnd end;
        end.id = mEpisodes[e].id;
        end.weeks = mEpisodes[e].weeks;
        end.peakSize = mEpisodes[e].peakSize;
        ends.Add(end);
    }
    // Starts in region (cell) order.
    for (uint32_t r = 0; r < regionCount; ++r)
    {
        Region& reg = regions[r];
        if (!reg.valid || reg.id != 0) continue;
        reg.id = mNextId++;
        reg.isNew = true;
        Episode ep;
        ep.id = reg.id;
        ep.weeks = 1;
        ep.peakSize = reg.size;
        next.Add(ep);
        FloodStart s;
        s.id = reg.id;
        s.size = reg.size;
        s.anchor = reg.anchor;
        s.peakRatio = reg.peakRatio;
        starts.Add(s);
    }

    // Carried episodes were added in region order, which is not id order after merges or splits: restore id order.
    std::vector<Episode> sorted(next.Size());
    for (uint32_t i = 0; i < next.Size(); ++i) sorted[i] = next[i];
    std::sort(sorted.begin(), sorted.end(), [](const Episode& a, const Episode& b) { return a.id < b.id; });
    mEpisodes.RemoveAll();
    if (mEpisodes.Capacity() < sorted.size() + 8) mEpisodes.Reserve(static_cast<uint32_t>(sorted.size()) + 8);
    for (const Episode& e : sorted) mEpisodes.Add(e);

    for (uint32_t c = 0; c < n; ++c)
    {
        const uint32_t r = label[c];
        mPrevId[c] = (r == Dia::Pathfinding::kUnreached || !regions[r].valid) ? 0 : regions[r].id;
    }
}

}  // namespace Hydrology
}  // namespace CoW
