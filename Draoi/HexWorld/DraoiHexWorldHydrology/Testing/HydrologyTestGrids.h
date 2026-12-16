// Hand-built HydrologyTerrain grids on the real hex layout (flat-top odd-q, Dia::Geometry2D::HexTopology), shared by
// Feature 1 (Initialise) and Feature 2 tests. Pure builders, header-only. All grids stay under 12x8 cells.
// flowDirection: 0..5 = a hex direction (0=NE 1=N 2=NW 3=SW 4=S 5=SE), 6 = sink.
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-data.md
#pragma once

#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DraoiHexWorldHydrology/HydrologyTypes.h>

#include <algorithm>
#include <cstdint>

namespace Draoi::HexWorld::Hydrology {

namespace TestGridDetail {

constexpr uint32_t kWidth  = 10;
constexpr uint32_t kHeight = 8;

inline uint32_t Idx(const HydrologyTerrain& t, uint32_t x, uint32_t y) { return y * t.width + x; }

template <class T>
void FillArray(Dia::Core::Containers::DynamicArray<T>& a, uint32_t n, T v)
{
    a.RemoveAll();
    a.Reserve(n + 8);
    for (uint32_t i = 0; i < n; ++i) a.Add(v);
}

// Flat terrain at elevation 10, bed == elevation, every cell a sink, no rivers, no basins.
inline HydrologyTerrain BlankSized(uint32_t width, uint32_t height)
{
    HydrologyTerrain t;
    t.width = static_cast<uint16_t>(width);
    t.height = static_cast<uint16_t>(height);
    const uint32_t n = width * height;
    FillArray<float>(t.elevation, n, 10.0f);
    FillArray<float>(t.bedElevation, n, 10.0f);
    FillArray<uint8_t>(t.flowDirection, n, 6);
    FillArray<uint8_t>(t.waterSource, n, 0);
    FillArray<uint8_t>(t.isRiver, n, 0);
    FillArray<uint8_t>(t.isProtected, n, 0);
    FillArray<uint8_t>(t.terrainType, n, 0);
    FillArray<float>(t.soilDepthMult, n, 1.0f);
    FillArray<BiomeIndex>(t.biome, n, 0);
    FillArray<float>(t.flowAccumulation, n, 0.0f);
    t.basinCells.RemoveAll();
    t.basinCells.Reserve(n + 8);
    t.basins.RemoveAll();
    t.basins.Reserve(16);
    return t;
}

inline HydrologyTerrain Blank() { return BlankSized(kWidth, kHeight); }

// A basin whose footprint is the vertical run (x, y0..y0+count-1) (N/S neighbours, so contiguous on any column parity).
// The spill cell is the cell just south of the run, outside the footprint, at elevation spillHeight.
// Lake: cell elevation = spillHeight (the surface), bed = beds[i]. Dry: elevation = bed = beds[i].
inline void AddColumnBasin(HydrologyTerrain& t, uint32_t x, uint32_t y0, uint32_t count, const float* beds,
                           float spillHeight, bool isLake)
{
    BasinRecord r{};
    r.firstCell = t.basinCells.Size();
    r.cellCount = count;
    r.spillHeight = spillHeight;
    r.spillCell = Idx(t, x, y0 + count);
    r.isLake = isLake ? 1 : 0;
    for (uint32_t i = 0; i < count; ++i)
    {
        const uint32_t c = Idx(t, x, y0 + i);
        t.basinCells.Add(c);
        t.bedElevation[c] = beds[i];
        t.elevation[c] = isLake ? spillHeight : beds[i];
    }
    t.elevation[r.spillCell] = spillHeight;
    t.bedElevation[r.spillCell] = spillHeight;
    t.basins.Add(r);
}

// River chain from (sx, sy): cell i flows in dirs[i]; the last cell is a sink. Every cell has isRiver = 1.
inline void AddRiverChain(HydrologyTerrain& t, uint32_t sx, uint32_t sy, const uint8_t* dirs, uint32_t n)
{
    const Dia::Geometry2D::HexTopology topo(t.width, t.height);
    uint32_t c = Idx(t, sx, sy);
    for (uint32_t i = 0; i < n; ++i)
    {
        t.isRiver[c] = 1;
        t.flowDirection[c] = dirs[i];
        const uint32_t next = topo.NeighbourAt(c, dirs[i]);
        if (next == Dia::Geometry2D::kNoCell) return;
        c = next;
    }
    t.isRiver[c] = 1;
    t.flowDirection[c] = 6;
}

} // namespace TestGridDetail

// AC: basin and river initialisation on a mixed world. Two lake basins (columns x=1 and x=4, rows 1..4, spill south at
// row 5), one dry real basin (column x=8, rows 1..4), and a 6-cell river chain (2,7)->(7,6) alternating NE / SE so both
// column parities are exercised. Spill height 9, beds 7.5..8.5, so spillHeight is above every footprint bed.
inline HydrologyTerrain MakeTwoLakesDryBasinRiver()
{
    using namespace TestGridDetail;
    HydrologyTerrain t = Blank();
    const float beds[4] = { 8.0f, 7.5f, 7.5f, 8.5f };
    AddColumnBasin(t, 1, 1, 4, beds, 9.0f, true);
    AddColumnBasin(t, 4, 1, 4, beds, 9.0f, true);
    AddColumnBasin(t, 8, 1, 4, beds, 9.0f, false);
    const uint8_t dirs[5] = { 0, 5, 0, 5, 0 };
    AddRiverChain(t, 2, 7, dirs, 5);
    return t;
}

// AC: tiny-basin handling (min cells / min capacity). Depth scale 20 (the default); capacity V = sum(spill - bed) * 20,
// spill height 9 everywhere:
//   basin 0: 2 cells (column 1, rows 1..2), beds 9 - 1/64            -> V = 0.625   (below 1.0)
//   basin 1: 5 cells (column 3, rows 1..5), beds 9 - 0.005           -> V = 0.5     (below 1.0)
//   basin 2: 4 cells (column 5, rows 1..4), beds 9 - 0.01875         -> V = 1.5     (above 1.0)
//   basin 3: 2 cells (column 7, rows 1..2), beds 8.9, isLake = 1     -> V = 4.0     (tiny lake)
inline HydrologyTerrain MakeTinyDepressions()
{
    using namespace TestGridDetail;
    HydrologyTerrain t = Blank();
    const float b2[2] = { 9.0f - 0.015625f, 9.0f - 0.015625f };
    const float b5[5] = { 8.995f, 8.995f, 8.995f, 8.995f, 8.995f };
    const float b4[4] = { 8.98125f, 8.98125f, 8.98125f, 8.98125f };
    const float bl[2] = { 8.9f, 8.9f };
    AddColumnBasin(t, 1, 1, 2, b2, 9.0f, false);
    AddColumnBasin(t, 3, 1, 5, b5, 9.0f, false);
    AddColumnBasin(t, 5, 1, 4, b4, 9.0f, false);
    AddColumnBasin(t, 7, 1, 2, bl, 9.0f, true);
    return t;
}

// AC: dry basin with flow crossing it. Dry basin = column x=3, rows 1..6 (6 cells); the pit (bed 7) is the interior cell
// at row 3. Every footprint cell's world-generation flowDirection is 4 (S), crossing the basin toward the spill cell
// (3,7), not toward the pit. Spill height 9.
inline HydrologyTerrain MakeDryBasinCrossedBySpillDirections()
{
    using namespace TestGridDetail;
    HydrologyTerrain t = Blank();
    const float beds[6] = { 8.5f, 8.0f, 7.0f, 8.0f, 8.0f, 8.5f };
    AddColumnBasin(t, 3, 1, 6, beds, 9.0f, false);
    for (uint32_t y = 1; y <= 6; ++y) t.flowDirection[Idx(t, 3, y)] = 4;
    return t;
}

// AC: lakes-only world (basinsFromLakesOnly = true, only lake basins).
inline HydrologyTerrain MakeLakesOnlyWorld()
{
    using namespace TestGridDetail;
    HydrologyTerrain t = Blank();
    t.basinsFromLakesOnly = true;
    const float beds[4] = { 8.0f, 7.5f, 7.5f, 8.5f };
    AddColumnBasin(t, 1, 1, 4, beds, 9.0f, true);
    AddColumnBasin(t, 4, 1, 4, beds, 9.0f, true);
    return t;
}

// AC: invalid lakes-only input: basinsFromLakesOnly = true yet a non-lake (dry) basin is present.
inline HydrologyTerrain MakeLakesOnlyWorldWithDryBasin()
{
    using namespace TestGridDetail;
    HydrologyTerrain t = MakeLakesOnlyWorld();
    const float beds[4] = { 8.0f, 7.5f, 7.5f, 8.5f };
    AddColumnBasin(t, 8, 1, 4, beds, 9.0f, false);
    return t;
}

// AC: pit tie rule (lowest bed, ties lowest cell index). Lake column x=3 rows 1..4, beds { 8, 7, 7, 7.5 }: rows 2 and 3
// tie for the lowest bed. basinCells is then reversed so the tied cell listed first is NOT the lowest index; a pit
// chosen by list order would be (3,3), the rule picks (3,2).
inline HydrologyTerrain MakeTiedPitBasin()
{
    using namespace TestGridDetail;
    HydrologyTerrain t = Blank();
    const float beds[4] = { 8.0f, 7.0f, 7.0f, 7.5f };
    AddColumnBasin(t, 3, 1, 4, beds, 9.0f, true);
    uint32_t* cells = &t.basinCells[0];
    std::reverse(cells, cells + 4);
    return t;
}

// AC: invalid flow input, a flow cycle. (2,2) -NE(0)-> (3,1) -S(4)-> (3,2) -NW(2)-> (2,2).
inline HydrologyTerrain MakeFlowCycle()
{
    using namespace TestGridDetail;
    HydrologyTerrain t = Blank();
    t.flowDirection[Idx(t, 2, 2)] = 0;
    t.flowDirection[Idx(t, 3, 1)] = 4;
    t.flowDirection[Idx(t, 3, 2)] = 2;
    return t;
}

// AC: invalid basin input, spill cell above spill height. Dry basin column x=2 rows 1..4, spill height 9, spill cell
// (2,5) elevation 9.5.
inline HydrologyTerrain MakeSpillCellAboveSpillHeight()
{
    using namespace TestGridDetail;
    HydrologyTerrain t = Blank();
    const float beds[4] = { 8.0f, 7.5f, 7.5f, 8.5f };
    AddColumnBasin(t, 2, 1, 4, beds, 9.0f, false);
    t.elevation[Idx(t, 2, 5)] = 9.5f;
    t.bedElevation[Idx(t, 2, 5)] = 9.5f;
    return t;
}

// AC: invalid river input, a river leaving a footprint other than through the spill. Dry basin column x=2 rows 1..4,
// spill (2,5). River cell (2,2) flows NE(0) to (3,1): outside the footprint and not the spill cell.
inline HydrologyTerrain MakeRiverLeavingFootprint()
{
    using namespace TestGridDetail;
    HydrologyTerrain t = Blank();
    const float beds[4] = { 8.0f, 7.5f, 7.5f, 8.5f };
    AddColumnBasin(t, 2, 1, 4, beds, 9.0f, false);
    t.isRiver[Idx(t, 2, 2)] = 1;
    t.flowDirection[Idx(t, 2, 2)] = 0;
    t.isRiver[Idx(t, 3, 1)] = 1;
    t.flowDirection[Idx(t, 3, 1)] = 6;
    return t;
}

// AC 10a, 11: one river chain of n cells (n <= 8) down column x=2 from row 0, flowing S (4); the last cell is a sink.
// Cell i has elevation 10 - i * drop (bed equal), so every cell but the last has a downstream drop of exactly `drop`.
inline HydrologyTerrain MakeChain(uint32_t n, float drop)
{
    using namespace TestGridDetail;
    HydrologyTerrain t = Blank();
    const uint8_t dirs[8] = { 4, 4, 4, 4, 4, 4, 4, 4 };
    AddRiverChain(t, 2, 0, dirs, n - 1);
    for (uint32_t i = 0; i < n; ++i)
    {
        t.elevation[Idx(t, 2, i)] = 10.0f - static_cast<float>(i) * drop;
        t.bedElevation[Idx(t, 2, i)] = t.elevation[Idx(t, 2, i)];
    }
    return t;
}

// AC 10, 10a, 12: a long river chain of n cells (any n) down column x=0 of a 2 x n grid, flowing S (4); the last cell is a sink.
// Cell i has elevation 100 - i * drop (bed equal). Use MarkOcean on the last cell for a sea mouth.
inline HydrologyTerrain MakeLongChain(uint32_t n, float drop)
{
    using namespace TestGridDetail;
    HydrologyTerrain t = BlankSized(2, n);
    for (uint32_t i = 0; i < n; ++i)
    {
        const uint32_t c = Idx(t, 0, i);
        t.isRiver[c] = 1;
        t.flowDirection[c] = i + 1 < n ? 4 : 6;
        t.elevation[c] = 100.0f - static_cast<float>(i) * drop;
        t.bedElevation[c] = t.elevation[c];
    }
    return t;
}

// AC 12: two independent 4-cell river chains, columns x=2 (drop 2.0 per cell, steep) and x=6 (drop 0.1 per cell, flat),
// from row 0 flowing S; the last cell of each is a sink.
inline HydrologyTerrain MakeSteepAndFlatChains()
{
    using namespace TestGridDetail;
    HydrologyTerrain t = Blank();
    const uint8_t dirs[3] = { 4, 4, 4 };
    AddRiverChain(t, 2, 0, dirs, 3);
    AddRiverChain(t, 6, 0, dirs, 3);
    for (uint32_t i = 0; i < 4; ++i)
    {
        t.elevation[Idx(t, 2, i)] = t.bedElevation[Idx(t, 2, i)] = 10.0f - static_cast<float>(i) * 2.0f;
        t.elevation[Idx(t, 6, i)] = t.bedElevation[Idx(t, 6, i)] = 10.0f - static_cast<float>(i) * 0.1f;
    }
    return t;
}

// AC 10, 12 (Ocean terminal): marks each listed cell with the Ocean biome. Out-of-range indices are ignored.
inline void MarkOcean(HydrologyTerrain& t, const Dia::Core::Containers::DynamicArray<uint32_t>& cells, BiomeIndex oceanBiome)
{
    for (uint32_t i = 0; i < cells.Size(); ++i)
        if (cells[i] < t.biome.Size()) t.biome[cells[i]] = oceanBiome;
}

// AC 11: two independent river chains of 4 cells each, columns x=2 and x=6 from row 0, flowing S, drop 0.5 per cell.
inline HydrologyTerrain MakeTwoChains()
{
    using namespace TestGridDetail;
    HydrologyTerrain t = Blank();
    const uint8_t dirs[3] = { 4, 4, 4 };
    AddRiverChain(t, 2, 0, dirs, 3);
    AddRiverChain(t, 6, 0, dirs, 3);
    for (uint32_t i = 0; i < 4; ++i)
        for (uint32_t x : { 2u, 6u })
        {
            t.elevation[Idx(t, x, i)] = 10.0f - static_cast<float>(i) * 0.5f;
            t.bedElevation[Idx(t, x, i)] = t.elevation[Idx(t, x, i)];
        }
    return t;
}

// AC 11: a confluence. Target T = (4,4) flows S to (4,5), a sink. Two river cells feed T: its N neighbour (4,3) flowing S
// and its NW neighbour (flowing SE, the opposite direction). Elevations: feeders 10, T 9, (4,5) 8. The feeders share no
// edge with each other: they are joined only through T, so one tree needs the adapter to visit upstream as well as down.
inline HydrologyTerrain MakeConfluence()
{
    using namespace TestGridDetail;
    HydrologyTerrain t = Blank();
    const Dia::Geometry2D::HexTopology topo(t.width, t.height);
    const uint32_t target = Idx(t, 4, 4);
    const uint32_t down = topo.NeighbourAt(target, 4);
    const uint32_t feederN = topo.NeighbourAt(target, 1);
    const uint32_t feederNW = topo.NeighbourAt(target, 2);
    t.isRiver[target] = 1; t.flowDirection[target] = 4;
    t.isRiver[down] = 1;   t.flowDirection[down] = 6;
    t.isRiver[feederN] = 1;  t.flowDirection[feederN] = 4;
    t.isRiver[feederNW] = 1; t.flowDirection[feederNW] = 5;
    t.elevation[feederN] = t.elevation[feederNW] = 10.0f;
    t.elevation[target] = 9.0f;
    t.elevation[down] = 8.0f;
    for (uint32_t c : { feederN, feederNW, target, down }) t.bedElevation[c] = t.elevation[c];
    return t;
}

// AC 11: a lake basin joined to rivers on both sides. Lake column x=1 rows 1..4 (spill height 9, spill cell (1,5)). An
// inflow river cell (1,0) flows S into the footprint; the spill cell (1,5) is a river cell flowing S to the sink (1,6).
inline HydrologyTerrain MakeBasinWithInflowAndOutflow()
{
    using namespace TestGridDetail;
    HydrologyTerrain t = Blank();
    const float beds[4] = { 8.0f, 7.5f, 7.5f, 8.5f };
    AddColumnBasin(t, 1, 1, 4, beds, 9.0f, true);
    t.isRiver[Idx(t, 1, 0)] = 1; t.flowDirection[Idx(t, 1, 0)] = 4;
    t.isRiver[Idx(t, 1, 5)] = 1; t.flowDirection[Idx(t, 1, 5)] = 4;
    t.isRiver[Idx(t, 1, 6)] = 1; t.flowDirection[Idx(t, 1, 6)] = 6;
    t.elevation[Idx(t, 1, 6)] = 8.0f; t.bedElevation[Idx(t, 1, 6)] = 8.0f;
    return t;
}

// AC 17: three one-cell lake basins in series down column x=1. Inflow river cell (1,0); lake A at (1,1) (bed 8.0), spill cell
// (1,2); lake B at (1,3) (bed 7.5), spill cell (1,4); lake C at (1,5) (bed 8.2), spill cell (1,6); mouth cell (1,7) (a sink;
// tests mark it Ocean). Spill height 9 everywhere. Every spill cell and the inflow cell is a river cell flowing S (4), so a
// spill delivers straight into the next lake's footprint cell.
inline HydrologyTerrain MakeBasinChain3()
{
    using namespace TestGridDetail;
    HydrologyTerrain t = Blank();
    const float bedA = 8.0f, bedB = 7.5f, bedC = 8.2f;
    AddColumnBasin(t, 1, 1, 1, &bedA, 9.0f, true);
    AddColumnBasin(t, 1, 3, 1, &bedB, 9.0f, true);
    AddColumnBasin(t, 1, 5, 1, &bedC, 9.0f, true);
    for (uint32_t y : { 0u, 2u, 4u, 6u })
    {
        t.isRiver[Idx(t, 1, y)] = 1;
        t.flowDirection[Idx(t, 1, y)] = 4;
    }
    t.elevation[Idx(t, 1, 7)] = 8.0f;
    t.bedElevation[Idx(t, 1, 7)] = 8.0f;
    return t;
}

// AC 18, 18a: two single-cell sink rivers on flat ground (elevation 10), R1 = (4,4) and R2 = (4,6) (R2 is the S neighbour of
// R1's S neighbour, so the two plains overlap on (4,5)). R1's neighbours by direction carry the elevations:
//   0 NE 10.0 (level)   1 N 10.015 (above the river, inside the default 0.02 rise)   2 NW 10.5 (too high, never floods)
//   3 SW 9.0 (lower)    4 S 10.0 (level, shared with R2's plain)                      5 SE 10.0 (level)
// A test that needs a soil-room limit shrinks a cell's soilDepthMult itself.
inline HydrologyTerrain MakeFloodplain()
{
    using namespace TestGridDetail;
    HydrologyTerrain t = Blank();
    const Dia::Geometry2D::HexTopology topo(t.width, t.height);
    const uint32_t r1 = Idx(t, 4, 4), r2 = Idx(t, 4, 6);
    t.isRiver[r1] = 1;
    t.isRiver[r2] = 1;
    const float rise[6] = { 10.0f, 10.015f, 10.5f, 9.0f, 10.0f, 10.0f };
    for (uint32_t d = 0; d < 6; ++d)
    {
        const uint32_t nb = topo.NeighbourAt(r1, d);
        t.elevation[nb] = t.bedElevation[nb] = rise[d];
    }
    return t;
}

// AC 19: a small stream (1,1) and a large river (7,5), each a single-cell sink on flat ground with no neighbours of note.
// The test seeds each cell's own mean flow (0.01 and 100) and gives each a pulse proportional to it.
inline HydrologyTerrain MakeSmallAndLargeRiver()
{
    using namespace TestGridDetail;
    HydrologyTerrain t = Blank();
    t.isRiver[Idx(t, 1, 1)] = 1;
    t.isRiver[Idx(t, 7, 5)] = 1;
    return t;
}

// Task 22 (AC 23): a Small-size (66 x 42, the World Generation Small dimensions) hand-built world. The ground falls south
// (elevation 10 + 0.1 per row from the bottom, +3 on the northern 6 rows, the glaciable highland). Every cell above the last
// row drains S (flowDirection 4); the last row is the Ocean edge (the test marks it, a sink here). Three whole-column river
// networks (x = 10, 40, 55), two lakes (x = 20 rows 8..11, x = 50 rows 18..21) and a dry basin (x = 30 rows 24..27), each
// basin with its spill cell and a river from it south to the coast. Biomes are mixed by the test. Spill heights equal the
// gradient at the spill cell and beds lie 0.5..1.0 below it, so the basins are real depressions.
// `width`/`height` default to Small (66 x 42); larger grids keep the same feature layout at the same coordinates.
inline HydrologyTerrain MakeSizedWorld(uint32_t kW, uint32_t kH)
{
    using namespace TestGridDetail;
    HydrologyTerrain t = BlankSized(kW, kH);
    auto ground = [kH](uint32_t y) { return 10.0f + static_cast<float>((kH - 1u) - y) * 0.1f + (y < 6u ? 3.0f : 0.0f); };
    for (uint32_t y = 0; y < kH; ++y)
        for (uint32_t x = 0; x < kW; ++x)
        {
            const uint32_t c = Idx(t, x, y);
            t.elevation[c] = t.bedElevation[c] = ground(y);
            t.flowDirection[c] = (y + 1 < kH) ? 4 : 6;
            t.flowAccumulation[c] = static_cast<float>(y + 1);
        }
    auto river = [&](uint32_t x, uint32_t y0) {
        for (uint32_t y = y0; y < kH; ++y)
        {
            t.isRiver[Idx(t, x, y)] = 1;
            t.flowDirection[Idx(t, x, y)] = (y + 1 < kH) ? 4 : 6;
        }
    };
    river(10, 0);
    river(40, 0);
    river(55, 15);
    auto basin = [&](uint32_t x, uint32_t y0, bool lake) {
        const float spill = ground(y0 + 4);
        const float beds[4] = { spill - 0.5f, spill - 1.0f, spill - 1.0f, spill - 0.75f };
        for (uint32_t i = 0; i < 4; ++i) t.flowDirection[Idx(t, x, y0 + i)] = 6;
        AddColumnBasin(t, x, y0, 4, beds, spill, lake);
        river(x, y0 + 4);
    };
    basin(20, 8, true);
    basin(50, 18, true);
    basin(30, 24, false);
    return t;
}

inline HydrologyTerrain MakeSmallWorld() { return MakeSizedWorld(66, 42); }
// Large dimensions from WorldSizeDimensions (WorldGenSession.cpp).
inline HydrologyTerrain MakeLargeWorld() { return MakeSizedWorld(104, 64); }

// AC 14: isProtected = 1 for exactly the union of the four lists, 0 elsewhere. Resets any earlier marking first.
// Out-of-range indices are ignored.
inline void MarkProtected(HydrologyTerrain& t,
                          const Dia::Core::Containers::DynamicArray<uint32_t>& corridorSiteCells,
                          const Dia::Core::Containers::DynamicArray<uint32_t>& passCells,
                          const Dia::Core::Containers::DynamicArray<uint32_t>& riverCrossesBarrierCells,
                          const Dia::Core::Containers::DynamicArray<uint32_t>& fixedSiteCells)
{
    for (uint32_t i = 0; i < t.isProtected.Size(); ++i) t.isProtected[i] = 0;
    const Dia::Core::Containers::DynamicArray<uint32_t>* lists[4] = { &corridorSiteCells, &passCells,
                                                                     &riverCrossesBarrierCells, &fixedSiteCells };
    for (const auto* list : lists)
        for (uint32_t i = 0; i < list->Size(); ++i)
            if ((*list)[i] < t.isProtected.Size()) t.isProtected[(*list)[i]] = 1;
}

// ---------------------------------------------------------------------------------------------------------------------
// Feature 6 task 7: scenario grids for the preset regression suite (R-Ford, R-Ice, R-Wet; R-Melt uses MakeLongChain(40, 2.5f):
// 2 x 40, head 100 at cell 0, mouth 2.5 at cell 78, mark the mouth Ocean with MarkOcean). 10 x 8, no RNG. Cell indices are
// y * 10 + x. The named cells below are what tests and scenarios reference; each builder's comment says what they are.
// ---------------------------------------------------------------------------------------------------------------------
namespace TestGridCells {

namespace RiverWithCrossing {
constexpr uint32_t kHead = 2;                                    // (2,0) mountain head, water_source = 1
constexpr uint32_t kMouth = 72;                                  // (2,7) lowland mouth (sink)
constexpr uint32_t kCrossing = 42;                               // (2,4) protected corridor crossing on the river
constexpr uint32_t kUpstream[4] = { 2, 12, 22, 32 };             // river cells above the crossing, head first
constexpr uint32_t kRiver[8] = { 2, 12, 22, 32, 42, 52, 62, 72 };
constexpr uint32_t kFloodplain[6] = { 31, 33, 41, 43, 51, 53 };  // non-river cells either side of rows 3..5
}

namespace ColdUplands {
constexpr uint32_t kUplandsFirst = 0;                            // uplands are rows 0..2: cells 0..29, elevation 90
constexpr uint32_t kUplandsCount = 30;
constexpr uint32_t kRiverHead = 5;                               // (5,0), water_source = 1
constexpr uint32_t kMouth = 75;                                  // (5,7) lowland mouth (sink)
constexpr uint32_t kRiver[8] = { 5, 15, 25, 35, 45, 55, 65, 75 };
constexpr uint32_t kLakeCells[4] = { 38, 48, 58, 68 };           // lake basin 0, column x=8 rows 3..6
constexpr uint32_t kLakeSpillCell = 78;
}

namespace WetBasin {
constexpr uint32_t kLakeACells[4] = { 11, 21, 31, 41 };          // lake basin 0 (column x=1)
constexpr uint32_t kLakeBCells[4] = { 14, 24, 34, 44 };          // lake basin 1 (column x=4)
constexpr uint32_t kDryBasinCells[4] = { 18, 28, 38, 48 };       // basin 2 (column x=8), initially empty, can fill
constexpr uint32_t kRiverHead = 72;                              // (2,7), water_source = 1
constexpr uint32_t kMouth = 67;                                  // (7,6) river sink
constexpr uint32_t kRiver[6] = { 72, 63, 74, 65, 76, 67 };
}

} // namespace TestGridCells

// R-Ford: one river down column x=2 (head (2,0) at 80, falling 11 per row to the mouth (2,7) at 3, flowing S, sink at the
// mouth). Crossing (2,4) is isProtected (via MarkProtected, a riverCrossesBarrier cell). Floodplain: the non-river cells
// either side of rows 3..5, 0.01 above the river bed at their row. Other cells are flat at 10.
inline HydrologyTerrain MakeRiverWithCrossing()
{
    using namespace TestGridDetail;
    namespace G = TestGridCells::RiverWithCrossing;
    HydrologyTerrain t = Blank();
    const uint8_t dirs[7] = { 4, 4, 4, 4, 4, 4, 4 };
    AddRiverChain(t, 2, 0, dirs, 7);
    for (uint32_t y = 0; y < 8; ++y)
        t.elevation[Idx(t, 2, y)] = t.bedElevation[Idx(t, 2, y)] = 80.0f - static_cast<float>(y) * 11.0f;
    for (uint32_t c : G::kFloodplain)
        t.elevation[c] = t.bedElevation[c] = t.elevation[Idx(t, 2, c / t.width)] + 0.01f;
    t.waterSource[G::kHead] = 1;
    Dia::Core::Containers::DynamicArray<uint32_t> none, crossing;
    none.Reserve(1);
    crossing.Reserve(1);
    crossing.Add(G::kCrossing);
    MarkProtected(t, none, none, crossing, none);
    return t;
}

// R-Ice: uplands = rows 0..2 (cells 0..29) at elevation 90 (cold-biome-ish; `terrain.elevation >= 80` selects exactly them).
// A river down column x=5 from the uplands head (5,0) (rows 0..2 at 90, then 60, 40, 25, 15, 8) to the lowland mouth (5,7).
// A lake basin (column x=8, rows 3..6, spill cell (8,7), spill height 9) sits in the lowland (flat at 10).
inline HydrologyTerrain MakeColdUplands()
{
    using namespace TestGridDetail;
    namespace G = TestGridCells::ColdUplands;
    HydrologyTerrain t = Blank();
    for (uint32_t c = G::kUplandsFirst; c < G::kUplandsFirst + G::kUplandsCount; ++c)
        t.elevation[c] = t.bedElevation[c] = 90.0f;
    const uint8_t dirs[7] = { 4, 4, 4, 4, 4, 4, 4 };
    AddRiverChain(t, 5, 0, dirs, 7);
    const float riverElev[5] = { 60.0f, 40.0f, 25.0f, 15.0f, 8.0f };
    for (uint32_t y = 3; y < 8; ++y) t.elevation[Idx(t, 5, y)] = t.bedElevation[Idx(t, 5, y)] = riverElev[y - 3];
    const float beds[4] = { 8.0f, 7.5f, 7.5f, 8.5f };
    AddColumnBasin(t, 8, 3, 4, beds, 9.0f, true);
    t.waterSource[G::kRiverHead] = 1;
    return t;
}

// R-Wet: MakeTwoLakesDryBasinRiver (lakes at x=1 and x=4, dry basin at x=8 that can fill, 6-cell river (2,7)->(7,6)), with
// the river head tagged water_source = 1. No other change, so Feature 1's cell lists carry over.
inline HydrologyTerrain MakeWetBasin()
{
    HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
    t.waterSource[TestGridCells::WetBasin::kRiverHead] = 1;
    return t;
}

} // namespace Draoi::HexWorld::Hydrology
