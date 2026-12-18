// TestCellFieldBakeAffected.cpp - AffectedRect dilation rule (Parallel/Tiled/Incremental feature, AC 7)
// Brute force: bake old and new worlds, every texel that differs in any output array must lie inside the rect.

#include <gtest/gtest.h>
#include <DiaCellFieldBake/AffectedRect.h>
#include <DiaCellFieldBake/CellFieldBake.h>
#include <DiaCellFieldBake/TexelOwner.h>
#include <DiaCellFieldBake/Testing/HexTestGrid.h>

#include <cstring>
#include <vector>

using namespace Dia::CellFieldBake;
using Dia::CellFieldBake::Testing::HexTestGrid;

namespace
{
    struct AffectedWorld
    {
        uint32_t w, h;
        HexTestGrid grid;
        HexFlatTopOddQOwner owner;
        std::vector<uint8_t> prim, sec;
        std::vector<float> layerA, layerB;
        const float* layers[2];
        float outside[2] = { 7.0f, -3.0f };
        BakeInputs inputs;
        BakeParams params;

        AffectedWorld(uint32_t width, uint32_t height, float tpu, float amp, uint32_t seed)
            : w(width), h(height), grid(width, height), owner(width, height)
        {
            const size_t n = static_cast<size_t>(w) * h;
            prim.resize(n); sec.resize(n); layerA.resize(n); layerB.resize(n);
            for (size_t i = 0; i < n; ++i)
            {
                prim[i] = static_cast<uint8_t>((i * 7 + i / w) % 3);
                sec[i] = static_cast<uint8_t>((i * 5) % 6);
                layerA[i] = 0.25f * static_cast<float>(i % 7);
                layerB[i] = 1.5f + static_cast<float>(i % 3);
            }
            layers[0] = layerA.data(); layers[1] = layerB.data();
            inputs.grid = &grid.desc;
            inputs.primaryClass = prim.data();
            inputs.secondaryClass = sec.data();
            inputs.scalarLayers = layers;
            inputs.outsideScalars = outside;
            inputs.scalarCount = 2;
            params.texelsPerUnit = tpu;
            params.warpAmplitude = amp;
            params.seed = seed;
        }
    };

    bool TexelDiffers(const BakedFields& a, const BakedFields& b, size_t i)
    {
        const uint32_t sc = a.scalarCount;
        return std::memcmp(a.scalars + i * sc, b.scalars + i * sc, sc * 2) != 0
            || std::memcmp(a.primaryFraction + i * kMaxPrimary, b.primaryFraction + i * kMaxPrimary, kMaxPrimary) != 0
            || a.primary[i] != b.primary[i] || a.secondary[i] != b.secondary[i]
            || a.margin[i] != b.margin[i] || a.owner[i] != b.owner[i];
    }

    bool Inside(const TexelRect& r, uint32_t x, uint32_t y)
    {
        return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
    }

    uint64_t Area(const TexelRect& r) { return static_cast<uint64_t>(r.w) * r.h; }

    // Counts differing texels, and how many of them are outside the rect. Also tracks the smallest slack (in
    // texels) between the rect edge and the nearest differing texel on any side that is not the grid edge.
    struct DiffResult { uint64_t differing = 0, outside = 0; int64_t minSlack = 1 << 30; };

    DiffResult Compare(const BakedFields& a, const BakedFields& b, const TexelRect& rect, const TexelGrid& tg)
    {
        DiffResult res;
        for (uint32_t y = 0; y < a.rect.h; ++y)
        {
            for (uint32_t x = 0; x < a.rect.w; ++x)
            {
                if (!TexelDiffers(a, b, static_cast<size_t>(y) * a.rect.w + x)) continue;
                ++res.differing;
                if (!Inside(rect, x, y)) { ++res.outside; continue; }
                const int64_t l = static_cast<int64_t>(x) - rect.x, r = static_cast<int64_t>(rect.x + rect.w) - 1 - x;
                const int64_t t = static_cast<int64_t>(y) - rect.y, bt = static_cast<int64_t>(rect.y + rect.h) - 1 - y;
                if (rect.x > 0 && l < res.minSlack) res.minSlack = l;
                if (rect.x + rect.w < tg.width && r < res.minSlack) res.minSlack = r;
                if (rect.y > 0 && t < res.minSlack) res.minSlack = t;
                if (rect.y + rect.h < tg.height && bt < res.minSlack) res.minSlack = bt;
            }
        }
        return res;
    }

    enum class Change { PrimaryClass, SecondaryClass, Scalar0, Scalar1 };

    void ApplyChange(AffectedWorld& wld, uint16_t cell, Change c)
    {
        switch (c)
        {
        case Change::PrimaryClass: wld.prim[cell] = static_cast<uint8_t>((wld.prim[cell] + 1) % 3); break;
        case Change::SecondaryClass: wld.sec[cell] = static_cast<uint8_t>((wld.sec[cell] + 3) % 6); break;
        case Change::Scalar0: wld.layerA[cell] += 10.0f; break;
        case Change::Scalar1: wld.layerB[cell] += 10.0f; break;
        }
    }

    int64_t gSmallestSlack = 1 << 30;

    // Bakes old and new, asserts containment, returns the rect area
    void CheckChange(uint32_t w, uint32_t h, float tpu, float amp, uint32_t seed, const std::vector<uint16_t>& cells, Change c,
                     bool requireDiff = true)
    {
        AffectedWorld oldW(w, h, tpu, amp, seed);
        AffectedWorld newW(w, h, tpu, amp, seed);
        for (uint16_t cell : cells) ApplyChange(newW, cell, c);

        BakedFields a, b;
        ASSERT_TRUE(Bake(oldW.inputs, oldW.owner, oldW.params, a));
        ASSERT_TRUE(Bake(newW.inputs, newW.owner, newW.params, b));
        TexelGrid tg;
        ASSERT_TRUE(ComputeTexelGrid(oldW.owner, oldW.params, tg));

        const TexelRect rect = AffectedRect(oldW.owner, oldW.params, cells.data(), static_cast<uint32_t>(cells.size()));
        const DiffResult d = Compare(a, b, rect, tg);
        if (requireDiff) EXPECT_GT(d.differing, 0u) << "change did not move any output (test is vacuous)";
        EXPECT_EQ(d.outside, 0u) << "grid " << w << "x" << h << " amp " << amp << " seed " << seed << " cell " << cells[0]
                                 << " change " << static_cast<int>(c) << " rect " << rect.x << "," << rect.y << " " << rect.w << "x" << rect.h;
        if (d.minSlack < gSmallestSlack) gSmallestSlack = d.minSlack;
    }

    void RunBruteForce(uint32_t w, uint32_t h, float tpu)
    {
        const uint16_t last = static_cast<uint16_t>(w * h - 1);
        const std::vector<uint16_t> picks = {
            0, static_cast<uint16_t>(w - 1), static_cast<uint16_t>((h - 1) * w), last,           // corners
            static_cast<uint16_t>(w / 2),                                                         // top edge
            static_cast<uint16_t>((h / 2) * w),                                                   // left edge
            static_cast<uint16_t>((h / 2) * w + w / 2),                                           // interior
            static_cast<uint16_t>((h / 2) * w + w / 2 + 1),                                       // interior, other column parity
            static_cast<uint16_t>((h / 3) * w + 3), static_cast<uint16_t>((h / 3) * w + 4) };
        for (float amp : { 0.0f, 0.5f, 1.5f })
        {
            for (uint32_t seed : { 0u, 1u, 7u })
            {
                for (uint16_t cell : picks)
                {
                    for (Change c : { Change::PrimaryClass, Change::SecondaryClass, Change::Scalar0, Change::Scalar1 })
                    {
                        CheckChange(w, h, tpu, amp, seed, { cell }, c, c == Change::Scalar0 || c == Change::Scalar1);
                        if (::testing::Test::HasFatalFailure()) return;
                    }
                }
            }
        }
    }
}

TEST(SLOW_CellFieldBakeAffected, BruteForceContainsEveryDifferingTexelSmallGrid)
{
    RunBruteForce(12, 10, 8.0f);
}

TEST(SLOW_CellFieldBakeAffected, BruteForceContainsEveryDifferingTexelLargerGrid)
{
    RunBruteForce(16, 12, 6.0f);
    std::printf("[CellFieldBakeAffected] smallest slack between a differing texel and the rect edge: %lld texels\n",
                static_cast<long long>(gSmallestSlack));
}

TEST(CellFieldBakeAffected, MultiCellChangeIsContainedAndEqualsUnionOfSingles)
{
    const uint32_t w = 16, h = 12;
    AffectedWorld wld(w, h, 6.0f, 1.0f, 3);
    const std::vector<uint16_t> cells = { 17, 90, 150 };
    const TexelRect u = AffectedRect(wld.owner, wld.params, cells.data(), 3);

    // Union bounding rect of the singles
    uint32_t x0 = ~0u, y0 = ~0u, x1 = 0, y1 = 0;
    for (uint16_t c : cells)
    {
        const TexelRect r = AffectedRect(wld.owner, wld.params, &c, 1);
        EXPECT_GT(r.w, 0u);
        x0 = r.x < x0 ? r.x : x0; y0 = r.y < y0 ? r.y : y0;
        x1 = r.x + r.w > x1 ? r.x + r.w : x1; y1 = r.y + r.h > y1 ? r.y + r.h : y1;
    }
    EXPECT_EQ(u.x, x0); EXPECT_EQ(u.y, y0); EXPECT_EQ(u.w, x1 - x0); EXPECT_EQ(u.h, y1 - y0);

    CheckChange(w, h, 6.0f, 1.0f, 3, cells, Change::PrimaryClass);
    CheckChange(w, h, 6.0f, 1.0f, 3, cells, Change::Scalar0);
}

TEST(CellFieldBakeAffected, CountZeroAndNullGiveEmptyRect)
{
    AffectedWorld wld(12, 10, 8.0f, 0.5f, 0);
    const uint16_t c = 5;
    for (const TexelRect r : { AffectedRect(wld.owner, wld.params, &c, 0), AffectedRect(wld.owner, wld.params, nullptr, 3) })
    {
        EXPECT_EQ(r.x, 0u); EXPECT_EQ(r.y, 0u); EXPECT_EQ(r.w, 0u); EXPECT_EQ(r.h, 0u);
    }
}

TEST(CellFieldBakeAffected, RectIsClippedToTexelGrid)
{
    AffectedWorld wld(12, 10, 8.0f, 1.5f, 0);
    TexelGrid tg;
    ASSERT_TRUE(ComputeTexelGrid(wld.owner, wld.params, tg));
    for (uint16_t c : { uint16_t(0), uint16_t(11), uint16_t(108), uint16_t(119), uint16_t(60) })
    {
        const TexelRect r = AffectedRect(wld.owner, wld.params, &c, 1);
        EXPECT_GT(r.w, 0u);
        EXPECT_LE(r.x + r.w, tg.width);
        EXPECT_LE(r.y + r.h, tg.height);
    }
    // Corner cell touches the grid origin
    const uint16_t corner = 0;
    const TexelRect r0 = AffectedRect(wld.owner, wld.params, &corner, 1);
    EXPECT_EQ(r0.x, 0u);
    EXPECT_EQ(r0.y, 0u);
}

TEST(CellFieldBakeAffected, OutOfRangeCellIdsAreIgnored)
{
    AffectedWorld wld(12, 10, 8.0f, 0.5f, 0);
    const uint16_t bad[2] = { kNoOwner, 5000 };
    const TexelRect none = AffectedRect(wld.owner, wld.params, bad, 2);
    EXPECT_EQ(Area(none), 0u);

    const uint16_t mixed[3] = { kNoOwner, 40, 5000 };
    const uint16_t good = 40;
    const TexelRect a = AffectedRect(wld.owner, wld.params, mixed, 3);
    const TexelRect b = AffectedRect(wld.owner, wld.params, &good, 1);
    EXPECT_EQ(a.x, b.x); EXPECT_EQ(a.y, b.y); EXPECT_EQ(a.w, b.w); EXPECT_EQ(a.h, b.h);
}

TEST(CellFieldBakeAffected, RectGrowsWithWarpExtraRadiusAndMargin)
{
    AffectedWorld lo(16, 12, 6.0f, 0.0f, 0);
    AffectedWorld hi(16, 12, 6.0f, 1.5f, 0);
    const uint16_t c = 6 * 16 + 8;
    const uint64_t aLo = Area(AffectedRect(lo.owner, lo.params, &c, 1));
    const uint64_t aHi = Area(AffectedRect(hi.owner, hi.params, &c, 1));
    EXPECT_GT(aHi, aLo);

    const uint64_t aExtra = Area(AffectedRect(lo.owner, lo.params, &c, 1, 3.0f));
    EXPECT_GT(aExtra, aLo);
    const uint64_t aMargin = Area(AffectedRect(lo.owner, lo.params, &c, 1, 0.0f, 3.0f));
    EXPECT_GT(aMargin, aLo);
}

TEST(CellFieldBakeAffected, InteriorSingleCellRectIsSmallComparedToGrid)
{
    AffectedWorld wld(16, 12, 6.0f, 0.5f, 0);
    TexelGrid tg;
    ASSERT_TRUE(ComputeTexelGrid(wld.owner, wld.params, tg));
    const uint16_t c = 6 * 16 + 8;
    const TexelRect r = AffectedRect(wld.owner, wld.params, &c, 1);
    EXPECT_GT(Area(r), 0u);
    EXPECT_LT(Area(r) * 100, static_cast<uint64_t>(tg.width) * tg.height * 40);
}
