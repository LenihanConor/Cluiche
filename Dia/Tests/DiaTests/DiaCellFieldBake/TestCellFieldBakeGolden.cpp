// TestCellFieldBakeGolden.cpp - synthetic-world goldens for DiaCellFieldBake (Fields and Classes AC 14).
//
// Nine worlds (Small 66x42, Standard 80x52, Large 104x64 cells x seeds 1..3) are built from a self-contained
// integer hash (no std::rand, no <random>, no DiaCellFieldBake noise) so a change to the bake's warp noise or
// kernels moves the pinned whole-world hash. The hashes are valid ONLY for x64 MSVC builds (spec non-goal 5:
// goldens are per platform/build). Feature 3 extends these same worlds with tiled/incremental equality.
//
// Regenerating: run with environment variable CFB_PRINT_GOLDENS=1 (e.g. set it, then
//   dia run googletest --layer dia --all --filter="*CellFieldBakeGolden*"), copy the printed table rows into
// kGoldens below, and review the diff: a changed hash is a deliberate bake-output change.
// Only the cheap tile-split check runs by default; every golden world is in the SLOW_ suite (runner flags >500 ms suites)
// (`dia run googletest --layer dia --all --filter="*CellFieldBakeGolden*"`).

#include <gtest/gtest.h>
#include <DiaCellFieldBake/CellFieldBake.h>
#include <DiaCellFieldBake/TexelOwner.h>
#include <DiaCellFieldBake/Testing/HexTestGrid.h>
#include <DiaCellFieldBake/Testing/SyntheticWorld.h>

#include <chrono>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

using namespace Dia::CellFieldBake;
using namespace Dia::CellFieldBake::Testing;

namespace
{
    struct Stats { uint64_t hash; double landFrac; uint64_t noOwner; double meanMargin; double ms; };

    Stats Measure(const BakedFields& f, double ms)
    {
        const size_t n = static_cast<size_t>(f.rect.w) * f.rect.h;
        uint64_t land = 0, noOwner = 0, marginSum = 0;
        for (size_t i = 0; i < n; ++i)
        {
            land += (f.primary[i] == 0);
            noOwner += (f.owner[i] == kNoOwner);
            marginSum += f.margin[i];
        }
        return { f.Hash(), static_cast<double>(land) / static_cast<double>(n), noOwner, static_cast<double>(marginSum) / static_cast<double>(n), ms };
    }


    void RunGolden(const SizeDef& size, uint32_t seed)
    {
        const Golden* g = nullptr;
        for (const Golden& e : kGoldens) if (e.size == &size && e.seed == seed) g = &e;
        ASSERT_NE(g, nullptr);

        World world(size, seed);
        BakedFields a, b;
        const auto t0 = std::chrono::steady_clock::now();
        ASSERT_TRUE(Bake(world.inputs, world.owner, world.params, a));
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        ASSERT_TRUE(Bake(world.inputs, world.owner, world.params, b));
        EXPECT_EQ(a.Hash(), b.Hash()) << "bake is not repeatable";

        const Stats s = Measure(a, ms);
        if (PrintMode())
        {
            std::printf("GOLDEN { &k%s, %u, 0x%016llXull, %.5f, %llu, %.4f },  // %.0f ms\n", size.name, seed,
                static_cast<unsigned long long>(s.hash), s.landFrac, static_cast<unsigned long long>(s.noOwner), s.meanMargin, ms);
            return;
        }
        EXPECT_NEAR(s.landFrac, g->landFrac, 0.02) << size.name << " seed " << seed;
        EXPECT_NEAR(static_cast<double>(s.noOwner), static_cast<double>(g->noOwner), 0.02 * static_cast<double>(g->noOwner) + 2.0) << size.name << " seed " << seed;
        EXPECT_NEAR(s.meanMargin, g->meanMargin, 2.0) << size.name << " seed " << seed;
        EXPECT_EQ(s.hash, g->hash) << size.name << " seed " << seed << " (stats near-match means a bake-output change; regenerate deliberately)";
    }
}

TEST(SLOW_CellFieldBakeGolden, Small1) { RunGolden(kSmall, 1); }
TEST(SLOW_CellFieldBakeGolden, Small2) { RunGolden(kSmall, 2); }
TEST(SLOW_CellFieldBakeGolden, Small3) { RunGolden(kSmall, 3); }
TEST(SLOW_CellFieldBakeGolden, Standard1) { RunGolden(kStandard, 1); }
TEST(SLOW_CellFieldBakeGolden, Standard2) { RunGolden(kStandard, 2); }
TEST(SLOW_CellFieldBakeGolden, Standard3) { RunGolden(kStandard, 3); }
TEST(SLOW_CellFieldBakeGolden, Large1) { RunGolden(kLarge, 1); }
TEST(SLOW_CellFieldBakeGolden, Large2) { RunGolden(kLarge, 2); }
TEST(SLOW_CellFieldBakeGolden, Large3) { RunGolden(kLarge, 3); }

// AC 2: output size is at most 17 bytes per texel with 4 scalar layers, and the Large T=14 bake is under 60 MB.
TEST(SLOW_CellFieldBakeGolden, LargeByteSizeBound)
{
    World world(kLarge, 1);
    TexelGrid tg;
    ASSERT_TRUE(ComputeTexelGrid(world.owner, world.params, tg));
    const uint64_t texels = static_cast<uint64_t>(tg.width) * tg.height;
    EXPECT_LE(texels * 17u, 60ull * 1000 * 1000);

    BakedFields f;
    ASSERT_TRUE(Bake(world.inputs, world.owner, world.params, f));
    EXPECT_LE(f.ByteSize(), texels * 17u);
    EXPECT_LT(f.ByteSize(), 60ull * 1000 * 1000);
}

// A tile-split bake of the Small world (T=4, ragged tiles) equals the whole bake, texel for texel.
TEST(CellFieldBakeGolden, SmallTileSplitEqualsWhole)
{
    World world(kSmall, 2, 4.0f);   // T=4 keeps the default run fast; the SLOW_ goldens cover T=14
    TexelGrid tg;
    ASSERT_TRUE(ComputeTexelGrid(world.owner, world.params, tg));
    BakedFields whole;
    ASSERT_TRUE(Bake(world.inputs, world.owner, world.params, whole));
    const uint32_t sc = whole.scalarCount;

    const uint32_t tw = 70, th = 50;   // not divisors of the grid: ragged edge tiles
    for (uint32_t y = 0; y < tg.height; y += th)
    {
        for (uint32_t x = 0; x < tg.width; x += tw)
        {
            const TexelRect r{ x, y, std::min(tw, tg.width - x), std::min(th, tg.height - y) };
            BakedFields tile;
            ASSERT_TRUE(BakeRegion(world.inputs, world.owner, world.params, r, tile));
            for (uint32_t j = 0; j < r.h; ++j)
            {
                const size_t src = static_cast<size_t>(j) * r.w;
                const size_t dst = static_cast<size_t>(y + j) * tg.width + x;
                ASSERT_EQ(0, std::memcmp(tile.scalars + src * sc, whole.scalars + dst * sc, r.w * sc * 2));
                ASSERT_EQ(0, std::memcmp(tile.primaryFraction + src * kMaxPrimary, whole.primaryFraction + dst * kMaxPrimary, r.w * kMaxPrimary));
                ASSERT_EQ(0, std::memcmp(tile.primary + src, whole.primary + dst, r.w));
                ASSERT_EQ(0, std::memcmp(tile.secondary + src, whole.secondary + dst, r.w));
                ASSERT_EQ(0, std::memcmp(tile.margin + src, whole.margin + dst, r.w));
                ASSERT_EQ(0, std::memcmp(tile.owner + src, whole.owner + dst, r.w * 2));
            }
        }
    }
}
