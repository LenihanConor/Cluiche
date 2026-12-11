// A4 Weather Feature 6: the preset "inland" / "seaward" direction clause.
#include <DraoiHexWorldWeather/InlandDirection.h>
#include <DraoiHexWorldWeather/WindDirection.h>

#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DiaPathfinding/GridSearch.h>
#include <DiaPathfinding/HexNeighbours.h>

#include <math.h>
#include <vector>

namespace Draoi {
namespace HexWorld {
namespace Weather {

namespace
{
    constexpr float kHalfSqrt3 = 0.8660254037844386f;
}

bool ResolveInlandDirection(const Dia::Geometry2D::HexTopology& topology, const uint32_t* distance,
                            const uint32_t* selectorCells, uint32_t selectorCount,
                            InlandKind kind, uint8_t& outDirection)
{
    // Every direction vector is (a * sqrt3/2, b / 2) with small integers a, b, so the sums are exact in
    // integers and a cancelling configuration gives exactly zero.
    int64_t sumA = 0;
    int64_t sumB = 0;
    for (uint32_t i = 0; i < selectorCount; ++i)
    {
        const uint32_t cell = selectorCells[i];
        const uint32_t dc = distance[cell];
        if (dc == Dia::Pathfinding::kUnreached) { continue; }
        for (uint32_t d = 0; d < Dia::Geometry2D::kHexDirections; ++d)
        {
            const uint32_t n = topology.NeighbourAt(cell, d);
            if (n == Dia::Geometry2D::kNoCell) { continue; }
            const uint32_t dn = distance[n];
            if (dn == Dia::Pathfinding::kUnreached) { continue; }
            const int64_t delta = static_cast<int64_t>(dn) - static_cast<int64_t>(dc);
            const int64_t a = static_cast<int64_t>(lroundf(kDirectionVectors[d].x / kHalfSqrt3));
            const int64_t b = static_cast<int64_t>(lroundf(kDirectionVectors[d].y * 2.0f));
            sumA += a * delta;
            sumB += b * delta;
        }
    }
    if (sumA == 0 && sumB == 0) { return false; }
    if (kind == InlandKind::Seaward) { sumA = -sumA; sumB = -sumB; }

    // y is down in world space; the snap angle is on-screen counter-clockwise.
    const double x = static_cast<double>(sumA) * static_cast<double>(kHalfSqrt3);
    const double y = static_cast<double>(sumB) * 0.5;
    const float angle = static_cast<float>(atan2(-y, x));
    const uint32_t column = selectorCount > 0
        ? static_cast<uint32_t>(topology.ToCoord(selectorCells[0]).x) : 0u;
    outDirection = SnapWindDirection(angle, column);
    return true;
}

bool ResolveInlandDirectionFromWater(const Dia::Geometry2D::HexTopology& topology, const uint8_t* waterMask,
                                     const uint32_t* selectorCells, uint32_t selectorCount,
                                     InlandKind kind, uint8_t& outDirection)
{
    const uint32_t cellCount = topology.CellCount();
    std::vector<Dia::Pathfinding::StepSeed> seeds;
    for (uint32_t c = 0; c < cellCount; ++c)
    {
        if (waterMask[c] != 0) { seeds.push_back({ c, 0u, 0u }); }
    }
    std::vector<uint32_t> steps(static_cast<size_t>(cellCount) + 1, Dia::Pathfinding::kUnreached);
    const Dia::Pathfinding::HexNeighbours graph(topology);
    Dia::Pathfinding::GridSearchScratch scratch;
    Dia::Pathfinding::MultiSourceSteps(graph, seeds.data(), static_cast<uint32_t>(seeds.size()),
                                       [](uint32_t) { return true; }, cellCount, steps.data(), nullptr, scratch);
    return ResolveInlandDirection(topology, steps.data(), selectorCells, selectorCount, kind, outDirection);
}

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
