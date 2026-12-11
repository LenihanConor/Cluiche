// TestCellFieldBakeBake.cpp - Tests for texel grid, BakeRegion/Bake, BakedFields and half-float helpers

#include <gtest/gtest.h>
#include <DiaCellFieldBake/CellFieldBake.h>
#include <DiaCellFieldBake/TexelKernel.h>
#include <DiaCellFieldBake/TexelOwner.h>
#include <DiaCellFieldBake/RingTable.h>
#include <DiaCellFieldBake/Testing/HexTestGrid.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

using namespace Dia::CellFieldBake;
using Dia::CellFieldBake::Testing::HexTestGrid;

namespace
{
    constexpr uint32_t kW = 8;
    constexpr uint32_t kH = 6;

    struct Fixture
    {
        HexTestGrid grid{ kW, kH };
        HexFlatTopOddQOwner owner{ kW, kH };
        std::vector<uint8_t> prim, sec;
        std::vector<float> layerA, layerB;
        const float* layers[2];
        float outside[2] = { 7.0f, -3.0f };
        BakeInputs inputs;
        BakeParams params;

        explicit Fixture(float t = 4.0f)
        {
            const size_t n = static_cast<size_t>(kW) * kH;
            prim.resize(n); sec.resize(n); layerA.resize(n); layerB.resize(n);
            for (size_t i = 0; i < n; ++i)
            {
                const uint32_t col = static_cast<uint32_t>(i % kW);
                prim[i] = (col < 4) ? 0 : (i % 3 == 0 ? 2 : 1);
                sec[i] = static_cast<uint8_t>(i % 5);
                layerA[i] = 0.25f * static_cast<float>(i % 7);
                layerB[i] = 1.5f;   // constant
            }
            layers[0] = layerA.data();
            layers[1] = layerB.data();
            inputs.grid = &grid.desc;
            inputs.primaryClass = prim.data();
            inputs.secondaryClass = sec.data();
            inputs.scalarLayers = layers;
            inputs.outsideScalars = outside;
            inputs.scalarCount = 2;
            params.texelsPerUnit = t;
        }
    };

    // Fake owner with an enormous extent
    class HugeOwner : public ITexelOwner
    {
    public:
        void Bounds(float& x, float& y) const override { x = 100000.0f; y = 100000.0f; }
        uint16_t OwnerOf(float, float) const override { return 0; }
        void CellCentre(uint16_t, float& x, float& y) const override { x = 0; y = 0; }
    };

    class ZeroOwner : public HugeOwner
    {
    public:
        void Bounds(float& x, float& y) const override { x = 0.0f; y = 5.0f; }
    };

    struct Stitched
    {
        TexelGrid tg;
        std::vector<uint16_t> scalars;
        std::vector<uint8_t> frac, prim, sec, margin;
        std::vector<uint16_t> owner;
        uint32_t sc = 0;

        void Init(TexelGrid g, uint32_t scalarCount)
        {
            tg = g; sc = scalarCount;
            const size_t n = static_cast<size_t>(g.width) * g.height;
            scalars.assign(n * sc, 0); frac.assign(n * kMaxPrimary, 0);
            prim.assign(n, 0); sec.assign(n, 0); margin.assign(n, 0); owner.assign(n, 0);
        }
        void Add(const BakedFields& f)
        {
            for (uint32_t j = 0; j < f.rect.h; ++j)
            {
                for (uint32_t i = 0; i < f.rect.w; ++i)
                {
                    const size_t src = static_cast<size_t>(j) * f.rect.w + i;
                    const size_t dst = static_cast<size_t>(f.rect.y + j) * tg.width + f.rect.x + i;
                    for (uint32_t s = 0; s < sc; ++s) scalars[dst * sc + s] = f.scalars[src * sc + s];
                    for (uint32_t c = 0; c < kMaxPrimary; ++c) frac[dst * kMaxPrimary + c] = f.primaryFraction[src * kMaxPrimary + c];
                    prim[dst] = f.primary[src]; sec[dst] = f.secondary[src];
                    margin[dst] = f.margin[src]; owner[dst] = f.owner[src];
                }
            }
        }
        bool Equals(const BakedFields& w) const
        {
            const size_t n = static_cast<size_t>(tg.width) * tg.height;
            return std::memcmp(scalars.data(), w.scalars, n * sc * 2) == 0
                && std::memcmp(frac.data(), w.primaryFraction, n * kMaxPrimary) == 0
                && std::memcmp(prim.data(), w.primary, n) == 0
                && std::memcmp(sec.data(), w.secondary, n) == 0
                && std::memcmp(margin.data(), w.margin, n) == 0
                && std::memcmp(owner.data(), w.owner, n * 2) == 0;
        }
    };

    bool StitchTiles(const Fixture& fx, const TexelGrid& tg, uint32_t tw, uint32_t th, bool shuffle, Stitched& st)
    {
        std::vector<TexelRect> tiles;
        for (uint32_t y = 0; y < tg.height; y += th)
            for (uint32_t x = 0; x < tg.width; x += tw)
                tiles.push_back({ x, y, std::min(tw, tg.width - x), std::min(th, tg.height - y) });
        if (shuffle)
        {
            uint32_t s = 12345;
            for (size_t i = tiles.size(); i > 1; --i)
            {
                s = s * 1664525u + 1013904223u;
                std::swap(tiles[i - 1], tiles[(s >> 8) % i]);
            }
        }
        st.Init(tg, fx.inputs.scalarCount);
        for (const TexelRect& r : tiles)
        {
            BakedFields f;
            if (!BakeRegion(fx.inputs, fx.owner, fx.params, r, f)) return false;
            st.Add(f);
        }
        return true;
    }
}

TEST(CellFieldBakeBake, TexelGridSizes)
{
    const float ts[] = { 1.0f, 3.0f, 4.5f, 14.0f };
    const uint32_t ws[] = { 1, 2, 8, 13 };
    for (float t : ts)
    {
        for (uint32_t w : ws)
        {
            HexFlatTopOddQOwner o(w, 5);
            float ex, ey; o.Bounds(ex, ey);
            BakeParams p; p.texelsPerUnit = t;
            TexelGrid tg;
            ASSERT_TRUE(ComputeTexelGrid(o, p, tg));
            EXPECT_EQ(tg.width, static_cast<uint32_t>(std::ceil(static_cast<double>(ex) * t)));
            EXPECT_EQ(tg.height, static_cast<uint32_t>(std::ceil(static_cast<double>(ey) * t)));
        }
    }
}

TEST(CellFieldBakeBake, TexelGridRejections)
{
    BakeParams p;
    TexelGrid tg;
    HexFlatTopOddQOwner o(4, 4);
    p.texelsPerUnit = 0.0f;
    EXPECT_FALSE(ComputeTexelGrid(o, p, tg));
    p.texelsPerUnit = -2.0f;
    EXPECT_FALSE(ComputeTexelGrid(o, p, tg));
    p.texelsPerUnit = 4.0f;
    ZeroOwner z;
    EXPECT_FALSE(ComputeTexelGrid(z, p, tg));
    HugeOwner h;
    p.texelsPerUnit = 1000.0f;   // 1e8 x 1e8 overflows
    EXPECT_FALSE(ComputeTexelGrid(h, p, tg));
}

TEST(CellFieldBakeBake, AllocatesExactlyRectTexels)
{
    Fixture fx;
    TexelGrid tg;
    ASSERT_TRUE(ComputeTexelGrid(fx.owner, fx.params, tg));
    BakedFields f;
    ASSERT_TRUE(Bake(fx.inputs, fx.owner, fx.params, f));
    EXPECT_EQ(f.rect.w, tg.width);
    EXPECT_EQ(f.rect.h, tg.height);
    const size_t n = static_cast<size_t>(tg.width) * tg.height;
    EXPECT_EQ(f.ByteSize(), n * (2 * 2 + 4 + 1 + 1 + 1 + 2));

    BakedFields r;
    ASSERT_TRUE(BakeRegion(fx.inputs, fx.owner, fx.params, { 3, 2, 7, 5 }, r));
    EXPECT_EQ(r.ByteSize(), static_cast<size_t>(7 * 5) * (2 * 2 + 4 + 1 + 1 + 1 + 2));
}

TEST(CellFieldBakeBake, RejectionsLeaveOutEmpty)
{
    Fixture fx;
    TexelGrid tg;
    ASSERT_TRUE(ComputeTexelGrid(fx.owner, fx.params, tg));
    BakedFields f;
    EXPECT_FALSE(BakeRegion(fx.inputs, fx.owner, fx.params, { tg.width - 1, 0, 2, 2 }, f));
    EXPECT_EQ(f.primary, nullptr);
    EXPECT_EQ(f.ByteSize(), 0u);
    EXPECT_FALSE(BakeRegion(fx.inputs, fx.owner, fx.params, { 0, tg.height, 1, 1 }, f));
    EXPECT_FALSE(BakeRegion(fx.inputs, fx.owner, fx.params, { 0, 0, 0, 4 }, f));
    EXPECT_FALSE(BakeRegion(fx.inputs, fx.owner, fx.params, { 0, 0, 4, 0 }, f));
    EXPECT_EQ(f.owner, nullptr);

    BakeInputs bad = fx.inputs;
    bad.grid = nullptr;
    EXPECT_FALSE(Bake(bad, fx.owner, fx.params, f));
    bad = fx.inputs; bad.primaryClass = nullptr;
    EXPECT_FALSE(Bake(bad, fx.owner, fx.params, f));
    bad = fx.inputs; bad.secondaryClass = nullptr;
    EXPECT_FALSE(Bake(bad, fx.owner, fx.params, f));
    bad = fx.inputs; bad.scalarLayers = nullptr;
    EXPECT_FALSE(Bake(bad, fx.owner, fx.params, f));
    EXPECT_EQ(f.scalars, nullptr);

    BakeParams bp = fx.params; bp.texelsPerUnit = 0.0f;
    EXPECT_FALSE(Bake(fx.inputs, fx.owner, bp, f));
}

TEST(CellFieldBakeBake, OverTexelCapRejected)
{
    Fixture fx;
    // Huge owner with T such that grid fits in uint32 but a rect exceeds kMaxTexels
    HugeOwner huge;
    BakeParams p; p.texelsPerUnit = 0.5f;   // 50000 x 50000 = 2.5e9 texels
    TexelGrid tg;
    ASSERT_TRUE(ComputeTexelGrid(huge, p, tg));
    BakedFields f;
    EXPECT_FALSE(BakeRegion(fx.inputs, huge, p, { 0, 0, 5000, 5000 }, f));
    EXPECT_EQ(f.primary, nullptr);
    EXPECT_FALSE(Bake(fx.inputs, huge, p, f));
    EXPECT_EQ(f.primary, nullptr);
}

TEST(CellFieldBakeBake, ExistingDataFreedOnReuse)
{
    Fixture fx;
    BakedFields f;
    ASSERT_TRUE(BakeRegion(fx.inputs, fx.owner, fx.params, { 0, 0, 4, 4 }, f));
    EXPECT_EQ(f.rect.w, 4u);
    EXPECT_FALSE(BakeRegion(fx.inputs, fx.owner, fx.params, { 0, 0, 0, 0 }, f));
    EXPECT_EQ(f.scalars, nullptr);
    ASSERT_TRUE(BakeRegion(fx.inputs, fx.owner, fx.params, { 0, 0, 5, 3 }, f));
    EXPECT_EQ(f.rect.w, 5u);
}

TEST(CellFieldBakeBake, PackedSizeAtMost17BytesPerTexel)
{
    Fixture fx;
    BakeInputs in = fx.inputs;
    const float* four[4] = { fx.layerA.data(), fx.layerB.data(), fx.layerA.data(), fx.layerB.data() };
    float out4[4] = { 0, 0, 0, 0 };
    in.scalarLayers = four; in.outsideScalars = out4; in.scalarCount = 4;
    BakedFields f;
    ASSERT_TRUE(Bake(in, fx.owner, fx.params, f));
    const size_t n = static_cast<size_t>(f.rect.w) * f.rect.h;
    EXPECT_LE(f.ByteSize(), 17 * n);
    EXPECT_EQ(f.ByteSize(), 17 * n);
}

TEST(CellFieldBakeBake, ConstantLayerAndOutsideScalars)
{
    Fixture fx;
    BakedFields f;
    ASSERT_TRUE(Bake(fx.inputs, fx.owner, fx.params, f));
    const size_t n = static_cast<size_t>(f.rect.w) * f.rect.h;
    size_t inside = 0, outside = 0;
    for (size_t i = 0; i < n; ++i)
    {
        if (f.owner[i] != kNoOwner)
        {
            ++inside;
            EXPECT_NEAR(HalfToFloat(f.scalars[i * 2 + 1]), 1.5f, 1.5e-3f);
        }
        else
        {
            ++outside;
            EXPECT_EQ(HalfToFloat(f.scalars[i * 2]), 7.0f);
            EXPECT_EQ(HalfToFloat(f.scalars[i * 2 + 1]), -3.0f);
        }
    }
    EXPECT_GT(inside, 0u);
    EXPECT_GT(outside, 0u);   // hex outline leaves corners outside the bounding box
}

TEST(CellFieldBakeBake, OutsideTexelValuesAndFractionSums)
{
    Fixture fx;
    fx.params.warpAmplitude = 0.0f;
    BakedFields f;
    ASSERT_TRUE(Bake(fx.inputs, fx.owner, fx.params, f));
    const size_t n = static_cast<size_t>(f.rect.w) * f.rect.h;
    for (size_t i = 0; i < n; ++i)
    {
        int sum = 0;
        for (uint32_t c = 0; c < kMaxPrimary; ++c) sum += f.primaryFraction[i * kMaxPrimary + c];
        EXPECT_EQ(sum, 255);
        if (f.owner[i] == kNoOwner)
        {
            EXPECT_EQ(f.primary[i], fx.params.outsidePrimary);
            EXPECT_EQ(f.secondary[i], 0);
            EXPECT_EQ(f.margin[i], 255);
            EXPECT_EQ(f.primaryFraction[i * kMaxPrimary + fx.params.outsidePrimary], 255);
        }
    }
}

TEST(CellFieldBakeBake, HalfRoundTripSweep)
{
    for (int k = -20000; k <= 20000; ++k)
    {
        const float v = static_cast<float>(k) * 1e-4f;
        const float r = HalfToFloat(FloatToHalf(v));
        EXPECT_LE(std::fabs(r - v), 1e-3f) << v;
    }
}

TEST(CellFieldBakeBake, HalfSpecialValues)
{
    EXPECT_EQ(FloatToHalf(0.0f), 0x0000);
    EXPECT_EQ(FloatToHalf(-0.0f), 0x8000);
    EXPECT_EQ(HalfToFloat(0x0000), 0.0f);
    EXPECT_TRUE(std::signbit(HalfToFloat(0x8000)));
    const float inf = std::numeric_limits<float>::infinity();
    EXPECT_EQ(FloatToHalf(inf), 0x7C00);
    EXPECT_EQ(FloatToHalf(-inf), 0xFC00);
    EXPECT_TRUE(std::isinf(HalfToFloat(0x7C00)));
    const uint16_t nan = FloatToHalf(std::numeric_limits<float>::quiet_NaN());
    EXPECT_TRUE(std::isnan(HalfToFloat(nan)));
    EXPECT_EQ(FloatToHalf(65504.0f), 0x7BFF);
    EXPECT_EQ(HalfToFloat(0x7BFF), 65504.0f);
    EXPECT_EQ(FloatToHalf(1.0f), 0x3C00);
    EXPECT_EQ(FloatToHalf(-2.0f), 0xC000);
    // Smallest denormal 2^-24, smallest normal 2^-14
    EXPECT_EQ(FloatToHalf(std::ldexp(1.0f, -24)), 0x0001);
    EXPECT_EQ(HalfToFloat(0x0001), std::ldexp(1.0f, -24));
    EXPECT_EQ(FloatToHalf(std::ldexp(1.0f, -14)), 0x0400);
    EXPECT_EQ(HalfToFloat(0x0400), std::ldexp(1.0f, -14));
    // Round to nearest even: 1 + 2^-11 is a tie between 1.0 and 1+2^-10 -> even (1.0)
    EXPECT_EQ(FloatToHalf(1.0f + std::ldexp(1.0f, -11)), 0x3C00);
    EXPECT_EQ(FloatToHalf(1.0f + 3.0f * std::ldexp(1.0f, -11)), 0x3C02);
    // Overflow to inf, underflow to zero
    EXPECT_EQ(FloatToHalf(1e6f), 0x7C00);
    EXPECT_EQ(FloatToHalf(1e-9f), 0x0000);
    // Exhaustive half round trip for all finite values
    for (uint32_t h = 0; h <= 0xFFFF; ++h)
    {
        const float f = HalfToFloat(static_cast<uint16_t>(h));
        if (std::isnan(f)) continue;
        EXPECT_EQ(FloatToHalf(f), h);
    }
}

TEST(CellFieldBakeBake, DeterministicHash)
{
    Fixture fx;
    BakedFields a, b;
    ASSERT_TRUE(Bake(fx.inputs, fx.owner, fx.params, a));
    ASSERT_TRUE(Bake(fx.inputs, fx.owner, fx.params, b));
    EXPECT_EQ(a.Hash(), b.Hash());

    Fixture fy;
    fy.params.seed = 99;
    BakedFields c;
    ASSERT_TRUE(Bake(fy.inputs, fy.owner, fy.params, c));
    EXPECT_NE(a.Hash(), c.Hash());

    Fixture fz;
    fz.params.sigma2 = 0.4f;
    BakedFields d;
    ASSERT_TRUE(Bake(fz.inputs, fz.owner, fz.params, d));
    EXPECT_NE(a.Hash(), d.Hash());
}

TEST(CellFieldBakeBake, TilesStitchByteIdentical)
{
    Fixture fx;
    BakedFields whole;
    ASSERT_TRUE(Bake(fx.inputs, fx.owner, fx.params, whole));
    const TexelGrid tg{ whole.rect.w, whole.rect.h };

    Stitched s1;
    ASSERT_TRUE(StitchTiles(fx, tg, 16, 16, true, s1));
    EXPECT_TRUE(s1.Equals(whole));
    Stitched s2;
    ASSERT_TRUE(StitchTiles(fx, tg, 7, 5, true, s2));
    EXPECT_TRUE(s2.Equals(whole));
    Stitched s3;
    ASSERT_TRUE(StitchTiles(fx, tg, 7, 5, false, s3));
    EXPECT_TRUE(s3.Equals(whole));
}

TEST(CellFieldBakeBake, SingleTileMatchesWholeRegion)
{
    Fixture fx;
    BakedFields whole, tile;
    ASSERT_TRUE(Bake(fx.inputs, fx.owner, fx.params, whole));
    const TexelRect r{ 9, 6, 11, 13 };
    ASSERT_TRUE(BakeRegion(fx.inputs, fx.owner, fx.params, r, tile));
    for (uint32_t j = 0; j < r.h; ++j)
    {
        for (uint32_t i = 0; i < r.w; ++i)
        {
            const size_t a = static_cast<size_t>(j) * r.w + i;
            const size_t b = static_cast<size_t>(r.y + j) * whole.rect.w + r.x + i;
            ASSERT_EQ(tile.owner[a], whole.owner[b]);
            ASSERT_EQ(tile.primary[a], whole.primary[b]);
            ASSERT_EQ(tile.secondary[a], whole.secondary[b]);
            ASSERT_EQ(tile.margin[a], whole.margin[b]);
            ASSERT_EQ(tile.scalars[a * 2], whole.scalars[b * 2]);
            ASSERT_EQ(tile.scalars[a * 2 + 1], whole.scalars[b * 2 + 1]);
            ASSERT_EQ(std::memcmp(&tile.primaryFraction[a * kMaxPrimary], &whole.primaryFraction[b * kMaxPrimary], kMaxPrimary), 0);
        }
    }
}

TEST(CellFieldBakeBake, WarpedPointZeroAmplitudeIsIdentity)
{
    BakeParams p; p.warpAmplitude = 0.0f;
    float wx, wy;
    WarpedPoint(p, 3.25f, 7.5f, wx, wy);
    EXPECT_EQ(wx, 3.25f);
    EXPECT_EQ(wy, 7.5f);
}

TEST(CellFieldBakeBake, StoredResultsMatchRederivedKernel)
{
    Fixture fx;
    fx.params.seed = 7;
    BakedFields f;
    ASSERT_TRUE(Bake(fx.inputs, fx.owner, fx.params, f));
    Detail::RingTable ring;
    ASSERT_TRUE(ring.Build(fx.grid.desc));
    uint32_t s = 2024;
    Detail::RingWeights w;
    for (int k = 0; k < 1000; ++k)
    {
        s = s * 1664525u + 1013904223u;
        const uint32_t i = (s >> 8) % f.rect.w;
        s = s * 1664525u + 1013904223u;
        const uint32_t j = (s >> 8) % f.rect.h;
        const size_t idx = static_cast<size_t>(j) * f.rect.w + i;
        const float px = (static_cast<float>(i) + 0.5f) / fx.params.texelsPerUnit;
        const float py = (static_cast<float>(j) + 0.5f) / fx.params.texelsPerUnit;
        float wx, wy;
        WarpedPoint(fx.params, px, py, wx, wy);
        const uint16_t cell = fx.owner.OwnerOf(wx, wy);
        if (cell == kNoOwner)
        {
            ASSERT_EQ(f.owner[idx], kNoOwner);
            ASSERT_EQ(f.primary[idx], fx.params.outsidePrimary);
            continue;
        }
        Detail::ComputeWeights(fx.owner, ring, cell, wx, wy, fx.params.sigma2, w);
        const auto pr = Detail::ClassifyPrimary(w, fx.prim.data(), fx.params);
        const auto sr = Detail::ClassifySecondary(w, fx.prim.data(), fx.sec.data(), pr.winner, cell);
        ASSERT_EQ(f.primary[idx], pr.winner);
        ASSERT_EQ(f.secondary[idx], sr.secondary);
        ASSERT_EQ(f.margin[idx], sr.margin);
        ASSERT_EQ(f.owner[idx], sr.owner);
        ASSERT_EQ(f.scalars[idx * 2], FloatToHalf(Detail::SmoothScalar(w, fx.layerA.data())));
    }
}

TEST(CellFieldBakeBake, MoveSemantics)
{
    Fixture fx;
    BakedFields a;
    ASSERT_TRUE(BakeRegion(fx.inputs, fx.owner, fx.params, { 0, 0, 6, 6 }, a));
    const uint64_t h = a.Hash();
    BakedFields b(static_cast<BakedFields&&>(a));
    EXPECT_EQ(a.primary, nullptr);
    EXPECT_EQ(a.ByteSize(), 0u);
    EXPECT_EQ(b.Hash(), h);
    BakedFields c;
    c = static_cast<BakedFields&&>(b);
    EXPECT_EQ(b.owner, nullptr);
    EXPECT_EQ(c.Hash(), h);
    c = static_cast<BakedFields&&>(c);   // self-move safe enough for the guard
}
