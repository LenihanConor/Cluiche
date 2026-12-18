#include <World/Hydrology/Debug/DryRiverDetector.h>

#include <DiaPathfinding/GridSearch.h>
#include <DiaPathfinding/HexNeighbours.h>

#include <vector>

namespace CoW {
namespace Hydrology {

DryRiverDetector::DryRiverDetector(uint32_t width, uint32_t height)
    : mWidth(width), mHeight(height), mTopology(static_cast<int>(width), static_cast<int>(height))
{
    Reset();
}

void DryRiverDetector::Reset()
{
    const uint32_t n = CellCount();
    mNextId = 1;
    mPrevId.RemoveAll();
    mPrevId.Reserve(n + 8);
    for (uint32_t i = 0; i < n; ++i) mPrevId.Add(0);
}

void DryRiverDetector::Detect(Dia::Core::Containers::DynamicArray<RiverDry>& events, const float* riverFlow, const float* meanFlow,
                              const uint32_t* regionOf, const DryRiverConfig& config)
{
    const uint32_t n = CellCount();
    events.RemoveAll();
    if (events.Capacity() < n + 1) events.Reserve(n + 1);

    // A river cell (meanFlow above the flood minimum) is dry when this week's flow is under the low-flow fraction.
    std::vector<uint8_t> dry(n, 0);
    for (uint32_t c = 0; c < n; ++c)
        dry[c] = (meanFlow[c] > config.floodMinFlow && riverFlow[c] < config.lowFlowFraction * meanFlow[c]) ? 1 : 0;

    std::vector<uint32_t> label(n), sizes(n);
    Dia::Pathfinding::GridSearchScratch scratch;
    Dia::Pathfinding::HexNeighbours graph(mTopology);
    const uint32_t regionCount = Dia::Pathfinding::ConnectedComponents(
        graph, [&dry](uint32_t c) { return dry[c] != 0; }, label.data(), sizes.data(), scratch);

    const uint32_t minCells = config.dryMinCells == 0 ? 1 : config.dryMinCells;
    constexpr uint32_t kNone = 0xFFFFFFFFu;
    std::vector<uint32_t> anchor(regionCount, kNone), carried(regionCount, 0);
    for (uint32_t c = 0; c < n; ++c)
    {
        const uint32_t r = label[c];
        if (r == Dia::Pathfinding::kUnreached || sizes[r] < minCells) continue;
        if (anchor[r] == kNone) anchor[r] = c;
        if (mPrevId[c] != 0 && (carried[r] == 0 || mPrevId[c] < carried[r])) carried[r] = mPrevId[c];
    }

    // A qualifying set overlapping last week's keeps that episode's id (no event); otherwise it starts one.
    std::vector<uint32_t> idOf(regionCount, 0);
    for (uint32_t c = 0; c < n; ++c)
    {
        const uint32_t r = label[c];
        if (r == Dia::Pathfinding::kUnreached || anchor[r] != c) continue;   // visit each set at its anchor
        if (carried[r] != 0) { idOf[r] = carried[r]; continue; }
        idOf[r] = mNextId++;
        RiverDry e;
        e.id = idOf[r];
        e.size = sizes[r];
        e.anchor = c;
        e.region = regionOf ? regionOf[c] : 0;
        events.Add(e);
    }

    for (uint32_t c = 0; c < n; ++c)
    {
        const uint32_t r = label[c];
        mPrevId[c] = (r == Dia::Pathfinding::kUnreached || anchor[r] == kNone) ? 0 : idOf[r];
    }
}

}  // namespace Hydrology
}  // namespace CoW
