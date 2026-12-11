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

#include <chrono>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

using namespace Dia::CellFieldBake;
using Dia::CellFieldBake::Testing::HexTestGrid;

namespace
{
    struct SizeDef { const char* name; uint32_t w, h; };
    constexpr SizeDef kSmall{ "Small", 66, 42 };
    constexpr SizeDef kStandard{ "Standard", 80, 52 };
    constexpr SizeDef kLarge{ "Large", 104, 64 };

    // Large uses the default T=14 (see timing note in the task report).
    constexpr float kT = 14.0f;

    uint32_t Mix(uint32_t a, uint32_t b, uint32_t c, uint32_t d)
    {
        uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA6Bu ^ (c + 0x165667B1u) * 0xC2B2AE35u ^ (d + 0x27D4EB2Fu) * 0x9E3779B1u;
        h ^= h >> 16; h *= 0x7FEB352Du; h ^= h >> 15; h *= 0x846CA68Bu; h ^= h >> 16;
        return h;
    }
    float Lattice(int32_t x, int32_t y, uint32_t seed, uint32_t salt) { return static_cast<float>(Mix(static_cast<uint32_t>(x), static_cast<uint32_t>(y), seed, salt) & 0xFFFFu) / 65535.0f; }

    // Low-frequency value noise in 0..1 over cell indices, lattice spacing `period` cells.
    float ValueNoise(uint32_t col, uint32_t row, float period, uint32_t seed, uint32_t salt)
    {
        const float fx = static_cast<float>(col) / period, fy = static_cast<float>(row) / period;
        const int32_t ix = static_cast<int32_t>(fx), iy = static_cast<int32_t>(fy);
        float tx = fx - static_cast<float>(ix), ty = fy - static_cast<float>(iy);
        tx = tx * tx * (3.0f - 2.0f * tx); ty = ty * ty * (3.0f - 2.0f * ty);
        const float a = Lattice(ix, iy, seed, salt), b = Lattice(ix + 1, iy, seed, salt);
        const float c = Lattice(ix, iy + 1, seed, salt), d = Lattice(ix + 1, iy + 1, seed, salt);
        return (a + (b - a) * tx) + ((c + (d - c) * tx) - (a + (b - a) * tx)) * ty;
    }

    struct World
    {
        uint32_t w, h;
        HexTestGrid grid;
        HexFlatTopOddQOwner owner;
        std::vector<uint8_t> prim, sec;
        std::vector<float> layer[4];
        const float* layers[4];
        float outside[4] = { 0.0f, 10.0f, -5.0f, 1.0f };
        BakeInputs inputs;
        BakeParams params;

        World(const SizeDef& s, uint32_t seed, float t = kT) : w(s.w), h(s.h), grid(s.w, s.h), owner(s.w, s.h)
        {
            const size_t n = static_cast<size_t>(w) * h;
            prim.resize(n); sec.resize(n);
            for (auto& l : layer) l.resize(n);
            for (uint32_t r = 0; r < h; ++r)
            {
                for (uint32_t c = 0; c < w; ++c)
                {
                    const size_t i = static_cast<size_t>(r) * w + c;
                    const float land = ValueNoise(c, r, 12.0f, seed, 1);
                    uint8_t p = 0;                                       // 0 land, 1 ocean, 2 lake
                    if (land < 0.38f) p = 1;
                    else if (ValueNoise(c, r, 6.0f, seed, 2) > 0.78f) p = 2;
                    prim[i] = p;
                    sec[i] = (p == 0) ? static_cast<uint8_t>(std::min(7.0f, ValueNoise(c, r, 8.0f, seed, 3) * 8.0f)) : 0;
                    const float fu = static_cast<float>(c) / static_cast<float>(w), fv = static_cast<float>(r) / static_cast<float>(h);
                    layer[0][i] = 500.0f * fu + 250.0f * fv + 120.0f * ValueNoise(c, r, 7.0f, seed, 4);     // elevation-like
                    layer[1][i] = 20.0f - 30.0f * fv + 6.0f * ValueNoise(c, r, 9.0f, seed, 5);              // temperature-like
                    layer[2][i] = ValueNoise(c, r, 5.0f, seed, 6) * 100.0f;                                 // noise
                    layer[3][i] = (fu < 0.5f ? fu : 1.0f - fu) * 40.0f + ValueNoise(c, r, 14.0f, seed, 7);  // ridge
                }
            }
            for (int k = 0; k < 4; ++k) layers[k] = layer[k].data();
            inputs.grid = &grid.desc;
            inputs.primaryClass = prim.data();
            inputs.secondaryClass = sec.data();
            inputs.scalarLayers = layers;
            inputs.outsideScalars = outside;
            inputs.scalarCount = 4;
            params.texelsPerUnit = t;
            params.seed = seed;
        }
    };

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

    struct Golden { const SizeDef* size; uint32_t seed; uint64_t hash; double landFrac; uint64_t noOwner; double meanMargin; };

    // x64 MSVC only. Regenerate with CFB_PRINT_GOLDENS=1 (see header comment).
    const Golden kGoldens[] = {
        { &kSmall, 1, 0xDFB5ECF27BDE896Dull, 0.67909, 25426, 246.0431 }, { &kSmall, 2, 0x8F9B3CA0B35B4BC5ull, 0.77737, 26698, 243.1408 }, { &kSmall, 3, 0xBF49A976DDDDA4F8ull, 0.70280, 25235, 244.3278 },
        { &kStandard, 1, 0x51087911B13DC411ull, 0.73929, 32226, 244.0712 }, { &kStandard, 2, 0x44D56581B0B81C14ull, 0.74115, 33541, 244.6256 }, { &kStandard, 3, 0x417DF077E994F4F4ull, 0.72340, 32571, 244.4023 },
        { &kLarge, 1, 0x8E566E366AB96F43ull, 0.74044, 41357, 243.8088 }, { &kLarge, 2, 0xC33965758B9FFD46ull, 0.68755, 42245, 244.9792 }, { &kLarge, 3, 0x45BC5181DB056902ull, 0.70652, 41363, 244.4738 },
    };

    bool PrintMode() { const char* v = std::getenv("CFB_PRINT_GOLDENS"); return v && v[0] == '1'; }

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
